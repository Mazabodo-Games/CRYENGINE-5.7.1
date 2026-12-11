// Copyright 2026 Mazabodo. Custom addition to CRYENGINE 5.7.1, shared with the CRYENGINE community.
// Anyone interested is welcome to use and improve it.

// Code Modification - Surfel GI: Native compute backend of the persistent surfel cache (diffuse GI integration mode 5).
// Included once by SurfelGIHost.inl. Shaders are HLSL sources compiled at runtime with FXC (cs_5_0), which the
// DX11 device and the DX12 device layer both accept, exactly like the Probe GI backend.
#include "SurfelGIDX11.h"
#include <d3dcompiler.h>
#include <wrl/client.h>
#include <algorithm>
#include <array>
#include <cmath>
#include <cstring>
#include <limits>
#include <map>
#include <sstream>
#include <vector>

#pragma comment(lib, "d3dcompiler.lib")

namespace SurfelGI { namespace DX11 {
namespace Detail {
using Microsoft::WRL::ComPtr;

constexpr uint32_t CellsPerCascade = GridResolution * GridResolution * GridResolution;
constexpr uint32_t ScanGroup = 1024;
constexpr uint32_t CounterCount = 8;
constexpr uint32_t ReadbackCount = 3;
constexpr uint32_t RefsPerSurfel = 32; // Average cell references per surfel (lists use the 1.75x reconstruction radius); a dropped reference would make the gather order-dependent.
constexpr uint32_t MomentTexels = 16;  // SG_MOMENT_TEXELS: 4x4 hemispherical depth moments per surfel.
constexpr uint32_t MaxRaysPerSurfel = 64; // SG_MAX_RAYS: stride of the per-ray hit records.
constexpr uint32_t GuideBins = 64; // SG_GUIDE_BINS: 8x8 path-guiding map per surfel.

// Must match cbuffer SGConstants in SurfelGIShared.hlsli.
struct alignas(16) Constants
{
    uint32_t capacity, frame, width, height;
    float camera[3]; float cellSize0;
    uint32_t cascadeCount, refCapacity, updateCapacity, raysPerSurfel;
    uint32_t lightCount, flags, debug, historyFrames;
    float traceDistance, rayBias, emissionScale, radianceClamp;
    float skyUpper[3]; uint32_t skyMissAllowed;
    float skyLower[3]; float liveSkyScale;
    float coverageCenter[3]; float coverageRadius;
    uint32_t tlasCount, instanceCount, coverageComplete, materialTextureSize;
    float coverageTarget, maxCoverage, pixelAngle, pixelRadius;
    uint32_t maxLife, unseenFrames; float feedbackGain, preExposure;
    float minRadius, recycleOccupancy, raySpawnRate; uint32_t inViewInterval;
    int32_t cascadeOrigin[MaxCascades][4];
    float worldToClip[16];
    float filterStrength, visibilityBias; uint32_t adaptiveRays, filterStep; // filterStep: a-trous pass step
};
static_assert(sizeof(Constants) == 400, "Surfel GI constant buffer layout changed");

enum ShaderId
{
    Shader_Initialize, Shader_BeginFrame, Shader_Update,
    Shader_Count, Shader_ScanBlocks, Shader_ScanBlockSums, Shader_AddBlockOffsets, Shader_Fill, Shader_CellLight,
    Shader_Trace, Shader_Integrate, Shader_RaySpawn, Shader_Apply, Shader_Filter, Shader_Total
};

struct ShaderEntry { const wchar_t* file; const char* entry; };
static const ShaderEntry s_shaders[Shader_Total] =
{
    { L"SurfelGIGrid.hlsl", "InitializeSurfelsCS" },
    { L"SurfelGIGrid.hlsl", "BeginFrameCS" },
    { L"SurfelGIGrid.hlsl", "UpdateSurfelsCS" },
    { L"SurfelGICells.hlsl", "CountCellsCS" },
    { L"SurfelGICells.hlsl", "ScanBlocksCS" },
    { L"SurfelGICells.hlsl", "ScanBlockSumsCS" },
    { L"SurfelGICells.hlsl", "AddBlockOffsetsCS" },
    { L"SurfelGICells.hlsl", "FillCellsCS" },
    { L"SurfelGICellLight.hlsl", "BuildCellLightCS" },
    { L"SurfelGITrace.hlsl", "TraceSurfelsCS" },
    { L"SurfelGITrace.hlsl", "IntegrateSurfelsCS" },
    { L"SurfelGIApply.hlsl", "SpawnFromRaysCS" },
    { L"SurfelGIApply.hlsl", "ApplySurfelsCS" },
    { L"SurfelGIFilter.hlsl", "FilterSurfelsCS" },
};

struct Buffer
{
    ComPtr<ID3D11Buffer> resource;
    ComPtr<ID3D11ShaderResourceView> srv;
    ComPtr<ID3D11UnorderedAccessView> uav;
    ComPtr<ID3D11UnorderedAccessView> clearUAV; // Typed view: DX12 clears only typed UAVs.
};

inline bool Check(HRESULT result, const char* action, std::string& error)
{
    if (SUCCEEDED(result))
        return true;
    std::ostringstream s;
    s << action << " failed (HRESULT 0x" << std::hex << static_cast<uint32_t>(result) << ")";
    error = s.str();
    return false;
}

inline bool MakeBuffer(ID3D11Device* device, UINT count, UINT stride, bool writable, bool clearable,
                       Buffer& out, std::string& error)
{
    if (!count || !stride || uint64_t(count) * stride > std::numeric_limits<UINT>::max())
    {
        error = "Invalid structured buffer size";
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
    initial.SysMemPitch = initial.SysMemSlicePitch = desc.ByteWidth;
    if (!Check(device->CreateBuffer(&desc, &initial, out.resource.GetAddressOf()), "Create surfel buffer", error))
        return false;
    D3D11_SHADER_RESOURCE_VIEW_DESC srv = {};
    srv.ViewDimension = D3D11_SRV_DIMENSION_BUFFER;
    srv.Buffer.NumElements = count;
    if (!Check(device->CreateShaderResourceView(out.resource.Get(), &srv, out.srv.GetAddressOf()), "Create surfel buffer SRV", error))
        return false;
    if (!writable)
        return true;
    D3D11_UNORDERED_ACCESS_VIEW_DESC uav = {};
    uav.ViewDimension = D3D11_UAV_DIMENSION_BUFFER;
    uav.Buffer.NumElements = count;
    if (!Check(device->CreateUnorderedAccessView(out.resource.Get(), &uav, out.uav.GetAddressOf()), "Create surfel buffer UAV", error))
        return false;
    if (!clearable)
        return true;
#if defined(CRY_RENDERER_DIRECT3D) && CRY_RENDERER_DIRECT3D == 120
    D3D11_UNORDERED_ACCESS_VIEW_DESC typed = {};
    typed.Format = DXGI_FORMAT_R32_UINT;
    typed.ViewDimension = D3D11_UAV_DIMENSION_BUFFER;
    typed.Buffer.NumElements = UINT(count * stride / sizeof(uint32_t));
    return Check(device->CreateUnorderedAccessView(out.resource.Get(), &typed, out.clearUAV.GetAddressOf()), "Create surfel clear view", error);
#else
    out.clearUAV = out.uav;
    return true;
#endif
}

inline std::wstring Wide(const char* name)
{
    const int n = MultiByteToWideChar(CP_UTF8, 0, name, -1, nullptr, 0);
    if (n <= 0)
        return std::wstring();
    std::wstring result(static_cast<size_t>(n), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, name, -1, &result[0], n);
    result.pop_back();
    return result;
}

inline bool ReadSource(const std::wstring& path, ProbeGI::DX11::ShaderSourceReader reader, std::vector<char>& source)
{
    if (reader)
        return reader(path, source);
    FILE* file = nullptr;
    if (_wfopen_s(&file, path.c_str(), L"rb") || !file)
        return false;
    bool loaded = false;
    if (!fseek(file, 0, SEEK_END))
    {
        const long size = ftell(file);
        if (size > 0 && size <= 16 * 1024 * 1024)
        {
            rewind(file);
            source.resize(static_cast<size_t>(size));
            loaded = fread(source.data(), 1, source.size(), file) == source.size();
        }
    }
    fclose(file);
    return loaded;
}

// Resolves includes first next to the Surfel GI sources, then in the shared CryFX folder (CommonSVOBvh.cfi).
class Includes : public ID3DInclude
{
public:
    Includes(const std::wstring& own, const std::wstring& shared, ProbeGI::DX11::ShaderSourceReader reader)
        : m_own(own), m_shared(shared), m_reader(reader) {}
    HRESULT __stdcall Open(D3D_INCLUDE_TYPE, LPCSTR fileName, LPCVOID, LPCVOID* data, UINT* bytes) override
    {
        if (!fileName || !data || !bytes)
            return E_INVALIDARG;
        const std::wstring name = Wide(fileName);
        for (const std::wstring& root : { m_own, m_shared })
        {
            std::vector<char> source;
            if (!ReadSource(root + L"/" + name, m_reader, source))
                continue;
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
    HRESULT __stdcall Close(LPCVOID data) override
    {
        return m_open.erase(data) ? S_OK : E_INVALIDARG;
    }
private:
    std::wstring m_own, m_shared;
    ProbeGI::DX11::ShaderSourceReader m_reader;
    std::map<const void*, std::unique_ptr<char[]>> m_open;
};

// The expanded source is the cache key, so edits to any included file recompile only what changed.
inline bool Compile(ID3D11Device* device, const std::wstring& directory, const std::wstring& shared,
                    const ShaderEntry& shader, ProbeGI::DX11::ShaderSourceReader reader,
                    ComPtr<ID3D11ComputeShader>& output, std::string& error)
{
    std::vector<char> source;
    if (!ReadSource(directory + L"/" + shader.file, reader, source))
    {
        error = std::string("Cannot read the shader source for ") + shader.entry;
        return false;
    }
    Includes includes(directory, shared, reader);
    ComPtr<ID3DBlob> preprocessed, messages;
    const auto checkCompiler = [&](HRESULT result)
    {
        if (Check(result, shader.entry, error))
            return true;
        if (messages)
            error.append("\n").append(static_cast<const char*>(messages->GetBufferPointer()), messages->GetBufferSize());
        return false;
    };
    if (!checkCompiler(D3DPreprocess(source.data(), source.size(), shader.entry, nullptr, &includes,
        preprocessed.GetAddressOf(), messages.GetAddressOf())))
        return false;
    struct CachedShader { ComPtr<ID3DBlob> source, bytecode; };
    static thread_local std::map<std::string, CachedShader> cache;
    CachedShader& cached = cache[shader.entry];
    if (!cached.source || cached.source->GetBufferSize() != preprocessed->GetBufferSize() ||
        std::memcmp(cached.source->GetBufferPointer(), preprocessed->GetBufferPointer(), preprocessed->GetBufferSize()) != 0)
    {
        ComPtr<ID3DBlob> bytecode;
        // Code Modification - GI Shader Disk Cache: Use bytecode another thread or a previous session compiled from the same expanded source.
        const bool bytecodeCache = ProbeGI::DX11::ShaderBytecodeCacheActive();
        const uint64_t bytecodeKey = bytecodeCache ? ProbeGI::DX11::ShaderBytecodeKey(preprocessed->GetBufferPointer(),
        	preprocessed->GetBufferSize(), std::string("Surfel:") + shader.entry, "cs_5_0 strict O3") : 0;
        std::vector<char> stored;
        if (bytecodeCache && ProbeGI::DX11::FindCachedShaderBytecode(bytecodeKey, stored) && SUCCEEDED(D3DCreateBlob(stored.size(), bytecode.GetAddressOf())))
        	std::memcpy(bytecode->GetBufferPointer(), stored.data(), stored.size());
        else
        {
            bytecode.Reset();
        // End of Code Modification - GI Shader Disk Cache
        if (!checkCompiler(D3DCompile(preprocessed->GetBufferPointer(), preprocessed->GetBufferSize(), shader.entry,
            nullptr, nullptr, shader.entry, "cs_5_0", D3DCOMPILE_ENABLE_STRICTNESS | D3DCOMPILE_OPTIMIZATION_LEVEL3, 0,
            bytecode.GetAddressOf(), messages.ReleaseAndGetAddressOf())))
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
    return Check(device->CreateComputeShader(cached.bytecode->GetBufferPointer(), cached.bytecode->GetBufferSize(),
        nullptr, output.GetAddressOf()), shader.entry, error);
}

// Native dispatches bypass the engine state tracker; leave no compute views bound so its cache stays valid.
inline void UnbindCompute(ID3D11DeviceContext* context)
{
    ID3D11ShaderResourceView* srv[64] = {};
    ID3D11UnorderedAccessView* uav[8] = {};
    context->CSSetShaderResources(0, 64, srv);
    context->CSSetUnorderedAccessViews(0, 8, uav, nullptr);
}

class ScopedComputeState
{
public:
#if defined(CRY_RENDERER_DIRECT3D) && CRY_RENDERER_DIRECT3D == 120
    explicit ScopedComputeState(ID3D11DeviceContext* context) : m_context(context) { m_context->ResetCachedState(false, true); }
    ~ScopedComputeState() { UnbindCompute(m_context); m_context->ResetCachedState(false, true); }
#else
    explicit ScopedComputeState(ID3D11DeviceContext* context) : m_context(context)
    {
        // The host resets its cached state around the native work (see SurfelGIHost.inl); restore only compute.
        m_context->CSGetShader(m_shader.GetAddressOf(), nullptr, nullptr);
        m_context->CSGetConstantBuffers(0, 1, m_constants.GetAddressOf());
        m_context->CSGetSamplers(0, 1, m_sampler.GetAddressOf());
        UnbindCompute(m_context);
    }
    ~ScopedComputeState()
    {
        UnbindCompute(m_context);
        ID3D11Buffer* constants = m_constants.Get();
        ID3D11SamplerState* sampler = m_sampler.Get();
        m_context->CSSetConstantBuffers(0, 1, &constants);
        m_context->CSSetSamplers(0, 1, &sampler);
        m_context->CSSetShader(m_shader.Get(), nullptr, 0);
    }
private:
    ComPtr<ID3D11ComputeShader> m_shader;
    ComPtr<ID3D11Buffer> m_constants;
    ComPtr<ID3D11SamplerState> m_sampler;
#endif
private:
    ID3D11DeviceContext* m_context;
};

inline void CopyVector(float (&target)[3], ProbeGI::Vec3 value)
{
    target[0] = value.x; target[1] = value.y; target[2] = value.z;
}

inline UINT Groups(uint32_t count, uint32_t size) { return static_cast<UINT>((count + size - 1) / size); }
} // namespace Detail

// Code Modification - GI Shader Prewarm: Every Surfel GI compute shader compiled into the bytecode cache without a device, so a
// background thread can do the slow part and the render thread only creates the shader objects.
inline bool PrewarmShaders(const wchar_t* shaderDirectory, const wchar_t* bvhIncludeDirectory,
                           ProbeGI::DX11::ShaderSourceReader sourceReader, const volatile bool* cancel, std::string& error)
{
    // Code Modification - GI Shader Prewarm Parallel
    return ProbeGI::DX11::CompileInParallel(size_t(Detail::Shader_Total), [&](size_t index, std::string& message)
    {
        Detail::ComPtr<ID3D11ComputeShader> unused;
        return Detail::Compile(nullptr, shaderDirectory, bvhIncludeDirectory, Detail::s_shaders[index], sourceReader, unused, message);
    }, cancel, error);
    // End of Code Modification - GI Shader Prewarm Parallel
}
// End of Code Modification - GI Shader Prewarm

struct Renderer::Impl
{
    Detail::ComPtr<ID3D11Device> device;
    Detail::ComPtr<ID3D11DeviceContext> context;
    Detail::ComPtr<ID3D11ComputeShader> shaders[Detail::Shader_Total];
    Detail::Buffer surfels, lights, lastSeen, freeList, counters, updateList, rayResults, rayHits, moments, guide, spawnCandidates, cellLight;
    Detail::Buffer cellCount, cellOffset, blockSums, cellFill, cellRefs;
    Detail::Buffer sceneLights, emptyHitMaterialMaps;
    Detail::ComPtr<ID3D11Buffer> constants;
    Detail::ComPtr<ID3D11Buffer> filterConstants[3]; // Copies of the constants, one per a-trous step (1, 2, 4).
    Detail::ComPtr<ID3D11SamplerState> sampler;
    Detail::ComPtr<ID3D11Texture2D> whiteTexture, output, gather;
    Detail::ComPtr<ID3D11ShaderResourceView> whiteSRV, gatherSRV, outputSRV;
    Detail::ComPtr<ID3D11UnorderedAccessView> outputUAV, gatherUAV;
    struct Readback
    {
        Detail::ComPtr<ID3D11Buffer> staging;
        Detail::ComPtr<ID3D11Query> ready;
        uint64_t frame = 0;
        bool pending = false;
    };
    Readback readbacks[Detail::ReadbackCount];
    Layout layout;
    Statistics statistics;
    uint32_t outputWidth = 0, outputHeight = 0;
    uint32_t refCapacity = 0;
    uint32_t frame = 0;
    // Code Modification - Surfel Reflection Field: grid of the last summary built, for reflection hits.
    float gridCamera[3] = {};
    bool cellLightBuilt = false;
    // Code Modification - Surfel GI Performance Level 4: An even number of filter passes ends in the gather texture, which is
    // then the published one; the original three passes always publish the output texture.
    bool publishGather = false;
    // Frames since creation, and the cascade placement of the last maintenance frame: the frames that only reconstruct
    // must index the cell lists with the placement they were built with.
    uint32_t renderCount = 0;
    int32_t maintenanceOrigin[MaxCascades][4] = {};
    // End of Code Modification - Surfel GI Performance Level 4
    // End of Code Modification - Surfel Reflection Field
    bool needsReset = true;
    bool initialized = false;

    bool ResizeOutput(uint32_t width, uint32_t height, std::string& error)
    {
        if (output && width == outputWidth && height == outputHeight)
            return true;
        D3D11_TEXTURE2D_DESC desc = {};
        desc.Width = width;
        desc.Height = height;
        desc.MipLevels = desc.ArraySize = 1;
        desc.Format = DXGI_FORMAT_R32G32B32A32_FLOAT; // Same format as the Probe GI gather, copied into one target.
        desc.SampleDesc.Count = 1;
        desc.Usage = D3D11_USAGE_DEFAULT;
        desc.BindFlags = D3D11_BIND_SHADER_RESOURCE | D3D11_BIND_UNORDERED_ACCESS;
        Detail::ComPtr<ID3D11Texture2D> texture, raw;
        Detail::ComPtr<ID3D11UnorderedAccessView> uav, rawUAV;
        Detail::ComPtr<ID3D11ShaderResourceView> rawSRV, outSRV;
        D3D11_UNORDERED_ACCESS_VIEW_DESC write = {};
        write.Format = desc.Format;
        write.ViewDimension = D3D11_UAV_DIMENSION_TEXTURE2D;
        D3D11_SHADER_RESOURCE_VIEW_DESC read = {};
        read.Format = desc.Format;
        read.ViewDimension = D3D11_SRV_DIMENSION_TEXTURE2D;
        read.Texture2D.MipLevels = 1;
        // The reconstruction writes the raw gather; the cleanup filter writes the published output.
        if (!Detail::Check(device->CreateTexture2D(&desc, nullptr, texture.GetAddressOf()), "Create surfel output", error) ||
            !Detail::Check(device->CreateUnorderedAccessView(texture.Get(), &write, uav.GetAddressOf()), "Create surfel output UAV", error) ||
            !Detail::Check(device->CreateTexture2D(&desc, nullptr, raw.GetAddressOf()), "Create surfel gather", error) ||
            !Detail::Check(device->CreateUnorderedAccessView(raw.Get(), &write, rawUAV.GetAddressOf()), "Create surfel gather UAV", error) ||
            !Detail::Check(device->CreateShaderResourceView(raw.Get(), &read, rawSRV.GetAddressOf()), "Create surfel gather SRV", error) ||
            !Detail::Check(device->CreateShaderResourceView(texture.Get(), &read, outSRV.GetAddressOf()), "Create surfel output SRV", error))
            return false;
        output = std::move(texture);
        outputUAV = std::move(uav);
        gather = std::move(raw);
        gatherUAV = std::move(rawUAV);
        gatherSRV = std::move(rawSRV);
        outputSRV = std::move(outSRV);
        outputWidth = width;
        outputHeight = height;
        return true;
    }

    void ReadStatistics()
    {
        for (Readback& readback : readbacks)
        {
            // The DX12 device layer always writes the event result, so the query needs real storage.
            BOOL ready = FALSE;
            if (!readback.pending || context->GetData(readback.ready.Get(), &ready, sizeof(ready), D3D11_ASYNC_GETDATA_DONOTFLUSH) != S_OK || !ready)
                continue;
            D3D11_MAPPED_SUBRESOURCE mapped = {};
            if (SUCCEEDED(context->Map(readback.staging.Get(), 0, D3D11_MAP_READ, 0, &mapped)))
            {
                uint32_t values[Detail::CounterCount];
                std::memcpy(values, mapped.pData, sizeof(values));
                context->Unmap(readback.staging.Get(), 0);
                if (readback.frame >= statistics.frame)
                {
                    statistics.free = values[0];
                    statistics.alive = values[1];
                    statistics.updates = values[2];
                    statistics.refs = values[3];
                    statistics.spawned = values[5];
                    statistics.recycled = values[6];
                    statistics.droppedRefs = values[7];
                    statistics.frame = readback.frame;
                }
            }
            readback.pending = false;
        }
    }

    void Dispatch(Detail::ShaderId shader, UINT groupsX, UINT groupsY = 1)
    {
        // One profiler label per pass, so r_profiler shows where the Surfel GI time goes.
        static const char* const s_labels[Detail::Shader_Total] = {
            "SURFEL_INITIALIZE", "SURFEL_BEGIN_FRAME", "SURFEL_UPDATE", "SURFEL_CELL_COUNT", "SURFEL_CELL_SCAN",
            "SURFEL_CELL_SCAN_BLOCKS", "SURFEL_CELL_OFFSETS", "SURFEL_CELL_FILL", "SURFEL_CELL_LIGHT", "SURFEL_TRACE", "SURFEL_INTEGRATE",
            "SURFEL_RAY_SPAWN", "SURFEL_APPLY", "SURFEL_FILTER" };
        PROFILE_LABEL_SCOPE_DYNAMIC(s_labels[shader], "SURFEL_GI_PASS");
        context->CSSetShader(shaders[shader].Get(), nullptr, 0);
        context->Dispatch(groupsX, groupsY, 1);
        Detail::UnbindCompute(context.Get());
    }

    void BindSRV(UINT slot, ID3D11ShaderResourceView* view) { context->CSSetShaderResources(slot, 1, &view); }
    void BindUAV(UINT slot, ID3D11UnorderedAccessView* view) { context->CSSetUnorderedAccessViews(slot, 1, &view, nullptr); }
};

Renderer::Renderer() : m(new Impl) {}
Renderer::~Renderer() = default;
void Renderer::Reset() { m->needsReset = true; }
// Code Modification - Surfel GI Performance Level 4: The texture the last filter pass wrote.
ID3D11Texture2D* Renderer::GetOutputTexture() const { return m->publishGather ? m->gather.Get() : m->output.Get(); }
// End of Code Modification - Surfel GI Performance Level 4
const Statistics& Renderer::GetStatistics() const { return m->statistics; }
// Code Modification - Surfel Reflection Field: adopt a host-owned buffer for the per-cell irradiance summary.
bool Renderer::UseCellLightBuffer(ID3D11Buffer* buffer, std::string& error)
{
    if (!buffer || !m->device)
    {
        error = "Missing reflection cell light buffer";
        return false;
    }
    const UINT count = m->layout.cascadeCount * Detail::CellsPerCascade * 6;
    Detail::Buffer adopted;
    adopted.resource = buffer;
    D3D11_SHADER_RESOURCE_VIEW_DESC srv = {};
    srv.ViewDimension = D3D11_SRV_DIMENSION_BUFFER;
    srv.Buffer.NumElements = count;
    D3D11_UNORDERED_ACCESS_VIEW_DESC uav = {};
    uav.ViewDimension = D3D11_UAV_DIMENSION_BUFFER;
    uav.Buffer.NumElements = count;
    if (!Detail::Check(m->device->CreateShaderResourceView(buffer, &srv, adopted.srv.GetAddressOf()), "Create reflection cell light SRV", error) ||
        !Detail::Check(m->device->CreateUnorderedAccessView(buffer, &uav, adopted.uav.GetAddressOf()), "Create reflection cell light UAV", error))
        return false;
    m->cellLight = adopted;
    m->cellLightBuilt = false;
    return true;
}

bool Renderer::GetReflectionGrid(ReflectionGrid& grid) const
{
    if (!m->cellLightBuilt)
        return false;
    std::copy(m->gridCamera, m->gridCamera + 3, grid.camera);
    grid.cellSize = m->layout.cellSize;
    grid.cascadeCount = m->layout.cascadeCount;
    return true;
}
// End of Code Modification - Surfel Reflection Field

bool Renderer::Initialize(ID3D11Device* device, ID3D11DeviceContext* context, const Layout& layout,
                          const wchar_t* shaderDirectory, const wchar_t* bvhIncludeDirectory,
                          ProbeGI::DX11::ShaderSourceReader sourceReader, std::string& error)
{
    using namespace Detail;
    error.clear();
    m.reset(new Impl);
    if (!device || !context || !shaderDirectory || !bvhIncludeDirectory)
    {
        error = "Surfel GI requires the renderer device, its immediate context and two shader paths";
        return false;
    }
    if (layout.capacity < 1024 || layout.capacity > (1u << 21) || layout.updateCapacity < 64 || layout.updateCapacity > 65536 ||
        layout.cascadeCount < 1 || layout.cascadeCount > MaxCascades || !(layout.cellSize > 0.0f))
    {
        error = "Surfel GI layout is outside the supported range";
        return false;
    }
    m->device = device;
    m->context = context;
    m->layout = layout;
    for (int i = 0; i < Shader_Total; ++i)
        if (!Compile(device, shaderDirectory, bvhIncludeDirectory, s_shaders[i], sourceReader, m->shaders[i], error))
            return false;

    const uint32_t cells = layout.cascadeCount * CellsPerCascade;
    m->refCapacity = layout.capacity * RefsPerSurfel;
    if (!MakeBuffer(device, layout.capacity, 32, true, false, m->surfels, error) ||
        !MakeBuffer(device, layout.capacity, 32, true, false, m->lights, error) ||
        !MakeBuffer(device, layout.capacity, 4, true, false, m->lastSeen, error) ||
        !MakeBuffer(device, layout.capacity, 4, true, false, m->freeList, error) ||
        !MakeBuffer(device, CounterCount, 4, true, false, m->counters, error) ||
        !MakeBuffer(device, layout.updateCapacity, 4, true, false, m->updateList, error) ||
        // Code Modification - Surfel GI Ray Parallel Trace: one radiance record per ray (traced one thread per ray).
        !MakeBuffer(device, layout.updateCapacity * MaxRaysPerSurfel, 16, true, false, m->rayResults, error) ||
        // End of Code Modification - Surfel GI Ray Parallel Trace
        !MakeBuffer(device, layout.updateCapacity * MaxRaysPerSurfel, 16, true, false, m->rayHits, error) ||
        !MakeBuffer(device, layout.capacity * MomentTexels, 8, true, false, m->moments, error) ||
        !MakeBuffer(device, layout.capacity * GuideBins, 4, true, true, m->guide, error) ||
        !MakeBuffer(device, layout.updateCapacity * 2, 16, true, false, m->spawnCandidates, error) ||
        !MakeBuffer(device, cells, 4, true, true, m->cellCount, error) ||
        !MakeBuffer(device, cells, 4, true, false, m->cellOffset, error) ||
        !MakeBuffer(device, cells * 6, 8, true, false, m->cellLight, error) ||
        !MakeBuffer(device, ScanGroup, 4, true, false, m->blockSums, error) ||
        !MakeBuffer(device, cells, 4, true, true, m->cellFill, error) ||
        !MakeBuffer(device, m->refCapacity, 4, true, false, m->cellRefs, error) ||
        !MakeBuffer(device, ProbeGI::DX11::MaxProbeLights, UINT(sizeof(ProbeGI::DX11::Light)), false, false, m->sceneLights, error) ||
        // Code Modification - RT Reflections Blend Layer: SSvoBvhHitMaterialMaps grew from 64 to 112 bytes with the blend layer fields.
        !MakeBuffer(device, 1, 112, false, false, m->emptyHitMaterialMaps, error)) // Code Modification - RT Reflections Vegetation Translucency
        // End of Code Modification - RT Reflections Blend Layer
        return false;

    D3D11_BUFFER_DESC cb = {};
    cb.ByteWidth = UINT((sizeof(Constants) + 255) & ~size_t(255));
    cb.Usage = D3D11_USAGE_DEFAULT;
    cb.BindFlags = D3D11_BIND_CONSTANT_BUFFER;
    if (!Check(device->CreateBuffer(&cb, nullptr, m->constants.GetAddressOf()), "Create surfel constants", error))
        return false;
    for (auto& filterConstants : m->filterConstants)
        if (!Check(device->CreateBuffer(&cb, nullptr, filterConstants.GetAddressOf()), "Create surfel filter constants", error))
            return false;
    D3D11_SAMPLER_DESC sampler = {};
    sampler.Filter = D3D11_FILTER_MIN_MAG_MIP_LINEAR;
    sampler.AddressU = sampler.AddressV = sampler.AddressW = D3D11_TEXTURE_ADDRESS_WRAP;
    sampler.MaxLOD = std::numeric_limits<float>::max();
    sampler.ComparisonFunc = D3D11_COMPARISON_NEVER;
    if (!Check(device->CreateSamplerState(&sampler, m->sampler.GetAddressOf()), "Create surfel sampler", error))
        return false;

    // A one-texel white array stands in for the material atlas until the scene publishes one.
    D3D11_TEXTURE2D_DESC white = {};
    white.Width = white.Height = white.MipLevels = white.ArraySize = 1;
    white.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
    white.SampleDesc.Count = 1;
    white.Usage = D3D11_USAGE_DEFAULT; // The DX12 texture layer rejects immutable textures.
    white.BindFlags = D3D11_BIND_SHADER_RESOURCE;
    const UINT whitePixel = 0xffffffffu;
    D3D11_SUBRESOURCE_DATA initial = {};
    initial.pSysMem = &whitePixel;
    initial.SysMemPitch = initial.SysMemSlicePitch = sizeof(whitePixel);
    if (!Check(device->CreateTexture2D(&white, &initial, m->whiteTexture.GetAddressOf()), "Create surfel material fallback", error))
        return false;
    D3D11_SHADER_RESOURCE_VIEW_DESC whiteView = {};
    whiteView.Format = white.Format;
    whiteView.ViewDimension = D3D11_SRV_DIMENSION_TEXTURE2DARRAY;
    whiteView.Texture2DArray.MipLevels = whiteView.Texture2DArray.ArraySize = 1;
    if (!Check(device->CreateShaderResourceView(m->whiteTexture.Get(), &whiteView, m->whiteSRV.GetAddressOf()), "Create surfel material fallback SRV", error))
        return false;

    for (Impl::Readback& readback : m->readbacks)
    {
        D3D11_BUFFER_DESC stage = {};
        stage.ByteWidth = UINT(CounterCount * sizeof(uint32_t));
        stage.Usage = D3D11_USAGE_STAGING;
        stage.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
        D3D11_QUERY_DESC query = {};
        query.Query = D3D11_QUERY_EVENT;
        if (!Check(device->CreateBuffer(&stage, nullptr, readback.staging.GetAddressOf()), "Create surfel readback", error) ||
            !Check(device->CreateQuery(&query, readback.ready.GetAddressOf()), "Create surfel readback query", error))
            return false;
    }
    m->initialized = true;
    return true;
}

bool Renderer::Render(const ProbeGI::DX11::SceneBindings& scene, const ProbeGI::DX11::Lighting& lighting,
                      const ViewInputs& view, const Settings& settings, std::string& error)
{
    using namespace Detail;
    error.clear();
    if (!m->initialized)
    {
        error = "Surfel GI is not initialized";
        return false;
    }
    if (!view.worldPosition || !view.worldNormalAO || !view.width || !view.height || view.width > 16384 || view.height > 16384 ||
        !ProbeGI::IsFinite(view.cameraPosition) || !(view.pixelAngle > 0.0f) || lighting.lightCount > ProbeGI::DX11::MaxProbeLights ||
        (lighting.lightCount && !lighting.lights))
    {
        error = "Invalid Surfel GI view or light inputs";
        return false;
    }
    if (scene.instanceCount && (!scene.tlas || !scene.instances || !scene.blas || !scene.triangles || !scene.attributes || !scene.materials))
    {
        error = "The scene snapshot is missing required geometry views";
        return false;
    }
    if (!m->ResizeOutput(view.width, view.height, error))
        return false;
    m->ReadStatistics();

    const Layout& layout = m->layout;
    // Code Modification - Surfel GI Performance Level 4: The surfel frame counter only advances on maintenance frames, so the
    // per-frame staggering of the lifetime and scheduling rules (slot + frame) still covers every slot.
    const uint32_t maintenanceInterval = std::max(settings.maintenanceInterval, 1u);
    const bool maintain = m->needsReset || maintenanceInterval <= 1 || (m->renderCount % maintenanceInterval) == 0;
    ++m->renderCount;
    if (maintain)
        ++m->frame;
    // End of Code Modification - Surfel GI Performance Level 4
    Constants cb = {};
    cb.capacity = layout.capacity;
    cb.frame = m->frame;
    cb.width = view.width;
    cb.height = view.height;
    CopyVector(cb.camera, view.cameraPosition);
    cb.cellSize0 = layout.cellSize;
    cb.cascadeCount = layout.cascadeCount;
    cb.refCapacity = m->refCapacity;
    cb.updateCapacity = layout.updateCapacity;
    cb.raysPerSurfel = std::min(std::max(settings.raysPerSurfel, 1u), 64u);
    cb.lightCount = lighting.lightCount;
    // Tracing needs a coherent scene; without it the cache keeps its lighting and only the gather runs.
    const bool canTrace = scene.allowTraceUpdates && scene.instanceCount != 0;
    cb.flags = (settings.emissionMaps && scene.hitMaterialMaps ? 1u : 0u) | (settings.multiBounce ? 2u : 0u)
        | (settings.pathGuiding ? 8u : 0u) | (settings.sharedAverageEstimator ? 16u : 0u)
        | (settings.exactHitLookup ? 32u : 0u);
    cb.debug = settings.debug;
    cb.historyFrames = std::min(std::max(settings.historyFrames, 2u), 1024u);
    cb.traceDistance = std::max(settings.traceDistance, 0.1f);
    cb.rayBias = std::max(settings.rayBias, 1.0e-5f);
    cb.emissionScale = std::max(settings.emissionScale, 0.0f);
    cb.radianceClamp = std::max(settings.radianceClamp, 0.01f);
    CopyVector(cb.skyUpper, lighting.skyUpper);
    CopyVector(cb.skyLower, lighting.skyLower);
    cb.skyMissAllowed = scene.skyMissAllowed ? 1u : 0u;
    cb.liveSkyScale = scene.skyEnvironment ? std::max(scene.skyEnvironmentScale, 0.0f) : 0.0f;
    CopyVector(cb.coverageCenter, scene.coverageCenter);
    cb.coverageRadius = std::max(scene.coverageRadius, 0.0f);
    cb.tlasCount = scene.tlasCount;
    cb.instanceCount = scene.instanceCount;
    cb.coverageComplete = scene.coverageComplete ? 1u : 0u;
    cb.materialTextureSize = scene.materialAtlas ? scene.materialTextureSize : 0u;
    cb.coverageTarget = std::max(settings.coverageTarget, 0.05f);
    cb.maxCoverage = std::max(settings.maxCoverage, cb.coverageTarget * 2.0f);
    cb.pixelAngle = view.pixelAngle;
    cb.pixelRadius = std::max(settings.pixelRadius, 1.0f);
    cb.maxLife = std::max(settings.maxLife, 2u);
    cb.unseenFrames = std::max(settings.unseenFrames, 2u);
    cb.feedbackGain = std::min(std::max(settings.feedbackGain, 0.0f), 0.98f);
    cb.preExposure = view.preExposure;
    cb.minRadius = std::max(settings.minRadius, 0.005f);
    cb.recycleOccupancy = std::min(std::max(settings.recycleOccupancy, 0.0f), 1.0f);
    // Ray spawn needs the multi-bounce lookup, which is what finds the unsupported hits.
    cb.inViewInterval = std::min(std::max(settings.inViewInterval, 1u), 16u);
    cb.raySpawnRate = settings.multiBounce ? std::min(std::max(settings.raySpawnRate, 0.0f), 1.0f) : 0.0f;
    std::copy(view.worldToClip, view.worldToClip + 16, cb.worldToClip);
    // Debug views show raw per-surfel values; filtering them would hide what they are meant to show.
    cb.filterStrength = settings.debug ? 0.0f : std::min(std::max(settings.filterStrength, 0.0f), 4.0f);
    cb.visibilityBias = std::max(settings.visibilityBias, 0.0f);
    cb.adaptiveRays = settings.adaptiveRays ? 1u : 0u;
    // Each cascade is anchored to its own cell lattice, so the cells (and their lists) only shift by whole
    // cells as the camera moves and a surfel always maps to the same cell world position.
    for (uint32_t cascade = 0; cascade < MaxCascades; ++cascade)
    {
        const float size = layout.cellSize * float(1u << cascade);
        const float coordinates[3] = { view.cameraPosition.x, view.cameraPosition.y, view.cameraPosition.z };
        for (int axis = 0; axis < 3; ++axis)
            cb.cascadeOrigin[cascade][axis] = int32_t(std::floor(coordinates[axis] / size)) - int32_t(GridResolution / 2);
        cb.cascadeOrigin[cascade][3] = 0;
    }
    // Code Modification - Surfel GI Performance Level 4: A reconstruct-only frame reads the cell lists of the last maintenance
    // frame with their placement, and does not spawn: without a rebuilt grid it would not see what it spawned and spawn again.
    if (maintain)
        std::memcpy(m->maintenanceOrigin, cb.cascadeOrigin, sizeof(m->maintenanceOrigin));
    else
    {
        std::memcpy(cb.cascadeOrigin, m->maintenanceOrigin, sizeof(m->maintenanceOrigin));
        cb.coverageTarget = 0.0f;
    }
    // End of Code Modification - Surfel GI Performance Level 4

    ScopedComputeState saved(m->context.Get());
    ID3D11DeviceContext* context = m->context.Get();
    std::array<uint8_t, (sizeof(Constants) + 255) & ~size_t(255)> padded = {};
    std::memcpy(padded.data(), &cb, sizeof(cb));
    context->UpdateSubresource(m->constants.Get(), 0, nullptr, padded.data(), UINT(padded.size()), UINT(padded.size()));
    // The a-trous passes read the same constants with their own step; separate buffers keep every buffer written
    // once per frame.
    static const uint32_t s_filterSteps[3] = { 1, 2, 4 };
    for (int pass = 0; pass < 3; ++pass)
    {
        Constants filterCb = cb;
        filterCb.filterStep = s_filterSteps[pass];
        std::memcpy(padded.data(), &filterCb, sizeof(filterCb));
        context->UpdateSubresource(m->filterConstants[pass].Get(), 0, nullptr, padded.data(), UINT(padded.size()), UINT(padded.size()));
    }
    if (lighting.lightCount)
    {
        D3D11_BOX box = {};
        box.right = UINT(lighting.lightCount * sizeof(ProbeGI::DX11::Light));
        box.bottom = box.back = 1;
        context->UpdateSubresource(m->sceneLights.resource.Get(), 0, &box, lighting.lights, 0, 0);
    }
    ID3D11Buffer* constantBuffer = m->constants.Get();
    ID3D11SamplerState* samplerState = m->sampler.Get();
    const auto bindCommon = [&]()
    {
        context->CSSetConstantBuffers(0, 1, &constantBuffer);
        context->CSSetSamplers(0, 1, &samplerState);
    };
    const UINT zero[4] = {};
    const UINT surfelGroups = Groups(layout.capacity, 64);
    // Code Modification - Surfel GI Performance Level 4: Timestamp marks between groups of passes, only when the host asks (-gipasslog).
    const auto mark = [&settings](const char* name) { if (settings.passMarker) settings.passMarker(name); };
    // End of Code Modification - Surfel GI Performance Level 4
    const UINT cells = layout.cascadeCount * CellsPerCascade;

    if (m->needsReset)
    {
        bindCommon();
        m->BindUAV(0, m->surfels.uav.Get());
        m->BindUAV(1, m->freeList.uav.Get());
        m->BindUAV(2, m->counters.uav.Get());
        m->BindUAV(4, m->lastSeen.uav.Get());
        m->BindUAV(5, m->lights.uav.Get());
        m->BindUAV(6, m->moments.uav.Get());
        m->Dispatch(Shader_Initialize, surfelGroups);
        context->ClearUnorderedAccessViewUint(m->cellCount.clearUAV.Get(), zero);
        context->ClearUnorderedAccessViewUint(m->cellFill.clearUAV.Get(), zero);
        context->ClearUnorderedAccessViewUint(m->guide.clearUAV.Get(), zero);
        m->needsReset = false;
    }

    // Code Modification - Surfel GI Performance Level 4: Lifetime, cell lists, tracing and integration only on maintenance frames.
    if (maintain)
    {
        // Lifetime: recycle, resize and schedule updates against last frame's cell lists.
        bindCommon();
        m->BindUAV(2, m->counters.uav.Get());
        m->Dispatch(Shader_BeginFrame, 1);
        mark("SURFEL_SETUP"); // Code Modification - Surfel GI Performance Level 4
        bindCommon();
        m->BindSRV(2, m->cellCount.srv.Get());
        m->BindSRV(3, m->cellOffset.srv.Get());
        m->BindSRV(4, m->cellRefs.srv.Get());
        m->BindSRV(6, view.worldPosition);
        m->BindSRV(8, m->moments.srv.Get());
        m->BindUAV(0, m->surfels.uav.Get());
        m->BindUAV(1, m->freeList.uav.Get());
        m->BindUAV(2, m->counters.uav.Get());
        m->BindUAV(3, m->updateList.uav.Get());
        m->BindUAV(4, m->lastSeen.uav.Get());
        m->BindUAV(5, m->lights.uav.Get());
        m->Dispatch(Shader_Update, surfelGroups);
        mark("SURFEL_UPDATE"); // Code Modification - Surfel GI Performance Level 4

        // Cell lists for this frame.
        context->ClearUnorderedAccessViewUint(m->cellCount.clearUAV.Get(), zero);
        context->ClearUnorderedAccessViewUint(m->cellFill.clearUAV.Get(), zero);
        bindCommon();
        m->BindSRV(0, m->surfels.srv.Get());
        m->BindUAV(0, m->cellCount.uav.Get());
        m->Dispatch(Shader_Count, surfelGroups);
        bindCommon();
        m->BindSRV(2, m->cellCount.srv.Get());
        m->BindUAV(1, m->cellOffset.uav.Get());
        m->BindUAV(2, m->blockSums.uav.Get());
        m->Dispatch(Shader_ScanBlocks, Groups(cells, ScanGroup));
        bindCommon();
        m->BindUAV(2, m->blockSums.uav.Get());
        m->Dispatch(Shader_ScanBlockSums, 1);
        bindCommon();
        m->BindSRV(5, m->blockSums.srv.Get());
        m->BindUAV(1, m->cellOffset.uav.Get());
        m->Dispatch(Shader_AddBlockOffsets, Groups(cells, 64));
        bindCommon();
        m->BindSRV(0, m->surfels.srv.Get());
        m->BindSRV(3, m->cellOffset.srv.Get());
        m->BindUAV(3, m->cellFill.uav.Get());
        m->BindUAV(4, m->cellRefs.uav.Get());
        m->BindUAV(5, m->counters.uav.Get());
        m->Dispatch(Shader_Fill, surfelGroups);
        mark("SURFEL_GRID"); // Code Modification - Surfel GI Performance Level 4

        // Code Modification - Surfel GI Cell Irradiance: per-cell summary of last frame's surfel lighting for the ray
        // hits; only needed by the multi-bounce lookup when the exact per-surfel scan is not selected.
        if (canTrace && settings.multiBounce && !settings.exactHitLookup)
        {
            bindCommon();
            m->BindSRV(0, m->surfels.srv.Get());
            m->BindSRV(1, m->lights.srv.Get());
            m->BindSRV(2, m->cellCount.srv.Get());
            m->BindSRV(3, m->cellOffset.srv.Get());
            m->BindSRV(4, m->cellRefs.srv.Get());
            m->BindUAV(0, m->cellLight.uav.Get());
            m->Dispatch(Shader_CellLight, Groups(cells, 64));
            // Code Modification - Surfel Reflection Field: the summary now matches this frame's cascade placement.
            m->gridCamera[0] = view.cameraPosition.x;
            m->gridCamera[1] = view.cameraPosition.y;
            m->gridCamera[2] = view.cameraPosition.z;
            m->cellLightBuilt = true;
            // End of Code Modification - Surfel Reflection Field
            mark("SURFEL_CELL_LIGHT"); // Code Modification - Surfel GI Performance Level 4
        }
        // End of Code Modification - Surfel GI Cell Irradiance

        if (canTrace)
        {
            bindCommon();
            ID3D11ShaderResourceView* inputs[] = {
                m->surfels.srv.Get(), m->lights.srv.Get(), m->cellCount.srv.Get(), m->cellOffset.srv.Get(),
                m->cellRefs.srv.Get(), m->sceneLights.srv.Get() };
            context->CSSetShaderResources(0, UINT(CRY_ARRAY_COUNT(inputs)), inputs);
            m->BindSRV(8, m->moments.srv.Get());
            m->BindSRV(9, m->updateList.srv.Get());
            m->BindSRV(11, m->counters.srv.Get());
            m->BindSRV(13, scene.skyEnvironment);
            m->BindSRV(14, m->guide.srv.Get());
            m->BindSRV(15, m->cellLight.srv.Get());
            ID3D11ShaderResourceView* geometry[8] = { scene.tlas, scene.instances, scene.blas, scene.triangles,
                scene.attributes, scene.materials, scene.materialAtlas ? scene.materialAtlas : m->whiteSRV.Get(),
                scene.hitMaterialMaps ? scene.hitMaterialMaps : m->emptyHitMaterialMaps.srv.Get() };
            context->CSSetShaderResources(50, 8, geometry);
            m->BindUAV(0, m->rayResults.uav.Get());
            m->BindUAV(1, m->rayHits.uav.Get());
            // Code Modification - Surfel GI Ray Parallel Trace: ray-major thread order, one thread per ray.
            m->Dispatch(Shader_Trace, Groups(layout.updateCapacity * MaxRaysPerSurfel, 64));
            // End of Code Modification - Surfel GI Ray Parallel Trace
            mark("SURFEL_TRACE"); // Code Modification - Surfel GI Performance Level 4

            bindCommon();
            m->BindSRV(9, m->updateList.srv.Get());
            m->BindSRV(10, m->rayResults.srv.Get());
            m->BindSRV(11, m->counters.srv.Get());
            m->BindSRV(12, m->rayHits.srv.Get());
            m->BindUAV(1, m->lights.uav.Get());
            m->BindUAV(2, m->surfels.uav.Get());
            m->BindUAV(3, m->moments.uav.Get());
            m->BindUAV(4, m->guide.uav.Get());
            m->BindUAV(5, m->spawnCandidates.uav.Get()); // Ray spawn candidates, one per update.
            m->Dispatch(Shader_Integrate, Groups(layout.updateCapacity, 64));

            // Code Modification - Surfel GI Ray Spawn: surfels at unsupported ray hits; skipped entirely when disabled.
            if (settings.raySpawnRate > 0.0f && settings.multiBounce)
            {
                bindCommon();
                m->BindSRV(2, m->cellCount.srv.Get());
                m->BindSRV(3, m->cellOffset.srv.Get());
                m->BindSRV(4, m->cellRefs.srv.Get());
                m->BindSRV(8, m->spawnCandidates.srv.Get());
                m->BindUAV(0, m->surfels.uav.Get());
                m->BindUAV(1, m->lights.uav.Get());
                m->BindUAV(3, m->freeList.uav.Get());
                m->BindUAV(4, m->counters.uav.Get());
                m->BindUAV(5, m->lastSeen.uav.Get());
                m->BindUAV(6, m->moments.uav.Get());
                m->Dispatch(Shader_RaySpawn, Groups(layout.updateCapacity, 64));
            }
            // End of Code Modification - Surfel GI Ray Spawn
        }
        mark("SURFEL_INTEGRATE");
    }
    else if (settings.passMarker)
    {
        // Same marks with no work between them, so the per-pass averages of the timer stay aligned by name.
        for (const char* name : { "SURFEL_SETUP", "SURFEL_UPDATE", "SURFEL_GRID" })
            mark(name);
        if (canTrace && settings.multiBounce && !settings.exactHitLookup)
            mark("SURFEL_CELL_LIGHT");
        if (canTrace)
            mark("SURFEL_TRACE");
        mark("SURFEL_INTEGRATE");
    }
    // End of Code Modification - Surfel GI Performance Level 4
    // Reconstruction, visibility marks and spawning.
    bindCommon();
    m->BindSRV(2, m->cellCount.srv.Get());
    m->BindSRV(3, m->cellOffset.srv.Get());
    m->BindSRV(4, m->cellRefs.srv.Get());
    m->BindSRV(6, view.worldPosition);
    m->BindSRV(7, view.worldNormalAO);
    m->BindUAV(0, m->surfels.uav.Get());
    m->BindUAV(1, m->lights.uav.Get());
    m->BindUAV(2, m->gatherUAV.Get());
    m->BindUAV(3, m->freeList.uav.Get());
    m->BindUAV(4, m->counters.uav.Get());
    m->BindUAV(5, m->lastSeen.uav.Get());
    m->BindUAV(6, m->moments.uav.Get());
    m->Dispatch(Shader_Apply, Groups(view.width, 16), Groups(view.height, 16));
    mark("SURFEL_APPLY"); // Code Modification - Surfel GI Performance Level 4

    // Edge-aware a-trous cleanup, steps 1, 2 and 4: gather -> output -> gather -> output (published).
    // Code Modification - Surfel GI Performance Level 4: Two passes keep the widest reach (steps 1 and 4) and publish the gather.
    const int filterPasses = int(std::min(std::max(settings.filterPasses, 1u), 3u));
    static const int s_twoPassSteps[2] = { 0, 2 };
    for (int pass = 0; pass < filterPasses; ++pass)
    {
        const bool fromGather = (pass & 1) == 0;
        ID3D11Buffer* passConstants = m->filterConstants[filterPasses == 2 ? s_twoPassSteps[pass] : pass].Get();
    // End of Code Modification - Surfel GI Performance Level 4
        context->CSSetConstantBuffers(0, 1, &passConstants);
        context->CSSetSamplers(0, 1, &samplerState);
        m->BindSRV(6, view.worldPosition);
        m->BindSRV(7, view.worldNormalAO);
        m->BindSRV(9, fromGather ? m->gatherSRV.Get() : m->outputSRV.Get());
        m->BindUAV(0, fromGather ? m->outputUAV.Get() : m->gatherUAV.Get());
        m->Dispatch(Shader_Filter, Groups(view.width, 8), Groups(view.height, 8));
    }
    // Code Modification - Surfel GI Performance Level 4
    m->publishGather = (filterPasses & 1) == 0;
    mark("SURFEL_FILTER");
    // End of Code Modification - Surfel GI Performance Level 4

    // Code Modification - Surfel GI Performance Level 4: The counters only change on maintenance frames.
    for (Impl::Readback& readback : m->readbacks)
    {
        if (readback.pending || !maintain)
            continue;
        // End of Code Modification - Surfel GI Performance Level 4
        context->CopyResource(readback.staging.Get(), m->counters.resource.Get());
        context->End(readback.ready.Get());
        readback.frame = m->frame;
        readback.pending = true;
        break;
    }
    return true;
}

}}
// End of Code Modification - Surfel GI
