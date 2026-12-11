// Copyright 2026 Mazabodo. Custom addition to CRYENGINE 5.7.1, shared with the CRYENGINE community.
// Anyone interested is welcome to use and improve it.

// Code Modification - Split Radiance Cascades: Native compute backend for Probe GI method 3.
// Compiled in the Probe GI translation unit (ProbeGIHostModule.cpp) after ProbeGIDX11.cpp, for D3D11 and D3D12.
// See Engine/shaders/SRC/SplitRadianceCascades.hlsl for the algorithm. Every resource here is created on first use
// and released with the host state, so the other Probe GI methods never pay for this one.
#include "SRCRenderer.h"
#include "../GIPassTimer.h" // Code Modification - GI Pass Timing
#include <d3dcompiler.h>
#include <wrl/client.h>
#include <algorithm>
#include <array>
#include <cstring>
#include <limits>
#include <map>
#include <sstream>
#include <vector>

namespace SplitRadianceCascades
{
using Microsoft::WRL::ComPtr;
namespace
{
constexpr uint32_t MaxCascades = 5;
constexpr uint32_t MaxLights = ProbeGI::DX11::MaxProbeLights;
constexpr uint32_t CounterCount = 16;
constexpr uint32_t ReadbackCount = 3;

enum Flags : uint32_t
{
	FlagSkyMiss = 1u, FlagHistory = 2u, FlagEmissionMaps = 4u, FlagLiveSky = 8u,
	FlagCoverage = 16u, FlagLightingReset = 32u, FlagBounce = 64u, FlagStrictCoverage = 128u
};

// Must match cbuffer SRCConstants in SplitRadianceCascades.hlsl.
struct alignas(16) Constants
{
	uint32_t width, height, frame, cascades;
	float spacing, lodDistance, lodBlend; uint32_t maxLod;
	uint32_t hashMask, insertStride, rayStride, flags;
	float intervalScale, maxDistance, rayBias, historySamples;
	float bounceGain, radianceClamp, emissionScale; uint32_t lightCount;
	float camera[3]; float historyResetWeight;
	float skyUpper[3]; float liveSkyScale;
	float skyLower[3]; float fireflyRatio;
	float coverageCenter[3]; float coverageRadius;
	uint32_t tlasCount, instanceCount, materialTextureSize, debugMode;
	uint32_t probeCapacity[8];
	uint32_t probeBase[8];
	uint32_t binBase[8];
	uint32_t directions[8];
	float planeFalloff; uint32_t bounceCacheMask; uint32_t cascadeIndex; float lodWarm;
	uint32_t retainFrames;
	// Code Modification - Split Radiance Cascades Experimental: runtime parameters of the shader features (e_ti_SRC_Performance).
	float expSkipRatio, expConvergedSamples; uint32_t pad3;
	uint32_t pad7, pad4, pad5, pad6;
	// End of Code Modification - Split Radiance Cascades Experimental
};
static_assert(sizeof(Constants) == 336, "SRC constant buffer layout changed");
constexpr uint32_t SlotStride = 36; // SRCSlot: two hashes, probe, height sums, key, age.

struct Buffer
{
	ComPtr<ID3D11Buffer> resource;
	ComPtr<ID3D11ShaderResourceView> srv;
	ComPtr<ID3D11UnorderedAccessView> uav, clearUAV;
};

struct Layout
{
	uint32_t cascades = 0, baseDirections = 0, probeBudget = 0;
	float spacing = 0;
	bool operator==(const Layout& o) const
	{
		return cascades == o.cascades && baseDirections == o.baseDirections && probeBudget == o.probeBudget && spacing == o.spacing;
	}
};

int ReadInt(const char* name, int fallback)
{
	const ICVar* variable = gEnv && gEnv->pConsole ? gEnv->pConsole->GetCVar(name) : nullptr;
	return variable ? variable->GetIVal() : fallback;
}

float ReadFloat(const char* name, float fallback)
{
	const ICVar* variable = gEnv && gEnv->pConsole ? gEnv->pConsole->GetCVar(name) : nullptr;
	return variable ? variable->GetFVal() : fallback;
}

bool Check(HRESULT result, const char* action, std::string& error)
{
	if (SUCCEEDED(result)) return true;
	std::ostringstream s;
	s << "Split Radiance Cascades: " << action << " failed (HRESULT 0x" << std::hex << static_cast<uint32_t>(result) << ")";
	error = s.str();
	return false;
}

bool MakeBuffer(ID3D11Device* device, uint32_t count, uint32_t stride, bool writable, bool clearable, Buffer& out, std::string& error)
{
	out = Buffer();
	if (!count || !stride || uint64_t(count) * stride > std::numeric_limits<UINT>::max())
	{
		error = "Split Radiance Cascades: invalid buffer size";
		return false;
	}
	D3D11_BUFFER_DESC desc = {};
	desc.ByteWidth = count * stride;
	desc.Usage = D3D11_USAGE_DEFAULT;
	desc.BindFlags = D3D11_BIND_SHADER_RESOURCE | (writable ? D3D11_BIND_UNORDERED_ACCESS : 0);
	desc.MiscFlags = D3D11_RESOURCE_MISC_BUFFER_STRUCTURED;
	desc.StructureByteStride = stride;
	std::vector<unsigned char> zero(desc.ByteWidth, 0);
	D3D11_SUBRESOURCE_DATA initial = {};
	initial.pSysMem = zero.data();
	if (!Check(device->CreateBuffer(&desc, &initial, out.resource.GetAddressOf()), "CreateBuffer", error)) return false;
	D3D11_SHADER_RESOURCE_VIEW_DESC srv = {};
	srv.ViewDimension = D3D11_SRV_DIMENSION_BUFFER;
	srv.Buffer.NumElements = count;
	if (!Check(device->CreateShaderResourceView(out.resource.Get(), &srv, out.srv.GetAddressOf()), "CreateBufferSRV", error)) return false;
	if (!writable) return true;
	D3D11_UNORDERED_ACCESS_VIEW_DESC uav = {};
	uav.ViewDimension = D3D11_UAV_DIMENSION_BUFFER;
	uav.Buffer.NumElements = count;
	if (!Check(device->CreateUnorderedAccessView(out.resource.Get(), &uav, out.uav.GetAddressOf()), "CreateBufferUAV", error)) return false;
	if (!clearable) return true;
#if defined(CRY_RENDERER_DIRECT3D) && CRY_RENDERER_DIRECT3D == 120
	// The D3D12 layer clears only through a typed view (same approach as the Probe GI buffers).
	D3D11_UNORDERED_ACCESS_VIEW_DESC typed = {};
	typed.Format = DXGI_FORMAT_R32_UINT;
	typed.ViewDimension = D3D11_UAV_DIMENSION_BUFFER;
	typed.Buffer.NumElements = count * stride / sizeof(uint32_t);
	return Check(device->CreateUnorderedAccessView(out.resource.Get(), &typed, out.clearUAV.GetAddressOf()), "Create buffer clear view", error);
#else
	out.clearUAV = out.uav;
	return true;
#endif
}

// Code Modification - SRC Reflection Field: views over a structured buffer the host allocated (an engine buffer the
// reflection pass can bind). Same views as MakeBuffer creates for its own writable, clearable buffers.
bool AdoptBuffer(ID3D11Device* device, ID3D11Buffer* resource, uint32_t count, uint32_t stride, Buffer& out, std::string& error)
{
	out = Buffer();
	out.resource = resource;
	D3D11_SHADER_RESOURCE_VIEW_DESC srv = {};
	srv.ViewDimension = D3D11_SRV_DIMENSION_BUFFER;
	srv.Buffer.NumElements = count;
	if (!Check(device->CreateShaderResourceView(resource, &srv, out.srv.GetAddressOf()), "Create adopted buffer SRV", error)) return false;
	D3D11_UNORDERED_ACCESS_VIEW_DESC uav = {};
	uav.ViewDimension = D3D11_UAV_DIMENSION_BUFFER;
	uav.Buffer.NumElements = count;
	if (!Check(device->CreateUnorderedAccessView(resource, &uav, out.uav.GetAddressOf()), "Create adopted buffer UAV", error)) return false;
#if defined(CRY_RENDERER_DIRECT3D) && CRY_RENDERER_DIRECT3D == 120
	D3D11_UNORDERED_ACCESS_VIEW_DESC typed = {};
	typed.Format = DXGI_FORMAT_R32_UINT;
	typed.ViewDimension = D3D11_UAV_DIMENSION_BUFFER;
	typed.Buffer.NumElements = count * stride / sizeof(uint32_t);
	return Check(device->CreateUnorderedAccessView(resource, &typed, out.clearUAV.GetAddressOf()), "Create adopted buffer clear view", error);
#else
	(void)stride;
	out.clearUAV = out.uav;
	return true;
#endif
}
// End of Code Modification - SRC Reflection Field

std::wstring Wide(const char* name)
{
	const int n = MultiByteToWideChar(CP_UTF8, 0, name, -1, nullptr, 0);
	if (n <= 0) return std::wstring();
	std::wstring result(static_cast<size_t>(n), L'\0');
	MultiByteToWideChar(CP_UTF8, 0, name, -1, &result[0], n);
	result.pop_back();
	return result;
}

using SourceReader = bool (*)(const std::wstring& path, std::vector<char>& source);

bool ReadSource(const std::wstring& path, SourceReader reader, std::vector<char>& source)
{
	if (reader)
		return reader(path, source);
	FILE* file = nullptr;
	if (_wfopen_s(&file, path.c_str(), L"rb") || !file) return false;
	fseek(file, 0, SEEK_END);
	const long size = ftell(file);
	rewind(file);
	if (size <= 0 || size > 16 * 1024 * 1024) { fclose(file); return false; }
	source.resize(static_cast<size_t>(size));
	const bool loaded = fread(source.data(), 1, source.size(), file) == source.size();
	fclose(file);
	return loaded;
}

class Includes : public ID3DInclude
{
public:
	Includes(const std::wstring& own, const std::wstring& shared, SourceReader reader) : m_own(own), m_shared(shared), m_reader(reader) {}
	HRESULT __stdcall Open(D3D_INCLUDE_TYPE, LPCSTR fileName, LPCVOID, LPCVOID* data, UINT* bytes) override
	{
		if (!fileName || !data || !bytes) return E_INVALIDARG;
		const std::wstring name = Wide(fileName);
		for (const std::wstring& root : {m_own, m_shared})
		{
			std::vector<char> source;
			if (!ReadSource(root + L"/" + name, m_reader, source)) continue;
			std::unique_ptr<char[]> memory(new char[source.size() + 1]);
			std::memcpy(memory.get(), source.data(), source.size());
			memory[source.size()] = 0;
			ProbeGI::DX11::ClearEffectRuntimeFlags(memory.get(), source.size()); // Code Modification - Raw HLSL Effect Flags
			const void* pointer = memory.get();
			*data = pointer;
			*bytes = static_cast<UINT>(source.size());
			m_open.emplace(pointer, std::move(memory));
			return S_OK;
		}
		return HRESULT_FROM_WIN32(ERROR_FILE_NOT_FOUND);
	}
	HRESULT __stdcall Close(LPCVOID data) override { return m_open.erase(data) ? S_OK : E_INVALIDARG; }
private:
	std::wstring m_own, m_shared;
	SourceReader m_reader;
	std::map<const void*, std::unique_ptr<char[]>> m_open;
};

// Code Modification - Split Radiance Cascades Experimental: bits each pass compiles in (SRC_EXP_* in the shader).
// A pass is compiled with only the bits it implements, so toggling a bit rebuilds only the passes that use it, and the
// default (no bits) compiles none of the experimental code: the original algorithm, with no extra branches or registers.
constexpr uint32_t ExpConvergedSkip = 1u; // Trace: converged cascade 0 bins receive fewer rays.
constexpr uint32_t ExpHalfGather = 2u;    // Gather: every other pixel per axis, joint-bilateral upsample (pass 8 + pass 6).
// Bit 4 is unused: a direct light cache read at data-dependent indices in the trace hung the GPU on DX12.
constexpr uint32_t ExpFastInsert = 8u;    // Insert: read before compare-exchange and group sums; identical result.
constexpr uint32_t ExpCacheFilter = 16u;  // Trace + merge: key bitmap skips bounce cache misses; identical result.
constexpr uint32_t ExpAll = ExpConvergedSkip | ExpHalfGather | ExpFastInsert | ExpCacheFilter;
constexpr uint32_t ExperimentalBitsOfPass(int pass)
{
	return pass == 1 ? ExpFastInsert
		: pass == 3 ? (ExpConvergedSkip | ExpCacheFilter)
		: pass == 5 ? ExpCacheFilter
		: (pass == 6 || pass == 8) ? ExpHalfGather : 0u;
}
constexpr uint32_t CacheFilterWords = (1u << 22) / 32u; // 512 KB; SRC_CACHE_FILTER_MASK + 1 bits in the shader.
// End of Code Modification - Split Radiance Cascades Experimental

// Code Modification - Split Radiance Cascades Performance: what each e_ti_SRC_Performance level turns on.
struct PerformanceLevel
{
	uint32_t shaderBits = 0;        // Experimental shader features (permutation bits).
	float skipRatio = 0.0f;         // Share of the rays skipped when their cascade 0 bin is converged.
	float convergedFraction = 1.0f; // Fraction of e_ti_SRC_HistorySamples at which a bin counts as converged.
	uint32_t minRayStride = 1;      // Lower bound for e_ti_SRC_RayStride.
};

PerformanceLevel GetPerformanceLevel(int requested)
{
	PerformanceLevel level;
	if (requested >= 1)
	{
		// Exact rewrites first: fewer global atomics in the insert and no probe-chain scans for bounce cache misses.
		level.shaderBits |= ExpFastInsert | ExpCacheFilter;
		// A converged bin is an exponential mean over e_ti_SRC_HistorySamples samples, so a quarter of the rays keeps its
		// noise level; only its response time to a lighting change grows. Bins under half the history get every ray.
		level.shaderBits |= ExpConvergedSkip;
		level.skipRatio = 0.75f;
		level.convergedFraction = 0.5f;
	}
	if (requested >= 2)
	{
		// The probe field is smooth at pixel scale, so half the pixels per axis are gathered and the rest interpolated on
		// their own surface (full gather where the upsample finds no matching neighbor).
		level.shaderBits |= ExpHalfGather;
	}
	if (requested >= 3)
	{
		// Lower budget: converged bins get one ray in eight and each frame traces one ray per 3 x 3 pixels; new probes
		// still converge within about a second.
		level.skipRatio = 0.875f;
		level.minRayStride = 3;
	}
	// Code Modification - Split Radiance Cascades Performance Level 4: The host also traces and gathers on a coarser grid at
	// high resolutions (ProbeGIHost.inl), and converged bins get one ray in sixteen. Same shader permutations as level 3.
	if (requested >= 4)
		level.skipRatio = 0.9375f;
	// End of Code Modification - Split Radiance Cascades Performance Level 4
	return level;
}
// End of Code Modification - Split Radiance Cascades Performance

bool Compile(ID3D11Device* device, const std::wstring& directory, const std::wstring& shared, SourceReader reader,
             int pass, const char* entry, uint32_t experimental, ComPtr<ID3D11ComputeShader>& shader, std::string& error)
{
	std::vector<char> source;
	if (!ReadSource(directory + L"/SplitRadianceCascades.hlsl", reader, source))
	{
		error = "Split Radiance Cascades: cannot read SplitRadianceCascades.hlsl";
		return false;
	}
	char passText[8];
	sprintf_s(passText, "%d", pass);
	// Code Modification - Split Radiance Cascades Experimental: one permutation per bit combination of this pass.
	char experimentalText[16];
	sprintf_s(experimentalText, "%u", experimental & ExperimentalBitsOfPass(pass));
	const D3D_SHADER_MACRO macros[] = { {"SRC_PASS", passText}, {"SRC_EXPERIMENTAL", experimentalText}, {nullptr, nullptr} };
	// End of Code Modification - Split Radiance Cascades Experimental
	Includes includes(directory, shared, reader);
	ComPtr<ID3DBlob> preprocessed, messages;
	const auto report = [&](HRESULT result)
	{
		if (Check(result, entry, error)) return true;
		if (messages) error.append("\n").append(static_cast<const char*>(messages->GetBufferPointer()), messages->GetBufferSize());
		return false;
	};
	if (!report(D3DPreprocess(source.data(), source.size(), entry, macros, &includes, preprocessed.GetAddressOf(), messages.GetAddressOf())))
		return false;
	// Bytecode survives a backend reset; recompilation happens only when the expanded source changes.
	struct Cached { ComPtr<ID3DBlob> source, bytecode; };
	static thread_local std::map<std::string, Cached> cache;
	// Code Modification - Split Radiance Cascades Experimental: keyed by permutation, so toggling a bit back is instant.
	Cached& cached = cache[std::string(entry) + ":" + experimentalText];
	// End of Code Modification - Split Radiance Cascades Experimental
	if (!cached.source || cached.source->GetBufferSize() != preprocessed->GetBufferSize() ||
		std::memcmp(cached.source->GetBufferPointer(), preprocessed->GetBufferPointer(), preprocessed->GetBufferSize()) != 0)
	{
		ComPtr<ID3DBlob> bytecode;
		// Code Modification - GI Shader Disk Cache: Use bytecode another thread or a previous session compiled from the same expanded source.
		const bool bytecodeCache = ProbeGI::DX11::ShaderBytecodeCacheActive();
		const uint64_t bytecodeKey = bytecodeCache ? ProbeGI::DX11::ShaderBytecodeKey(preprocessed->GetBufferPointer(),
			preprocessed->GetBufferSize(), std::string("SRC:") + entry + ":" + experimentalText, "cs_5_0 strict O3") : 0;
		std::vector<char> stored;
		if (bytecodeCache && ProbeGI::DX11::FindCachedShaderBytecode(bytecodeKey, stored) && SUCCEEDED(D3DCreateBlob(stored.size(), bytecode.GetAddressOf())))
			std::memcpy(bytecode->GetBufferPointer(), stored.data(), stored.size());
		else
		{
			bytecode.Reset();
		// End of Code Modification - GI Shader Disk Cache
		if (!report(D3DCompile(preprocessed->GetBufferPointer(), preprocessed->GetBufferSize(), entry, nullptr, nullptr, entry,
			"cs_5_0", D3DCOMPILE_ENABLE_STRICTNESS | D3DCOMPILE_OPTIMIZATION_LEVEL3, 0, bytecode.GetAddressOf(), messages.ReleaseAndGetAddressOf())))
			return false;
		// Code Modification - GI Shader Disk Cache
			if (bytecodeCache)
				ProbeGI::DX11::StoreCachedShaderBytecode(bytecodeKey, bytecode->GetBufferPointer(), bytecode->GetBufferSize());
		}
		// End of Code Modification - GI Shader Disk Cache
		cached.source = std::move(preprocessed);
		cached.bytecode = std::move(bytecode);
	}
	// Code Modification - GI Shader Prewarm: A background compile has no device; it only fills the bytecode cache.
	if (!device)
		return true;
	// End of Code Modification - GI Shader Prewarm
	return Check(device->CreateComputeShader(cached.bytecode->GetBufferPointer(), cached.bytecode->GetBufferSize(), nullptr,
		shader.GetAddressOf()), entry, error);
}

// Same search as the Probe GI host: loose files next to the engine, else the shader archive through CryPak.
bool FindShaderDirectories(std::wstring& own, std::wstring& shared, SourceReader& reader)
{
	reader = nullptr;
	wchar_t executable[32768];
	const DWORD count = GetModuleFileNameW(nullptr, executable, DWORD(sizeof(executable) / sizeof(wchar_t)));
	if (count && count < sizeof(executable) / sizeof(wchar_t))
	{
		std::wstring root(executable, count);
		for (int level = 0; level < 8; ++level)
		{
			const size_t slash = root.find_last_of(L"/\\");
			if (slash == std::wstring::npos) break;
			root.resize(slash);
			const std::wstring candidate = root + L"\\Engine\\shaders\\SRC";
			const std::wstring include = root + L"\\Engine\\shaders\\HWScripts\\CryFX";
			if (GetFileAttributesW((candidate + L"\\SplitRadianceCascades.hlsl").c_str()) != INVALID_FILE_ATTRIBUTES &&
				GetFileAttributesW((include + L"\\CommonSVOBvh.cfi").c_str()) != INVALID_FILE_ATTRIBUTES)
			{
				own = candidate;
				shared = include;
				return true;
			}
		}
	}
	own = L"Shaders/SRC";
	shared = L"Shaders/HWScripts/CryFX";
	reader = [](const std::wstring& path, std::vector<char>& source)
	{
		CryPathString virtualPath;
		for (wchar_t character : path)
			virtualPath += static_cast<char>(character); // Shader paths are ASCII.
		auto* pak = gEnv->pCryPak;
		FILE* file = pak->FOpen(virtualPath.c_str(), "rb", ICryPak::FOPEN_HINT_QUIET);
		if (!file) return false;
		const auto size = pak->FGetSize(file);
		if (size > 0 && size <= 16 * 1024 * 1024)
			source.resize(size);
		const bool loaded = !source.empty() && pak->FReadRaw(source.data(), 1, source.size(), file) == source.size();
		pak->FClose(file);
		return loaded;
	};
	return true;
}

// Code Modification - Split Radiance Cascades Profiling: optional GPU profiler section per pass (e_ti_SRC_Stats 2).
// Sections nest under the host's TI_PROBE_GI section, so r_profiler shows where the method's time goes. Off by default,
// because every section adds a pair of GPU timestamps.
class PassSection
{
public:
	PassSection(bool enabled, const char* name) : m_name(enabled ? name : nullptr)
	{
		if (m_name) PROFILE_LABEL_PUSH(m_name);
	}
	~PassSection()
	{
		if (m_name) PROFILE_LABEL_POP(m_name);
	}
	PassSection(const PassSection&) = delete;
	PassSection& operator=(const PassSection&) = delete;
private:
	const char* m_name;
};
// End of Code Modification - Split Radiance Cascades Profiling

// Code Modification - Split Radiance Cascades Pass Timing: The timer now lives in GIPassTimer.h, shared with Probe GI.
using GIPassTiming::PassTimer;
// End of Code Modification - Split Radiance Cascades Pass Timing

void ClearCompute(ID3D11DeviceContext* context)
{
	ID3D11ShaderResourceView* srv[64] = {};
	ID3D11UnorderedAccessView* uav[8] = {};
	ID3D11Buffer* cb = nullptr;
	context->CSSetShaderResources(0, 64, srv);
	context->CSSetUnorderedAccessViews(0, 8, uav, nullptr);
	context->CSSetConstantBuffers(0, 1, &cb);
}

// Code Modification - Split Radiance Cascades DX12 Lean Submission: the passes bind t0-t13, t50-t57, u0-u7 and b0 only;
// unbinding those is enough to leave a clean compute stage, without walking all 64 SRV slots.
enum : int { LeanPackedConstants = 1, LeanUsedSlots = 2, LeanResolveBarriers = 4 };

void ClearComputeUsed(ID3D11DeviceContext* context)
{
	ID3D11ShaderResourceView* srv[14] = {};
	ID3D11UnorderedAccessView* uav[8] = {};
	ID3D11Buffer* cb = nullptr;
	context->CSSetShaderResources(0, 14, srv);
	context->CSSetShaderResources(50, 8, srv);
	context->CSSetUnorderedAccessViews(0, 8, uav, nullptr);
	context->CSSetConstantBuffers(0, 1, &cb);
}
// End of Code Modification - Split Radiance Cascades DX12 Lean Submission
}

struct Renderer::Impl
{
	ComPtr<ID3D11Device> device;
	ComPtr<ID3D11ComputeShader> insert, retain, allocate, trace, resolve, merge, gather;
	// Code Modification - Split Radiance Cascades Performance: resources of the e_ti_SRC_Performance features.
	ComPtr<ID3D11ComputeShader> gatherLow;
	ComPtr<ID3D11Texture2D> gatherLowTexture;
	ComPtr<ID3D11ShaderResourceView> gatherLowSRV;
	ComPtr<ID3D11UnorderedAccessView> gatherLowUAV;
	uint32_t gatherLowWidth = 0, gatherLowHeight = 0;
	Buffer cacheFilter; // Bounce cache key bitmap; always cleared together with the bounce cache.
	// End of Code Modification - Split Radiance Cascades Performance
	Buffer slots[2], counters, probeInfo, accum, resolved[2], bounceCache, emptyBounceCache, lights, emptyHitMaps;
	// Code Modification - Split Radiance Cascades DX12 Constants: one constant buffer per cascade index, all uploaded once
	// per frame before the first dispatch. Dispatches only differ in cascadeIndex; rewriting one buffer between dispatches
	// made the D3D12 layer serialize every pass behind a copy (per-pass GPU time 7-20x the D3D11 value).
	ComPtr<ID3D11Buffer> constants[MaxCascades];
	// End of Code Modification - Split Radiance Cascades DX12 Constants
	// Code Modification - Split Radiance Cascades DX12 Lean Submission: every cascade index variant in one buffer, 256-byte
	// aligned, written with a single upload and bound by range. Each upload on the D3D12 layer submits the open command
	// lists and goes through the copy queue, so five uploads per frame cost about as much GPU time as the smaller passes.
	ComPtr<ID3D11Buffer> packedConstants;
	bool packedActive = false; // This frame binds ranges of packedConstants instead of constants[].
	// End of Code Modification - Split Radiance Cascades DX12 Lean Submission
	ComPtr<ID3D11SamplerState> sampler;
	ComPtr<ID3D11Texture2D> whiteTexture, output;
	ComPtr<ID3D11ShaderResourceView> whiteSRV, outputSRV;
	ComPtr<ID3D11UnorderedAccessView> outputUAV;
	ComPtr<ID3D11Buffer> staging[ReadbackCount];
	bool stagingPending[ReadbackCount] = {};
	Layout layout;
	uint32_t width = 0, height = 0, hashCapacity = 0, bounceCacheCapacity = 0;
	bool bounceCacheDirty = true; // Cleared before its next use: new buffer, new probe spacing or a lighting discontinuity.
	uint32_t capacity[MaxCascades] = {}, probeBase[MaxCascades] = {}, binBase[MaxCascades] = {}, directions[MaxCascades] = {};
	uint32_t current = 0, frameCounter = 0;
	uint64_t lastLightingRevision = 0;
	bool historyValid = false, shadersReady = false, resourcesReady = false;
	Renderer::ReflectionLookup reflection; // Code Modification - SRC Reflection Field: cache placement of the last rendered frame.
	uint32_t compiledExperimental = 0; // Code Modification - Split Radiance Cascades Experimental: bits the shaders were built with.
	FrameStats stats;
	PassTimer passTimer; // Code Modification - Split Radiance Cascades Pass Timing

	bool CompileShaders(uint32_t experimental, std::string& error)
	{
		if (shadersReady && experimental == compiledExperimental) return true;
		std::wstring own, shared;
		SourceReader reader = nullptr;
		FindShaderDirectories(own, shared, reader);
		if (!Compile(device.Get(), own, shared, reader, 1, "SRCInsertCS", experimental, insert, error) ||
			!Compile(device.Get(), own, shared, reader, 7, "SRCRetainCS", experimental, retain, error) ||
			!Compile(device.Get(), own, shared, reader, 2, "SRCAllocateCS", experimental, allocate, error) ||
			!Compile(device.Get(), own, shared, reader, 3, "SRCTraceCS", experimental, trace, error) ||
			!Compile(device.Get(), own, shared, reader, 4, "SRCResolveCS", experimental, resolve, error) ||
			!Compile(device.Get(), own, shared, reader, 5, "SRCMergeCS", experimental, merge, error) ||
			!Compile(device.Get(), own, shared, reader, 6, "SRCGatherCS", experimental, gather, error))
			return false;
		// Code Modification - Split Radiance Cascades Performance: the half-resolution gather pass exists only with its bit.
		if ((experimental & ExpHalfGather) && !Compile(device.Get(), own, shared, reader, 8, "SRCGatherLowCS", experimental, gatherLow, error))
			return false;
		// End of Code Modification - Split Radiance Cascades Performance
		if (reader && !shadersReady)
			CryLogAlways("Split Radiance Cascades: compute shader sources loaded through CryPak.");
		// Code Modification - Split Radiance Cascades Experimental: log the active bits once per change.
		if (shadersReady || experimental != 0u)
			CryLogAlways("Split Radiance Cascades: shader feature bits %u (e_ti_SRC_Performance; 0 = original path).", experimental);
		// End of Code Modification - Split Radiance Cascades Experimental
		compiledExperimental = experimental;
		shadersReady = true;
		return true;
	}

	bool CreateStaticResources(std::string& error)
	{
		if (constants[0]) return true; // Code Modification - Split Radiance Cascades DX12 Constants
		D3D11_BUFFER_DESC cb = {};
#if defined(CRY_RENDERER_DIRECT3D) && CRY_RENDERER_DIRECT3D == 120
		cb.ByteWidth = (sizeof(Constants) + 255) & ~255u; // Constant buffers are allocated in 256-byte units on this backend.
#else
		cb.ByteWidth = sizeof(Constants);
#endif
		cb.Usage = D3D11_USAGE_DEFAULT;
		cb.BindFlags = D3D11_BIND_CONSTANT_BUFFER;
		// Code Modification - Split Radiance Cascades DX12 Constants: one buffer per cascade index.
		for (ComPtr<ID3D11Buffer>& buffer : constants)
			if (!Check(device->CreateBuffer(&cb, nullptr, buffer.GetAddressOf()), "Create constants", error)) return false;
		// End of Code Modification - Split Radiance Cascades DX12 Constants
#if defined(CRY_RENDERER_DIRECT3D) && CRY_RENDERER_DIRECT3D == 120
		// Code Modification - Split Radiance Cascades DX12 Lean Submission
		cb.ByteWidth *= MaxCascades;
		if (!Check(device->CreateBuffer(&cb, nullptr, packedConstants.GetAddressOf()), "Create packed constants", error)) return false;
		// End of Code Modification - Split Radiance Cascades DX12 Lean Submission
#endif
		D3D11_SAMPLER_DESC samplerDesc = {};
		samplerDesc.Filter = D3D11_FILTER_MIN_MAG_MIP_LINEAR;
		samplerDesc.AddressU = samplerDesc.AddressV = samplerDesc.AddressW = D3D11_TEXTURE_ADDRESS_WRAP;
		samplerDesc.MaxLOD = std::numeric_limits<float>::max();
		samplerDesc.ComparisonFunc = D3D11_COMPARISON_NEVER;
		if (!Check(device->CreateSamplerState(&samplerDesc, sampler.GetAddressOf()), "Create sampler", error)) return false;
		D3D11_TEXTURE2D_DESC white = {};
		white.Width = white.Height = white.MipLevels = white.ArraySize = 1;
		white.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
		white.SampleDesc.Count = 1;
#if defined(CRY_RENDERER_DIRECT3D) && CRY_RENDERER_DIRECT3D == 120
		white.Usage = D3D11_USAGE_DEFAULT; // The D3D12 layer accepts only default usage (see Probe GI DX12 Fallback Texture).
#else
		white.Usage = D3D11_USAGE_IMMUTABLE;
#endif
		white.BindFlags = D3D11_BIND_SHADER_RESOURCE;
		const UINT whitePixel = 0xffffffffu;
		D3D11_SUBRESOURCE_DATA initial = {};
		initial.pSysMem = &whitePixel;
		initial.SysMemPitch = initial.SysMemSlicePitch = sizeof(whitePixel);
		if (!Check(device->CreateTexture2D(&white, &initial, whiteTexture.GetAddressOf()), "Create material fallback", error)) return false;
		D3D11_SHADER_RESOURCE_VIEW_DESC whiteView = {};
		whiteView.Format = white.Format;
		whiteView.ViewDimension = D3D11_SRV_DIMENSION_TEXTURE2DARRAY;
		whiteView.Texture2DArray.MipLevels = whiteView.Texture2DArray.ArraySize = 1;
		if (!Check(device->CreateShaderResourceView(whiteTexture.Get(), &whiteView, whiteSRV.GetAddressOf()), "Create material fallback SRV", error)) return false;
		if (!MakeBuffer(device.Get(), MaxLights, sizeof(ProbeGI::DX11::Light), false, false, lights, error)) return false;
		// Code Modification - RT Reflections Blend Layer: SSvoBvhHitMaterialMaps grew from 64 to 112 bytes with the blend layer fields.
		if (!MakeBuffer(device.Get(), 1, 112, false, false, emptyHitMaps, error)) return false; // Code Modification - RT Reflections Vegetation Translucency
		// End of Code Modification - RT Reflections Blend Layer
		// Bound in place of the bounce cache when e_ti_SRC_BounceCacheSize is 0, because D3D12 needs every declared slot.
		if (!MakeBuffer(device.Get(), 1, 16, true, false, emptyBounceCache, error)) return false;
		if (!MakeBuffer(device.Get(), CounterCount, 4, true, true, counters, error)) return false;
		for (auto& buffer : staging)
		{
			D3D11_BUFFER_DESC desc = {};
			desc.ByteWidth = CounterCount * 4;
			desc.Usage = D3D11_USAGE_STAGING;
			desc.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
			if (!Check(device->CreateBuffer(&desc, nullptr, buffer.GetAddressOf()), "Create statistics readback", error)) return false;
		}
		return true;
	}

	bool ConfigureLayout(const Layout& wanted, std::string& error)
	{
		if (resourcesReady && layout == wanted) return true;
		resourcesReady = false;
		historyValid = false;
		layout = wanted;
		uint32_t totalProbes = 0, totalBins = 0;
		for (uint32_t n = 0; n < MaxCascades; ++n)
		{
			if (n >= wanted.cascades) { capacity[n] = 0; directions[n] = 1; probeBase[n] = totalProbes; binBase[n] = totalBins; continue; }
			// Surface probes thin out by about 4x per cascade; the extra headroom covers the four-neighbor insertion.
			capacity[n] = n == 0 ? wanted.probeBudget : std::max<uint32_t>(1024u, wanted.probeBudget >> (2u * n - 1u));
			directions[n] = wanted.baseDirections << n;
			probeBase[n] = totalProbes;
			binBase[n] = totalBins;
			totalProbes += capacity[n];
			const uint64_t bins = uint64_t(totalBins) + uint64_t(capacity[n]) * directions[n] * directions[n];
			if (bins > (64u << 20)) { error = "Split Radiance Cascades: the probe budget exceeds the bin limit"; return false; }
			totalBins = uint32_t(bins);
		}
		hashCapacity = 65536u;
		while (hashCapacity < totalProbes * 5u / 2u) hashCapacity <<= 1u;
		for (uint32_t i = 0; i < 2; ++i)
		{
			if (!MakeBuffer(device.Get(), hashCapacity, SlotStride, true, true, slots[i], error) ||
				!MakeBuffer(device.Get(), totalBins, 12, true, false, resolved[i], error))
				return false;
		}
		if (!MakeBuffer(device.Get(), totalProbes, 16, true, false, probeInfo, error) ||
			!MakeBuffer(device.Get(), totalBins, 16, true, true, accum, error))
			return false;
		// Cache keys are probe cells, so a new spacing invalidates every stored position.
		bounceCacheDirty = true;
		const double megabytes = (double(hashCapacity) * SlotStride * 2 + double(totalBins) * (16 + 24) + double(totalProbes) * 16) / (1024.0 * 1024.0);
		CryLogAlways("Split Radiance Cascades: %u cascades, %u probes, %u direction bins, hash %u slots, %.1f MB.",
			wanted.cascades, totalProbes, totalBins, hashCapacity, megabytes);
		resourcesReady = true;
		return true;
	}

	// Persistent world-space irradiance of cascade 0 probes, read at ray hits for multiple bounces (16 bytes per entry).
	// Code Modification - SRC Reflection Field: with a host allocator the entries live in its engine buffer.
	bool ConfigureBounceCache(uint32_t wanted, ProbeGI::DX11::FieldBufferAllocator allocate, void* allocateContext, std::string& error)
	{
		if (wanted == bounceCacheCapacity && (wanted == 0 || bounceCache.resource)) return true;
		bounceCache = Buffer();
		bounceCacheCapacity = 0;
		if (wanted == 0) return true;
		if (allocate)
		{
			ID3D11Buffer* resource = allocate(allocateContext, wanted, 16, true, nullptr);
			if (!resource)
			{
				error = "Split Radiance Cascades: could not allocate the bounce cache";
				return false;
			}
			if (!AdoptBuffer(device.Get(), resource, wanted, 16, bounceCache, error))
			{
				bounceCache = Buffer();
				return false;
			}
		}
		else if (!MakeBuffer(device.Get(), wanted, 16, true, true, bounceCache, error)) return false;
		// End of Code Modification - SRC Reflection Field
		bounceCacheCapacity = wanted;
		bounceCacheDirty = true;
		CryLogAlways("Split Radiance Cascades: bounce cache %u entries, %.1f MB.", wanted, double(wanted) * 16.0 / (1024.0 * 1024.0));
		return true;
	}

	// Code Modification - Split Radiance Cascades Performance: half-resolution gather target, created on first use.
	bool ConfigureGatherLow(bool wanted, uint32_t w, uint32_t h, std::string& error)
	{
		const uint32_t lowWidth = wanted ? (w + 1u) / 2u : 0u, lowHeight = wanted ? (h + 1u) / 2u : 0u;
		if (lowWidth == gatherLowWidth && lowHeight == gatherLowHeight) return true;
		gatherLowTexture.Reset(); gatherLowSRV.Reset(); gatherLowUAV.Reset();
		gatherLowWidth = gatherLowHeight = 0;
		if (!wanted) return true;
		D3D11_TEXTURE2D_DESC d = {};
		d.Width = lowWidth; d.Height = lowHeight; d.MipLevels = d.ArraySize = 1;
		d.Format = DXGI_FORMAT_R16G16B16A16_FLOAT; // Irradiance before AO and coverage; half precision is plenty for E / pi.
		d.SampleDesc.Count = 1;
		d.Usage = D3D11_USAGE_DEFAULT;
		d.BindFlags = D3D11_BIND_SHADER_RESOURCE | D3D11_BIND_UNORDERED_ACCESS;
		if (!Check(device->CreateTexture2D(&d, nullptr, gatherLowTexture.GetAddressOf()), "Create half-resolution gather", error)) return false;
		D3D11_SHADER_RESOURCE_VIEW_DESC read = {};
		read.Format = d.Format;
		read.ViewDimension = D3D11_SRV_DIMENSION_TEXTURE2D;
		read.Texture2D.MipLevels = 1;
		D3D11_UNORDERED_ACCESS_VIEW_DESC write = {};
		write.Format = d.Format;
		write.ViewDimension = D3D11_UAV_DIMENSION_TEXTURE2D;
		if (!Check(device->CreateShaderResourceView(gatherLowTexture.Get(), &read, gatherLowSRV.GetAddressOf()), "Create half-resolution gather SRV", error) ||
			!Check(device->CreateUnorderedAccessView(gatherLowTexture.Get(), &write, gatherLowUAV.GetAddressOf()), "Create half-resolution gather UAV", error))
			return false;
		gatherLowWidth = lowWidth;
		gatherLowHeight = lowHeight;
		return true;
	}

	// Bounce cache key filter, created on first use. A new filter is empty while the cache may hold entries stored
	// without it, so the cache is cleared too: a clear bit must always mean "never stored".
	bool ConfigureCacheFilter(bool wanted, std::string& error)
	{
		if (wanted == (cacheFilter.resource.Get() != nullptr)) return true;
		cacheFilter = Buffer();
		if (!wanted) return true;
		if (!MakeBuffer(device.Get(), CacheFilterWords, 4, true, true, cacheFilter, error)) return false;
		bounceCacheDirty = true;
		return true;
	}
	// End of Code Modification - Split Radiance Cascades Performance

	bool Resize(uint32_t w, uint32_t h, std::string& error)
	{
		if (output && w == width && h == height) return true;
		output.Reset(); outputSRV.Reset(); outputUAV.Reset();
		D3D11_TEXTURE2D_DESC d = {};
		d.Width = w; d.Height = h; d.MipLevels = d.ArraySize = 1;
		d.Format = DXGI_FORMAT_R32G32B32A32_FLOAT; // Matches the host's ProbeGI_Copy target for CopyResource.
		d.SampleDesc.Count = 1;
		d.Usage = D3D11_USAGE_DEFAULT;
		d.BindFlags = D3D11_BIND_SHADER_RESOURCE | D3D11_BIND_UNORDERED_ACCESS;
		if (!Check(device->CreateTexture2D(&d, nullptr, output.GetAddressOf()), "Create output", error)) return false;
		D3D11_SHADER_RESOURCE_VIEW_DESC read = {};
		read.Format = d.Format;
		read.ViewDimension = D3D11_SRV_DIMENSION_TEXTURE2D;
		read.Texture2D.MipLevels = 1;
		D3D11_UNORDERED_ACCESS_VIEW_DESC write = {};
		write.Format = d.Format;
		write.ViewDimension = D3D11_UAV_DIMENSION_TEXTURE2D;
		if (!Check(device->CreateShaderResourceView(output.Get(), &read, outputSRV.GetAddressOf()), "Create output SRV", error) ||
			!Check(device->CreateUnorderedAccessView(output.Get(), &write, outputUAV.GetAddressOf()), "Create output UAV", error))
			return false;
		width = w;
		height = h;
		return true;
	}

	// Code Modification - Split Radiance Cascades DX12 Constants: upload every cascade index variant up front, then
	// switch between them with a bind only.
	void UploadConstants(ID3D11DeviceContext* context, Constants cb)
	{
#if defined(CRY_RENDERER_DIRECT3D) && CRY_RENDERER_DIRECT3D == 120
		// Code Modification - Split Radiance Cascades DX12 Lean Submission: same contents as the per-index buffers, one upload.
		if (packedActive)
		{
			constexpr size_t stride = (sizeof(Constants) + 255) & ~size_t(255);
			std::array<uint8_t, stride * MaxCascades> packed = {};
			for (uint32_t index = 0; index < MaxCascades; ++index)
			{
				cb.cascadeIndex = index;
				std::memcpy(packed.data() + stride * index, &cb, sizeof(cb));
			}
			context->UpdateSubresource(packedConstants.Get(), 0, nullptr, packed.data(), UINT(packed.size()), UINT(packed.size()));
			return;
		}
		// End of Code Modification - Split Radiance Cascades DX12 Lean Submission
#endif
		for (uint32_t index = 0; index < MaxCascades; ++index)
		{
			cb.cascadeIndex = index;
#if defined(CRY_RENDERER_DIRECT3D) && CRY_RENDERER_DIRECT3D == 120
			std::array<uint8_t, (sizeof(Constants) + 255) & ~size_t(255)> padded = {};
			std::memcpy(padded.data(), &cb, sizeof(cb));
			context->UpdateSubresource(constants[index].Get(), 0, nullptr, padded.data(), sizeof(padded), sizeof(padded));
#else
			context->UpdateSubresource(constants[index].Get(), 0, nullptr, &cb, 0, 0);
#endif
		}
	}

	void BindConstants(ID3D11DeviceContext* context, uint32_t cascadeIndex)
	{
#if defined(CRY_RENDERER_DIRECT3D) && CRY_RENDERER_DIRECT3D == 120
		// Code Modification - Split Radiance Cascades DX12 Lean Submission: offsets and sizes count 16-byte constants.
		if (packedActive)
		{
			constexpr UINT stride = UINT((sizeof(Constants) + 255) & ~size_t(255));
			ID3D11Buffer* packed = packedConstants.Get();
			const UINT first = std::min(cascadeIndex, MaxCascades - 1) * (stride / 16u), count = stride / 16u;
			context->CSSetConstantBuffers1(0, 1, &packed, &first, &count);
			return;
		}
		// End of Code Modification - Split Radiance Cascades DX12 Lean Submission
#endif
		ID3D11Buffer* buffer = constants[std::min(cascadeIndex, MaxCascades - 1)].Get();
		context->CSSetConstantBuffers(0, 1, &buffer);
	}
	// End of Code Modification - Split Radiance Cascades DX12 Constants
};

// Code Modification - GI Shader Prewarm: The permutation follows the e_ti_SRC_Performance level the host read on the render
// thread (console variables are not read here); a later change of
// that setting compiles on the render thread as before.
bool PrewarmShaders(int performanceLevel, const volatile bool* cancel, std::string& error)
{
	std::wstring own, shared;
	SourceReader reader = nullptr;
	FindShaderDirectories(own, shared, reader);
	const uint32_t experimental = GetPerformanceLevel(performanceLevel).shaderBits & ExpAll;
	struct Entry { int pass; const char* entry; };
	static const Entry entries[] = { {1, "SRCInsertCS"}, {7, "SRCRetainCS"}, {2, "SRCAllocateCS"}, {3, "SRCTraceCS"},
		{4, "SRCResolveCS"}, {5, "SRCMergeCS"}, {6, "SRCGatherCS"}, {8, "SRCGatherLowCS"} };
	// Code Modification - GI Shader Prewarm Parallel
	std::vector<Entry> needed;
	for (const Entry& entry : entries)
		if (entry.pass != 8 || (experimental & ExpHalfGather))
			needed.push_back(entry);
	return ProbeGI::DX11::CompileInParallel(needed.size(), [&](size_t index, std::string& message)
	{
		ComPtr<ID3D11ComputeShader> unused;
		return Compile(nullptr, own, shared, reader, needed[index].pass, needed[index].entry, experimental, unused, message);
	}, cancel, error);
	// End of Code Modification - GI Shader Prewarm Parallel
}
// End of Code Modification - GI Shader Prewarm

Renderer::Renderer() : m(new Impl) {}
Renderer::~Renderer() = default;
ID3D11Texture2D* Renderer::GetOutputTexture() const { return m->output.Get(); }
const FrameStats& Renderer::GetStats() const { return m->stats; }
// Code Modification - SRC Reflection Field
void Renderer::SetBounceCacheAllocator(ProbeGI::DX11::FieldBufferAllocator allocate, void* context)
{
	bounceCacheAllocate = allocate;
	bounceCacheAllocateContext = context;
}

bool Renderer::GetReflectionLookup(ReflectionLookup& lookup) const
{
	// historyValid is set only at the end of a rendered frame; a new layout, cache or device clears it, and the cache is
	// cleared on the next frame before it is written, so a valid lookup never sees entries of another configuration.
	if (!m->historyValid || !m->bounceCacheCapacity || !m->bounceCache.resource)
		return false;
	lookup = m->reflection;
	lookup.cache = m->bounceCache.resource.Get();
	return true;
}
// End of Code Modification - SRC Reflection Field

bool Renderer::Render(ID3D11Device* device, ID3D11DeviceContext* context,
                      const ProbeGI::DX11::SceneBindings& scene, const ProbeGI::DX11::Lighting& lighting,
                      const ProbeGI::DX11::ViewInputs& view, const SkyInputs& sky, uint64_t frame, std::string& error)
{
	error.clear();
	if (!device || !context || !view.worldPosition || !view.worldNormalAO || !view.width || !view.height)
	{
		error = "Split Radiance Cascades: missing device or view inputs";
		return false;
	}
	if (m->device.Get() != device)
		m.reset(new Impl);
	m->device = device;
	// Code Modification - Split Radiance Cascades Performance: e_ti_SRC_Performance selects a level; each level enables
	// a set of shader features (compiled as their own permutation) and its internal parameters. 0 = original path.
	const PerformanceLevel performance = GetPerformanceLevel(ReadInt("e_ti_SRC_Performance", 0));
	const uint32_t experimental = performance.shaderBits & ExpAll;
	// End of Code Modification - Split Radiance Cascades Performance
	if (!m->CreateStaticResources(error) || !m->CompileShaders(experimental, error))
		return false;

	Layout wanted;
	wanted.baseDirections = uint32_t(clamp_tpl(ReadInt("e_ti_SRC_BaseDirections", 4), 2, 8));
	// Each cascade doubles the direction grid; the merge needs exact 2 x 2 children. The top grid stays <= 32 x 32:
	// a 64 x 64 top cascade (BaseDirections 8 with 4 cascades) needed 9.4M bins and 369 MB for no visible gain.
	uint32_t maxCascades = 1;
	while (maxCascades < MaxCascades && (wanted.baseDirections << maxCascades) <= 32u) ++maxCascades;
	wanted.cascades = uint32_t(clamp_tpl(ReadInt("e_ti_SRC_Cascades", 4), 2, int(maxCascades)));
	// Code Modification - Split Radiance Cascades Probe Budget Default: Same fallback as the registered CVar default.
	wanted.probeBudget = uint32_t(clamp_tpl(ReadInt("e_ti_SRC_ProbeBudget", 65536) /* Code Modification - Split Radiance Cascades Probe Budget Default: same as the CVar default */, 1024, 262144));
	// End of Code Modification - Split Radiance Cascades Probe Budget Default
	wanted.spacing = clamp_tpl(ReadFloat("e_ti_SRC_ProbeSpacing", 0.25f), 0.05f, 4.0f);
	// Code Modification - Split Radiance Cascades Bounce Cache: Power of two entries, 0 turns multiple bounces off.
	const int cacheRequest = clamp_tpl(ReadInt("e_ti_SRC_BounceCacheSize", 131072), 0, 1 << 22);
	uint32_t cacheEntries = 0;
	if (cacheRequest > 0)
	{
		cacheEntries = 4096u;
		while (cacheEntries < uint32_t(cacheRequest)) cacheEntries <<= 1u;
	}
	// End of Code Modification - Split Radiance Cascades Bounce Cache
	if (!m->ConfigureLayout(wanted, error) || !m->ConfigureBounceCache(cacheEntries, bounceCacheAllocate, bounceCacheAllocateContext, error) // Code Modification - SRC Reflection Field
		|| !m->Resize(view.width, view.height, error))
		return false;
	// Code Modification - Split Radiance Cascades Performance: resources of the active level only.
	if (!m->ConfigureGatherLow((experimental & ExpHalfGather) != 0u, view.width, view.height, error) ||
		!m->ConfigureCacheFilter((experimental & ExpCacheFilter) != 0u, error))
		return false;
	// End of Code Modification - Split Radiance Cascades Performance

	// Without scene bindings (a BVH rebuild in progress) the previous merged field cannot be regathered for the new
	// G-buffer, because the merged radiance is rebuilt each frame from traced samples. Keep the last output instead.
	if (!scene.allowTraceUpdates || !scene.tlas || !scene.instances || !scene.blas || !scene.triangles || !scene.attributes || !scene.materials)
		return m->output != nullptr && m->frameCounter > 0;

	const uint32_t current = m->current;
	const uint32_t previous = current ^ 1u;
	Constants cb = {};
	cb.width = view.width;
	cb.height = view.height;
	cb.frame = m->frameCounter;
	cb.cascades = wanted.cascades;
	cb.spacing = wanted.spacing;
	cb.lodDistance = clamp_tpl(ReadFloat("e_ti_SRC_LodDistance", 6.0f), 0.5f, 1000.0f);
	cb.lodBlend = clamp_tpl(ReadFloat("e_ti_SRC_LodBlend", 0.25f), 0.01f, 0.5f);
	cb.lodWarm = std::min(cb.lodBlend * 2.0f, 0.75f);
	cb.maxLod = uint32_t(clamp_tpl(ReadInt("e_ti_SRC_MaxLod", 5), 0, 6));
	cb.hashMask = m->hashCapacity - 1u;
	cb.insertStride = uint32_t(clamp_tpl(ReadInt("e_ti_SRC_InsertStride", 2), 1, 4));
	cb.rayStride = uint32_t(clamp_tpl(ReadInt("e_ti_SRC_RayStride", 2), 1, 4));
	cb.rayStride = std::max(cb.rayStride, performance.minRayStride); // Code Modification - Split Radiance Cascades Performance
	cb.intervalScale = clamp_tpl(ReadFloat("e_ti_SRC_IntervalScale", 1.0f), 0.25f, 4.0f);
	cb.maxDistance = clamp_tpl(ReadFloat("e_ti_SRC_MaxDistance", 200.0f), 4.0f, 2000.0f);
	cb.rayBias = clamp_tpl(ReadFloat("e_ti_SRC_RayBias", 0.02f), 0.001f, 0.5f);
	cb.historySamples = clamp_tpl(ReadFloat("e_ti_SRC_HistorySamples", 256.0f), 1.0f, 65535.0f);
	cb.historyResetWeight = clamp_tpl(ReadFloat("e_ti_SRC_HistoryResetSamples", 4.0f), 0.0f, cb.historySamples);
	cb.bounceGain = clamp_tpl(ReadFloat("e_ti_SRC_BounceGain", 0.95f), 0.0f, 0.98f);
	cb.radianceClamp = clamp_tpl(ReadFloat("e_ti_SRC_RadianceClamp", 32.0f), 1.0f, 512.0f);
	cb.fireflyRatio = std::max(ReadFloat("e_ti_SRC_FireflyRatio", 0.0f), 0.0f);
	const float emissionOverride = ReadFloat("e_ti_SRC_EmissionScale", -1.0f);
	cb.emissionScale = emissionOverride >= 0.0f ? emissionOverride : std::max(ReadFloat("e_ti_ProbeGI_EmissionScale", 0.1f), 0.0f);
	cb.planeFalloff = std::max(ReadFloat("e_ti_SRC_PlaneFalloff", 4.0f), 0.0f);
	cb.bounceCacheMask = m->bounceCacheCapacity ? m->bounceCacheCapacity - 1u : 0u;
	cb.retainFrames = uint32_t(clamp_tpl(ReadInt("e_ti_SRC_RetainFrames", 60), 0, 255));
	// Code Modification - Split Radiance Cascades Performance: converged-bin ray skipping parameters of the level.
	cb.expSkipRatio = performance.skipRatio;
	cb.expConvergedSamples = cb.historySamples * performance.convergedFraction;
	// End of Code Modification - Split Radiance Cascades Performance
	cb.debugMode = uint32_t(clamp_tpl(ReadInt("e_ti_SRC_Debug", 0), 0, 5));
	cb.lightCount = std::min(lighting.lightCount, MaxLights);
	cb.camera[0] = view.cameraPosition.x; cb.camera[1] = view.cameraPosition.y; cb.camera[2] = view.cameraPosition.z;
	const float skyScale = std::max(ReadFloat("e_ti_SRC_SkyScale", 1.0f), 0.0f);
	cb.skyUpper[0] = sky.top.x * skyScale; cb.skyUpper[1] = sky.top.y * skyScale; cb.skyUpper[2] = sky.top.z * skyScale;
	cb.skyLower[0] = sky.bottom.x * skyScale; cb.skyLower[1] = sky.bottom.y * skyScale; cb.skyLower[2] = sky.bottom.z * skyScale;
	cb.liveSkyScale = skyScale;
	cb.coverageCenter[0] = scene.coverageCenter.x; cb.coverageCenter[1] = scene.coverageCenter.y; cb.coverageCenter[2] = scene.coverageCenter.z;
	cb.coverageRadius = scene.coverageRadius;
	cb.tlasCount = scene.tlasCount;
	cb.instanceCount = scene.instanceCount;
	cb.materialTextureSize = scene.materialAtlas ? scene.materialTextureSize : 0u;
	for (uint32_t n = 0; n < MaxCascades; ++n)
	{
		cb.probeCapacity[n] = m->capacity[n];
		cb.probeBase[n] = m->probeBase[n];
		cb.binBase[n] = m->binBase[n];
		cb.directions[n] = m->directions[n];
	}
	const int skyMiss = clamp_tpl(ReadInt("e_ti_SRC_SkyMiss", 1), 0, 2);
	cb.flags = (skyMiss ? FlagSkyMiss : 0u) | (skyMiss == 2 ? FlagStrictCoverage : 0u)
		| (m->historyValid ? FlagHistory : 0u)
		| (scene.hitMaterialMaps ? FlagEmissionMaps : 0u)
		| (scene.skyEnvironment && scene.skyEnvironmentScale > 0.0f ? FlagLiveSky : 0u)
		| (scene.coverageComplete && scene.coverageRadius > 0.0f ? FlagCoverage : 0u)
		| (m->historyValid && lighting.revision != m->lastLightingRevision ? FlagLightingReset : 0u)
		| (m->historyValid && cb.bounceGain > 0.0f && m->bounceCacheCapacity ? FlagBounce : 0u);
	m->lastLightingRevision = lighting.revision;
	// Code Modification - SRC Reflection Field: the reflection lookup rebuilds the cache keys with these values.
	std::copy(cb.camera, cb.camera + 3, m->reflection.camera);
	m->reflection.spacing = cb.spacing;
	m->reflection.lodDistance = cb.lodDistance;
	m->reflection.lodBlend = cb.lodBlend;
	m->reflection.rayBias = cb.rayBias;
	m->reflection.maxLod = cb.maxLod;
	// End of Code Modification - SRC Reflection Field
	// Bounce light stored under the old lighting would keep lighting off-screen surfaces after a switch; drop it.
	if (!m->historyValid || (cb.flags & FlagLightingReset) != 0u)
		m->bounceCacheDirty = true;

	// The host has already cleared the engine's state cache; restore a clean compute stage on exit for its next pass.
#if defined(CRY_RENDERER_DIRECT3D) && CRY_RENDERER_DIRECT3D == 120
	context->ResetCachedState(false, true);
#endif
	// Code Modification - Split Radiance Cascades DX12 Lean Submission: e_ti_SRC_DX12Lean bits; 0 (and DX11) keep the original path.
#if defined(CRY_RENDERER_DIRECT3D) && CRY_RENDERER_DIRECT3D == 120
	const int lean = ReadInt("e_ti_SRC_DX12Lean", 0);
#else
	const int lean = 0;
#endif
	m->packedActive = (lean & LeanPackedConstants) != 0 && m->packedConstants.Get() != nullptr;
	const bool skipResolveBarriers = (lean & LeanResolveBarriers) != 0;
	if (lean & LeanUsedSlots)
		ClearComputeUsed(context);
	else
	// End of Code Modification - Split Radiance Cascades DX12 Lean Submission
	ClearCompute(context);
	if (cb.lightCount)
	{
		D3D11_BOX box = {};
		box.right = cb.lightCount * sizeof(ProbeGI::DX11::Light);
		box.bottom = box.back = 1;
		context->UpdateSubresource(m->lights.resource.Get(), 0, &box, lighting.lights, 0, 0);
	}
	const UINT zero[4] = {};
	context->ClearUnorderedAccessViewUint(m->slots[current].clearUAV.Get(), zero);
	context->ClearUnorderedAccessViewUint(m->counters.clearUAV.Get(), zero);
	context->ClearUnorderedAccessViewUint(m->accum.clearUAV.Get(), zero);
	if (m->bounceCacheCapacity && m->bounceCacheDirty)
	{
		context->ClearUnorderedAccessViewUint(m->bounceCache.clearUAV.Get(), zero);
		// Code Modification - Split Radiance Cascades Performance: the key filter describes the cache contents.
		if (m->cacheFilter.resource.Get())
			context->ClearUnorderedAccessViewUint(m->cacheFilter.clearUAV.Get(), zero);
		// End of Code Modification - Split Radiance Cascades Performance
		m->bounceCacheDirty = false;
	}

	const Buffer& bounceCache = m->bounceCacheCapacity ? m->bounceCache : m->emptyBounceCache;
	ID3D11Buffer* constantBuffer = m->constants[0].Get(); // Code Modification - Split Radiance Cascades DX12 Constants
	ID3D11SamplerState* samplerState = m->sampler.Get();
	ID3D11ShaderResourceView* sources[14] = {
		m->slots[previous].srv.Get(), m->resolved[previous].srv.Get(), bounceCache.srv.Get(), nullptr,
		nullptr, nullptr, nullptr, m->lights.srv.Get(), nullptr, nullptr, view.worldPosition, view.worldNormalAO,
		view.diffuseAlbedo, scene.skyEnvironment };
	ID3D11ShaderResourceView* geometry[8] = { scene.tlas, scene.instances, scene.blas, scene.triangles, scene.attributes,
		scene.materials, scene.materialAtlas ? scene.materialAtlas : m->whiteSRV.Get(),
		scene.hitMaterialMaps ? scene.hitMaterialMaps : m->emptyHitMaps.srv.Get() };
	ID3D11UnorderedAccessView* targets[7] = { m->outputUAV.Get(), m->slots[current].uav.Get(), m->counters.uav.Get(),
		m->probeInfo.uav.Get(), m->accum.uav.Get(), m->resolved[current].uav.Get(), nullptr };
	const auto bindAll = [&]()
	{
		context->CSSetShaderResources(0, 14, sources);
		context->CSSetShaderResources(50, 8, geometry);
		context->CSSetUnorderedAccessViews(0, 7, targets, nullptr);
		// Code Modification - Split Radiance Cascades DX12 Lean Submission: the packed buffer is bound by range.
		if (m->packedActive)
			m->BindConstants(context, 0);
		else
		// End of Code Modification - Split Radiance Cascades DX12 Lean Submission
		context->CSSetConstantBuffers(0, 1, &constantBuffer);
		context->CSSetSamplers(0, 1, &samplerState);
	};
	const auto dispatchProbes = [&](uint32_t cascade)
	{
		const uint32_t count = m->capacity[cascade];
		context->Dispatch(std::min(count, 1024u), (count + 1023u) / 1024u, 1);
	};
	// Code Modification - Split Radiance Cascades Pass Timing: level 2 = profiler sections, level 3 = this context's own
	// timestamp queries only (the sections would add the engine's timestamps between the passes being measured).
	// SRC_SETUP covers the constant upload and the resource binding before the first dispatch.
	const bool passSections = ReadInt("e_ti_SRC_Stats", 0) == 2; // Code Modification - Split Radiance Cascades Profiling
	const bool passTiming = ReadInt("e_ti_SRC_Stats", 0) >= 3 && m->passTimer.Begin(device, context, "Split Radiance Cascades");
	const auto passMark = [&](const char* name) { if (passTiming) m->passTimer.Mark(context, name); };
	// End of Code Modification - Split Radiance Cascades Pass Timing
	cb.cascadeIndex = 0;
	m->UploadConstants(context, cb); // Code Modification - Split Radiance Cascades DX12 Constants: all cascade indices.
	bindAll();
	passMark("SRC_SETUP"); // Code Modification - Split Radiance Cascades Pass Timing

	{
		PassSection section(passSections, "SRC_INSERT"); // Code Modification - Split Radiance Cascades Profiling
		context->CSSetShader(m->insert.Get(), nullptr, 0);
		context->Dispatch(((cb.width + cb.insertStride - 1) / cb.insertStride + 7) / 8, ((cb.height + cb.insertStride - 1) / cb.insertStride + 7) / 8, 1);
		// Probes that left the view keep their history for e_ti_SRC_RetainFrames frames.
		if (cb.retainFrames && (cb.flags & FlagHistory))
		{
			context->CSSetShader(m->retain.Get(), nullptr, 0);
			context->Dispatch((m->hashCapacity + 63) / 64, 1, 1);
		}
	}
	passMark("SRC_INSERT"); // Code Modification - Split Radiance Cascades Pass Timing
	{
		PassSection section(passSections, "SRC_ALLOCATE"); // Code Modification - Split Radiance Cascades Profiling
		// Two allocation phases: probes inserted this frame first, then retained probes with whatever capacity is left.
		context->CSSetShader(m->allocate.Get(), nullptr, 0);
		for (uint32_t phase = 0; phase < 2; ++phase)
		{
			cb.cascadeIndex = phase;
			m->BindConstants(context, cb.cascadeIndex); // Code Modification - Split Radiance Cascades DX12 Constants
			context->Dispatch((m->hashCapacity + 63) / 64, 1, 1);
		}
	}
	passMark("SRC_ALLOCATE"); // Code Modification - Split Radiance Cascades Pass Timing
	{
		PassSection section(passSections, "SRC_TRACE"); // Code Modification - Split Radiance Cascades Profiling
		cb.cascadeIndex = 0;
		m->BindConstants(context, cb.cascadeIndex); // Code Modification - Split Radiance Cascades DX12 Constants
		// Code Modification - Split Radiance Cascades Performance: the trace tests bounce cache keys against the filter (t3).
		if (experimental & ExpCacheFilter)
		{
			ID3D11ShaderResourceView* filterSource = m->cacheFilter.srv.Get();
			context->CSSetShaderResources(3, 1, &filterSource);
		}
		// End of Code Modification - Split Radiance Cascades Performance
		context->CSSetShader(m->trace.Get(), nullptr, 0);
		context->Dispatch(((cb.width + cb.rayStride - 1) / cb.rayStride + 7) / 8, ((cb.height + cb.rayStride - 1) / cb.rayStride + 7) / 8, 1);
	}
	passMark("SRC_TRACE"); // Code Modification - Split Radiance Cascades Pass Timing
	{
		PassSection section(passSections, "SRC_RESOLVE"); // Code Modification - Split Radiance Cascades Profiling
		context->CSSetShader(m->resolve.Get(), nullptr, 0);
		for (uint32_t cascade = 0; cascade < cb.cascades; ++cascade)
		{
			cb.cascadeIndex = cascade;
			m->BindConstants(context, cb.cascadeIndex); // Code Modification - Split Radiance Cascades DX12 Constants
			// Code Modification - Split Radiance Cascades DX12 Lean Submission: each resolve reads and writes only its own
			// cascade's probe range (inputs come from earlier passes), so the batch needs no barrier between two of them;
			// the last one keeps its barrier for the merge.
#if defined(CRY_RENDERER_DIRECT3D) && CRY_RENDERER_DIRECT3D == 120
			if (skipResolveBarriers && cascade + 1 < cb.cascades)
				context->SkipNextComputeBatchBarrier();
#endif
			// End of Code Modification - Split Radiance Cascades DX12 Lean Submission
			dispatchProbes(cascade);
		}
	}
	passMark("SRC_RESOLVE"); // Code Modification - Split Radiance Cascades Pass Timing
	// The bounce cache is read by the trace (t2) and written by the cascade 0 merge (u6); one buffer is never bound both ways.
	{
		ID3D11ShaderResourceView* noSource = nullptr;
		ID3D11UnorderedAccessView* cacheTarget = bounceCache.uav.Get();
		context->CSSetShaderResources(2, 1, &noSource);
		context->CSSetUnorderedAccessViews(6, 1, &cacheTarget, nullptr);
		// Code Modification - Split Radiance Cascades Performance: the merge store marks keys in the filter (u7).
		if (experimental & ExpCacheFilter)
		{
			ID3D11UnorderedAccessView* filterTarget = m->cacheFilter.uav.Get();
			context->CSSetShaderResources(3, 1, &noSource);
			context->CSSetUnorderedAccessViews(7, 1, &filterTarget, nullptr);
		}
		// End of Code Modification - Split Radiance Cascades Performance
	}
	{
		PassSection section(passSections, "SRC_MERGE"); // Code Modification - Split Radiance Cascades Profiling
		context->CSSetShader(m->merge.Get(), nullptr, 0);
		for (int cascade = int(cb.cascades) - 2; cascade >= 0; --cascade)
		{
			cb.cascadeIndex = uint32_t(cascade);
			m->BindConstants(context, cb.cascadeIndex); // Code Modification - Split Radiance Cascades DX12 Constants
			dispatchProbes(uint32_t(cascade));
		}
	}
	passMark("SRC_MERGE"); // Code Modification - Split Radiance Cascades Pass Timing
	{
		PassSection section(passSections, "SRC_GATHER"); // Code Modification - Split Radiance Cascades Profiling
		cb.cascadeIndex = 0;
		m->BindConstants(context, cb.cascadeIndex); // Code Modification - Split Radiance Cascades DX12 Constants
		// Code Modification - Split Radiance Cascades Performance: half-resolution gather (u7), then upsampled by pass 6 (t3).
		if (experimental & ExpCacheFilter)
		{
			ID3D11UnorderedAccessView* noFilter = nullptr; // Free u7 before the gather uses it.
			context->CSSetUnorderedAccessViews(7, 1, &noFilter, nullptr);
		}
		if (experimental & ExpHalfGather)
		{
			ID3D11UnorderedAccessView* lowTarget = m->gatherLowUAV.Get();
			context->CSSetUnorderedAccessViews(7, 1, &lowTarget, nullptr);
			context->CSSetShader(m->gatherLow.Get(), nullptr, 0);
			context->Dispatch((m->gatherLowWidth + 7) / 8, (m->gatherLowHeight + 7) / 8, 1);
			ID3D11UnorderedAccessView* noTarget = nullptr;
			ID3D11ShaderResourceView* lowSource = m->gatherLowSRV.Get();
			context->CSSetUnorderedAccessViews(7, 1, &noTarget, nullptr);
			context->CSSetShaderResources(3, 1, &lowSource);
		}
		// End of Code Modification - Split Radiance Cascades Performance
		context->CSSetShader(m->gather.Get(), nullptr, 0);
		context->Dispatch((cb.width + 7) / 8, (cb.height + 7) / 8, 1);
	}
	passMark("SRC_GATHER"); // Code Modification - Split Radiance Cascades Pass Timing
	// Code Modification - Split Radiance Cascades DX12 Lean Submission
	if (lean & LeanUsedSlots)
		ClearComputeUsed(context);
	else
	// End of Code Modification - Split Radiance Cascades DX12 Lean Submission
	ClearCompute(context);
	if (passTiming) m->passTimer.End(context); // Code Modification - Split Radiance Cascades Pass Timing

	// Optional occupancy log for tuning e_ti_SRC_ProbeBudget; reads a copy from two frames ago without waiting.
	if (ReadInt("e_ti_SRC_Stats", 0) != 0)
	{
		const uint32_t write = m->frameCounter % ReadbackCount;
		const uint32_t read = (m->frameCounter + 1) % ReadbackCount;
		if (m->stagingPending[read])
		{
			D3D11_MAPPED_SUBRESOURCE mapped = {};
			if (SUCCEEDED(context->Map(m->staging[read].Get(), 0, D3D11_MAP_READ, D3D11_MAP_FLAG_DO_NOT_WAIT, &mapped)))
			{
				const uint32_t* values = static_cast<const uint32_t*>(mapped.pData);
				for (uint32_t n = 0; n < MaxCascades; ++n) m->stats.probes[n] = values[n];
				m->stats.overflow = values[8];
				m->stats.rays = values[10];
				m->stats.deposits = values[11];
				m->stats.valid = true;
				context->Unmap(m->staging[read].Get(), 0);
				m->stagingPending[read] = false;
				if (m->frameCounter % 60u == 0u)
					CryLogAlways("Split Radiance Cascades: probes=%u,%u,%u,%u,%u (capacity %u,%u,%u,%u,%u) overflow=%u rays=%u deposits=%u bounceCache=%u/%u hits",
						values[0], values[1], values[2], values[3], values[4], m->capacity[0], m->capacity[1], m->capacity[2],
						m->capacity[3], m->capacity[4], values[8], values[10], values[11], values[13], values[12]);
			}
		}
		if (!m->stagingPending[write])
		{
			context->CopyResource(m->staging[write].Get(), m->counters.resource.Get());
			m->stagingPending[write] = true;
		}
	}

#if defined(CRY_RENDERER_DIRECT3D) && CRY_RENDERER_DIRECT3D == 120
	context->ResetCachedState(false, true);
#endif
	m->current = previous;
	m->historyValid = true;
	++m->frameCounter;
	(void)frame;
	return true;
}
}
// End of Code Modification - Split Radiance Cascades
