// Copyright 2026 Mazabodo. Custom addition to CRYENGINE 5.7.1, shared with the CRYENGINE community.
// Anyone interested is welcome to use and improve it.

#ifndef NOMINMAX
#define NOMINMAX
#endif
#include "ProbeGIDX11.h"
#include "../../GIPassTimer.h" // Code Modification - Probe GI Pass Timing
#include <chrono> // Code Modification - GI Shader Compile Log
#include <d3dcompiler.h>
#include <wrl/client.h>
#include <algorithm>
#include <array>
#include <cstdio>
#include <cstring>
#include <cwchar> // Code Modification - Probe GI Wide BVH: wcscmp
#include <limits>
#include <map>
#include <sstream>
#include <utility>

#pragma comment(lib, "d3d11.lib")
#pragma comment(lib, "d3dcompiler.lib")

namespace ProbeGI { namespace DX11 {
using Microsoft::WRL::ComPtr;
namespace {

constexpr UINT ReadbackCount = 3;
struct alignas(16) Constants
{
    uint32_t capacity, clipmaps, updates, frame;
    uint32_t rays, irradianceResolution, occlusionResolution, lights;
    float traceDistance, rayBias, history, feedback;
    float normalBias, viewBias, visibilityFloor, minVariance;
    float radianceClamp, occlusionExponent, backfaceThreshold, minFrontDistance;
    float camera[3]; uint32_t skyMissAllowed;
    float skyUpper[3]; uint32_t width;
    float skyLower[3]; uint32_t height;
    float coverageCenter[3]; float coverageRadius;
    uint32_t tlasCount, instanceCount, coverageComplete, materialTextureSize;
    float preExposure; uint32_t applyAlbedo; float filterStrength, emissionScale;
    float worldToClip[16];
    // Code Modification - Probe GI Live Sky: Keep the constant buffer layout stable.
    uint32_t surfacePlacement;
    float liveSkyScale;
    uint32_t localEpochs[2]; // Code Modification - Probe Local Lighting Groups: Reuse the spare constant buffer word.
    // End of Code Modification - Probe GI Live Sky
    float clipmapBlendCells; // Code Modification - Probe Cascade Transition
    uint32_t distanceBlend; // Code Modification - Probe Distance Transition
    uint32_t filterMatchedVisibility; // Code Modification - Probe Angular Visibility
    float farViewBias; // Code Modification - Probe Distant Sampling
    uint32_t publicationFadeFrames;
    float recurrentSaturation; // Code Modification - Probe Bounce Chroma
    float surfaceGather; // Code Modification - Probe Surface Gather
    uint32_t surfaceFlags; // Code Modification - Screen Probe Gather: Share the existing slot between anchor debug and screen probe layout.
    // Code Modification - Probe GI Surface Stability: Zero values select the original anchors, accumulation and feedback.
    uint32_t surfaceAnchorMode;
    float surfaceAnchorSpacing;
    uint32_t surfaceHistoryFrames;
    float surfaceFireflyRatio;
    uint32_t feedbackCoverage;
    // End of Code Modification - Probe GI Surface Stability
    // Code Modification - Screen Probe Filtering: Probe-stage filtering for Screen Probe Gather and the camera used by its history.
    uint32_t screenProbeFiltering;
    float screenProbeTemporalFrames;
    uint32_t screenProbeHistoryValid;
    float previousWorldToClip[16];
    // End of Code Modification - Screen Probe Filtering
    // Code Modification - Surface Ray Guiding: Zero keeps cosine sampling and unfiltered anchor estimates.
    float surfaceRayGuiding;
    float surfaceSpatialFilter;
    float guidingPadding[2];
    // End of Code Modification - Surface Ray Guiding
};
static_assert(sizeof(Constants) == 400, "Constant buffer ABI changed"); // Code Modification - Surface Ray Guiding
struct UInt4 { uint32_t x, y, z, w; };
struct Buffer
{
    ComPtr<ID3D11Buffer> resource;
    ComPtr<ID3D11ShaderResourceView> srv;
    ComPtr<ID3D11UnorderedAccessView> uav;
    // Code Modification - Probe GI Buffer Clear: Keep the descriptor used to clear logically structured storage.
    ComPtr<ID3D11UnorderedAccessView> clearUAV;
    // End of Code Modification - Probe GI Buffer Clear
};
struct Cache { Buffer irradiance, moments, metadata; };

bool Check(HRESULT result, const char* action, std::string& error)
{
    if (SUCCEEDED(result)) return true;
    std::ostringstream s;
    s << action << " failed (HRESULT 0x" << std::hex << static_cast<uint32_t>(result) << ")";
    error = s.str();
    return false;
}

bool MakeBuffer(ID3D11Device* device, UINT count, UINT stride, bool writable,
                Buffer& out, std::string& error, FieldBufferAllocator allocate = nullptr,
                void* allocatorContext = nullptr)
{
    if (!count || !stride || uint64_t(count) * stride > std::numeric_limits<UINT>::max())
    { error = "Invalid structured buffer size"; return false; }
    D3D11_BUFFER_DESC desc = {};
    desc.ByteWidth = count * stride;
    desc.Usage = D3D11_USAGE_DEFAULT;
    desc.BindFlags = D3D11_BIND_SHADER_RESOURCE | (writable ? D3D11_BIND_UNORDERED_ACCESS : 0);
    desc.MiscFlags = D3D11_RESOURCE_MISC_BUFFER_STRUCTURED;
    desc.StructureByteStride = stride;
    std::vector<unsigned char> zero(desc.ByteWidth, 0);
    D3D11_SUBRESOURCE_DATA initial = {}; initial.pSysMem = zero.data();
    if (allocate)
    {
        out.resource = allocate(allocatorContext, count, stride, writable, zero.data());
        if (!out.resource) { error = "Could not allocate a shared field buffer"; return false; }
    }
    else if (!Check(device->CreateBuffer(&desc, &initial, out.resource.GetAddressOf()), "CreateBuffer", error)) return false;
    D3D11_SHADER_RESOURCE_VIEW_DESC srv = {};
    srv.ViewDimension = D3D11_SRV_DIMENSION_BUFFER; srv.Buffer.NumElements = count;
    if (!Check(device->CreateShaderResourceView(out.resource.Get(), &srv, out.srv.GetAddressOf()), "CreateBufferSRV", error)) return false;
    if (writable)
    {
        D3D11_UNORDERED_ACCESS_VIEW_DESC uav = {};
        uav.ViewDimension = D3D11_UAV_DIMENSION_BUFFER; uav.Buffer.NumElements = count;
        if (!Check(device->CreateUnorderedAccessView(out.resource.Get(), &uav, out.uav.GetAddressOf()), "CreateBufferUAV", error)) return false;
    }
    return true;
}

// Code Modification - Probe GI Buffer Clear: DX12 requires a typed view for ClearUnorderedAccessViewUint.
bool MakeClearableBuffer(ID3D11Device* device, UINT count, UINT stride, Buffer& out, std::string& error)
{
    if (!MakeBuffer(device, count, stride, true, out, error))
        return false;
#if defined(CRY_RENDERER_DIRECT3D) && CRY_RENDERER_DIRECT3D == 120
    D3D11_UNORDERED_ACCESS_VIEW_DESC desc = {};
    desc.Format = DXGI_FORMAT_R32_UINT;
    desc.ViewDimension = D3D11_UAV_DIMENSION_BUFFER;
    desc.Buffer.NumElements = count * stride / sizeof(uint32_t);
    return Check(device->CreateUnorderedAccessView(out.resource.Get(), &desc, out.clearUAV.GetAddressOf()), "Create buffer clear view", error);
#else
    out.clearUAV = out.uav;
    return true;
#endif
}
// End of Code Modification - Probe GI Buffer Clear

void Upload(ID3D11DeviceContext* context, ID3D11Buffer* buffer, const void* data, size_t bytes)
{
    if (!bytes) return;
    D3D11_BOX box = {}; box.right = static_cast<UINT>(bytes); box.bottom = box.back = 1;
    context->UpdateSubresource(buffer, 0, &box, data, 0, 0);
}

std::wstring Wide(const char* name)
{
    const int n = MultiByteToWideChar(CP_UTF8, 0, name, -1, nullptr, 0);
    if (n <= 0) return std::wstring();
    std::wstring result(static_cast<size_t>(n), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, name, -1, &result[0], n);
    result.pop_back();
    return result;
}

class Includes : public ID3DInclude
{
public:
    Includes(const std::wstring& own, const std::wstring& shared, ShaderSourceReader reader)
        : m_own(own), m_shared(shared), m_reader(reader) {} // Code Modification - Probe GI Packaged Shaders
    HRESULT __stdcall Open(D3D_INCLUDE_TYPE, LPCSTR fileName, LPCVOID, LPCVOID* data, UINT* bytes) override
    {
        if (!fileName || !data || !bytes) return E_INVALIDARG;
        const std::wstring name = Wide(fileName);
        for (const std::wstring& root : {m_own, m_shared})
        {
            // Code Modification - Probe GI Packaged Shaders: Use the same source provider for entry points and includes.
            if (m_reader)
            {
                std::vector<char> source;
                if (!m_reader(root + L"/" + name, source)) continue;
                std::unique_ptr<char[]> memory(new char[source.size()]);
                std::memcpy(memory.get(), source.data(), source.size());
                ClearEffectRuntimeFlags(memory.get(), source.size()); // Code Modification - Raw HLSL Effect Flags
                const void* pointer = memory.get();
                *data = pointer;
                *bytes = static_cast<UINT>(source.size());
                m_open.emplace(pointer, std::move(memory));
                return S_OK;
            }
            // End of Code Modification - Probe GI Packaged Shaders
            FILE* file = nullptr;
            if (_wfopen_s(&file, (root + L"/" + name).c_str(), L"rb") || !file) continue;
            if (fseek(file, 0, SEEK_END)) { fclose(file); return E_FAIL; }
            const long size = ftell(file);
            if (size < 0 || size > 16 * 1024 * 1024) { fclose(file); return E_FAIL; }
            rewind(file);
            std::unique_ptr<char[]> memory(new char[static_cast<size_t>(size) + 1]);
            const size_t read = fread(memory.get(), 1, static_cast<size_t>(size), file);
            fclose(file);
            if (read != static_cast<size_t>(size)) return E_FAIL;
            memory[size] = 0;
            ClearEffectRuntimeFlags(memory.get(), static_cast<size_t>(size)); // Code Modification - Raw HLSL Effect Flags
            // Function arguments are not sequenced in C++14. Capture the key
            // before transferring ownership so it cannot become a null key.
            const void* pointer = memory.get();
            *data = pointer; *bytes = static_cast<UINT>(size);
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
    ShaderSourceReader m_reader; // Code Modification - Probe GI Packaged Shaders
    std::map<const void*, std::unique_ptr<char[]>> m_open;
};

// Code Modification - Probe Shader Cache: Rebuilding the probe field does not change the shader permutation.
bool Compile(ID3D11Device* device, const std::wstring& directory, const std::wstring& shared,
             const wchar_t* file, const char* entry, ComPtr<ID3D11ComputeShader>& shader, std::string& error,
             bool secondaryLocalHistory, ShaderSourceReader reader, // Code Modification - Probe GI Packaged Shaders
             bool wideBvh = false) // Code Modification - Probe GI Wide BVH: SVO_BVH_WIDE_NODES selects the four-wide walk.
{
    const std::wstring path = directory + L"/" + file;
    const auto compileStart = std::chrono::steady_clock::now(); // Code Modification - GI Shader Compile Log: includes reading and preprocessing.
    ComPtr<ID3DBlob> source;
    // Code Modification - Probe GI Packaged Shaders: Keep standalone file loading for the native test harness.
    std::vector<char> packagedSource;
    if (reader)
    {
        if (!reader(path, packagedSource))
        {
            error = std::string("Cannot read packaged source for ") + entry;
            return false;
        }
    }
    else if (!Check(D3DReadFileToBlob(path.c_str(), source.GetAddressOf()), entry, error))
        return false;

    const void* sourceData = reader ? packagedSource.data() : source->GetBufferPointer();
    const size_t sourceSize = reader ? packagedSource.size() : source->GetBufferSize();
    Includes includes(directory, shared, reader);
    // End of Code Modification - Probe GI Packaged Shaders
    // Code Modification - Probe Local Lighting Groups: Omit secondary storage and operations from the original shader path.
    // Code Modification - Probe GI Wide BVH: The wide walk is selected by #ifdef, so the binary variant must not define the macro.
    const D3D_SHADER_MACRO macros[] = {
        {"PROBE_GI_USE_MATERIAL_ATLAS", "1"},
        {"PROBE_GI_SECONDARY_LOCAL_HISTORY", secondaryLocalHistory ? "1" : "0"},
        {wideBvh ? "SVO_BVH_WIDE_NODES" : nullptr, wideBvh ? "1" : nullptr},
        {nullptr, nullptr}
    };
    // Both variants of an entry point stay cached side by side.
    const std::string variantKey = std::string(entry) + (secondaryLocalHistory ? ":two-local-groups" : "") + (wideBvh ? ":wide-bvh" : "");
    // End of Code Modification - Probe GI Wide BVH
    // End of Code Modification - Probe Local Lighting Groups
    ComPtr<ID3DBlob> preprocessed, messages;
    const auto checkCompilerResult = [&](HRESULT result)
    {
        if (Check(result, entry, error))
            return true;
        if (messages)
            error.append("\n").append(static_cast<const char*>(messages->GetBufferPointer()), messages->GetBufferSize());
        return false;
    };

    // Check the expanded source so live edits to the entry point or any included file invalidate the bytecode.
    const HRESULT preprocessResult = D3DPreprocess(sourceData, sourceSize,
        entry, macros, &includes, preprocessed.GetAddressOf(), messages.GetAddressOf());
    if (!checkCompilerResult(preprocessResult))
        return false;

    struct CachedShader
    {
        ComPtr<ID3DBlob> source;
        ComPtr<ID3DBlob> bytecode;
    };
    // Keep only the latest successful compilation for each fixed entry point on the render thread.
    // Device-independent bytecode survives field shutdown without retaining any D3D11 resources.
    static thread_local std::map<std::string, CachedShader> shaderCache;
    const char* compileSource = "thread cache"; // Code Modification - GI Shader Compile Log
    CachedShader& cached = shaderCache[variantKey]; // Code Modification - Probe Local Lighting Groups, Probe GI Wide BVH
    if (!cached.source || cached.source->GetBufferSize() != preprocessed->GetBufferSize() ||
        std::memcmp(cached.source->GetBufferPointer(), preprocessed->GetBufferPointer(), preprocessed->GetBufferSize()) != 0)
    {
        ComPtr<ID3DBlob> bytecode;
        // Code Modification - GI Shader Disk Cache: Use bytecode another thread or a previous session compiled from the same expanded source.
        const bool bytecodeCache = ProbeGI::DX11::ShaderBytecodeCacheActive();
        const uint64_t bytecodeKey = bytecodeCache ? ProbeGI::DX11::ShaderBytecodeKey(preprocessed->GetBufferPointer(),
            preprocessed->GetBufferSize(), variantKey, "cs_5_0 strict O3") : 0; // Code Modification - Probe GI Wide BVH: variantKey
        std::vector<char> stored;
        if (bytecodeCache && ProbeGI::DX11::FindCachedShaderBytecode(bytecodeKey, stored) && SUCCEEDED(D3DCreateBlob(stored.size(), bytecode.GetAddressOf())))
        {
            std::memcpy(bytecode->GetBufferPointer(), stored.data(), stored.size());
            compileSource = "shared cache"; // Code Modification - GI Shader Compile Log
        }
        else
        {
            bytecode.Reset();
        // End of Code Modification - GI Shader Disk Cache
        const HRESULT compileResult = D3DCompile(preprocessed->GetBufferPointer(), preprocessed->GetBufferSize(),
            entry, nullptr, nullptr, entry, "cs_5_0", D3DCOMPILE_ENABLE_STRICTNESS | D3DCOMPILE_OPTIMIZATION_LEVEL3, 0,
            bytecode.GetAddressOf(), messages.ReleaseAndGetAddressOf());
        if (!checkCompilerResult(compileResult))
            return false;
        compileSource = "compiled"; // Code Modification - GI Shader Compile Log
        // Code Modification - GI Shader Disk Cache
            if (bytecodeCache)
                ProbeGI::DX11::StoreCachedShaderBytecode(bytecodeKey, bytecode->GetBufferPointer(), bytecode->GetBufferSize());
        }
        // End of Code Modification - GI Shader Disk Cache
        cached.source = std::move(preprocessed);
        cached.bytecode = std::move(bytecode);
    }
    // Code Modification - GI Shader Compile Log
    if (ProbeGI::DX11::ShaderCompileLog())
    {
        char line[256];
        snprintf(line, sizeof(line), "GI shader %s%s%s: %s in %.0f ms on %s thread %lu.", entry, secondaryLocalHistory ? " (two local groups)" : "",
            wideBvh ? " (wide BVH)" : "", // Code Modification - Probe GI Wide BVH
            compileSource, std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - compileStart).count(),
            device ? "the render" : "a background", GetCurrentThreadId());
        ProbeGI::DX11::ShaderCompileLog()(line);
    }
    // End of Code Modification - GI Shader Compile Log
    // Code Modification - GI Shader Prewarm: A background compile has no device; it only fills the bytecode cache.
    if (!device)
        return true;
    // End of Code Modification - GI Shader Prewarm
    return Check(device->CreateComputeShader(cached.bytecode->GetBufferPointer(), cached.bytecode->GetBufferSize(),
        nullptr, shader.GetAddressOf()), entry, error);
}
// End of Code Modification - Probe Shader Cache

// Native calls bypass the host's state tracker. Restore the actual state so its
// cached bindings remain true, including views automatically evicted by hazards.
class SavedState
{
public:
    // Code Modification - Probe GI DX12: The command list owns its bindings; legacy state queries are unavailable.
#if defined(CRY_RENDERER_DIRECT3D) && CRY_RENDERER_DIRECT3D == 120
    explicit SavedState(ID3D11DeviceContext* context) : c(context) { c->ResetCachedState(false, true); }
    ~SavedState() { ClearCompute(c); c->ResetCachedState(false, true); }
#else
    explicit SavedState(ID3D11DeviceContext* context) : c(context)
    {
        ComPtr<ID3D11Device> device;
        c->GetDevice(device.GetAddressOf());
        uavCount = device->GetFeatureLevel() >= D3D_FEATURE_LEVEL_11_1 ? 64u : 8u;
        c->CSGetShader(&shader, classes, &classCount);
        c->CSGetConstantBuffers(0, 1, &constant);
        c->CSGetSamplers(0, 1, &sampler);
        c->CSGetUnorderedAccessViews(0, uavCount, uav);
        c->CSGetShaderResources(0, 128, cs);
        c->VSGetShaderResources(0, 128, vs);
        c->PSGetShaderResources(0, 128, ps);
        c->GSGetShaderResources(0, 128, gs);
        c->HSGetShaderResources(0, 128, hs);
        c->DSGetShaderResources(0, 128, ds);
        c->OMGetRenderTargets(8, rt, &depth);
        for (UINT i = 0; i < 8; ++i) if (rt[i]) rtCount = i + 1;
        if (uavCount > rtCount)
            c->OMGetRenderTargetsAndUnorderedAccessViews(0, nullptr, nullptr, rtCount, uavCount - rtCount, omUav + rtCount);
        ID3D11ShaderResourceView* empty[128] = {};
        c->VSSetShaderResources(0, 128, empty); c->PSSetShaderResources(0, 128, empty);
        c->GSSetShaderResources(0, 128, empty); c->HSSetShaderResources(0, 128, empty);
        c->DSSetShaderResources(0, 128, empty);
        ID3D11UnorderedAccessView* nullUav[64] = {};
        c->OMSetRenderTargetsAndUnorderedAccessViews(0, nullptr, nullptr, 0, uavCount, nullUav, nullptr);
        ClearCompute(c, uavCount);
    }
    ~SavedState()
    {
        ClearCompute(c, uavCount);
        UINT keepCounts[64]; std::fill(keepCounts, keepCounts + 64, 0xffffffffu);
        if (uavCount > rtCount)
            c->OMSetRenderTargetsAndUnorderedAccessViews(rtCount, rt, depth, rtCount, uavCount - rtCount, omUav + rtCount, keepCounts + rtCount);
        else c->OMSetRenderTargets(rtCount, rt, depth);
        c->VSSetShaderResources(0, 128, vs); c->PSSetShaderResources(0, 128, ps);
        c->GSSetShaderResources(0, 128, gs); c->HSSetShaderResources(0, 128, hs);
        c->DSSetShaderResources(0, 128, ds); c->CSSetShaderResources(0, 128, cs);
        c->CSSetUnorderedAccessViews(0, uavCount, uav, keepCounts);
        c->CSSetConstantBuffers(0, 1, &constant); c->CSSetSamplers(0, 1, &sampler);
        c->CSSetShader(shader, classes, classCount);
        ReleaseArray(cs); ReleaseArray(vs); ReleaseArray(ps); ReleaseArray(gs); ReleaseArray(hs); ReleaseArray(ds);
        ReleaseArray(uav); ReleaseArray(omUav); ReleaseArray(rt); ReleaseArray(classes);
        if (shader) shader->Release(); if (constant) constant->Release();
        if (sampler) sampler->Release(); if (depth) depth->Release();
    }
#endif
    // End of Code Modification - Probe GI DX12
    static void ClearCompute(ID3D11DeviceContext* context, UINT uavCount = 8)
    {
        ID3D11ShaderResourceView* srv[128] = {};
        ID3D11UnorderedAccessView* uavs[64] = {};
        context->CSSetShaderResources(0, 128, srv);
        context->CSSetUnorderedAccessViews(0, uavCount, uavs, nullptr);
    }
private:
    template<class T, size_t N> static void ReleaseArray(T* (&items)[N])
    { for (T* item : items) if (item) item->Release(); }
    ID3D11DeviceContext* c;
    // Code Modification - Probe GI DX12: Only a native D3D11 context retains legacy graphics and compute bindings.
#if !defined(CRY_RENDERER_DIRECT3D) || CRY_RENDERER_DIRECT3D != 120
    ID3D11ComputeShader* shader = nullptr;
    ID3D11ClassInstance* classes[256] = {}; UINT classCount = 256;
    ID3D11Buffer* constant = nullptr; ID3D11SamplerState* sampler = nullptr;
    ID3D11ShaderResourceView* cs[128] = {}, *vs[128] = {}, *ps[128] = {}, *gs[128] = {}, *hs[128] = {}, *ds[128] = {};
    ID3D11UnorderedAccessView* uav[64] = {}, *omUav[64] = {};
    ID3D11RenderTargetView* rt[8] = {}; ID3D11DepthStencilView* depth = nullptr;
    UINT rtCount = 0, uavCount = 8;
#endif
    // End of Code Modification - Probe GI DX12
};

void CopyVec(float (&target)[3], Vec3 value)
{ target[0] = value.x; target[1] = value.y; target[2] = value.z; }
}

struct Renderer::Impl
{
    // Code Modification - Probe GI Pass Timing
    GIPassTiming::PassTimer passTimer;
    // End of Code Modification - Probe GI Pass Timing
    ComPtr<ID3D11Device> device;
    ComPtr<ID3D11DeviceContext> context;
    ComPtr<ID3D11ComputeShader> trace, integrate, filter, gather, syncCache; // Code Modification - Probe GI Cache Synchronization
    // Code Modification - Probe Surface Gather: Allocate these resources only for the supplemental pass.
    ComPtr<ID3D11ComputeShader> traceSurfaces;
    ComPtr<ID3D11ComputeShader> traceScreenSurfaces; // Code Modification - Screen-Space Probe Gather
    // Code Modification - Probe GI Wide BVH: The four-wide walk variants and the constants that locate the wide trees.
    ComPtr<ID3D11ComputeShader> traceWide, traceSurfacesWide, traceScreenSurfacesWide;
    ComPtr<ID3D11Buffer> wideNodeConstants;
    bool wideTraceFailed = false;
    // End of Code Modification - Probe GI Wide BVH
    // Code Modification - Field Trace Ray Groups: The one-ray-per-thread field trace, compiled on first use so the original
    // path compiles and dispatches nothing new. A failed compile falls back to the original shader for the session.
    ComPtr<ID3D11ComputeShader> traceRayGroups, traceRayGroupsWide;
    bool traceRayGroupsFailed = false;
    ID3D11ComputeShader* PrepareTraceRayGroups()
    {
        std::string error;
        if (!traceRayGroups && !traceRayGroupsFailed && !Compile(device.Get(), shaderDirectory, bvhIncludeDirectory,
            L"ProbeGITrace.hlsl", "TraceProbesRayGroupsCS", traceRayGroups, error, field.Settings().localHistoryGroups == 2, sourceReader))
            traceRayGroupsFailed = true;
        return traceRayGroupsFailed ? nullptr : traceRayGroups.Get();
    }
    // End of Code Modification - Field Trace Ray Groups
    // Code Modification - Probe GI Direct Gather Output: The host target is held so its address cannot be reused while the view exists.
    ComPtr<ID3D11Texture2D> gatherOutputTexture;
    ComPtr<ID3D11UnorderedAccessView> gatherOutputUAV;
    bool wroteGatherOutputTexture = false;
    // End of Code Modification - Probe GI Direct Gather Output
    ComPtr<ID3D11Texture2D> surfaceSamples;
    ComPtr<ID3D11ShaderResourceView> surfaceSamplesSRV;
    ComPtr<ID3D11UnorderedAccessView> surfaceSamplesUAV;
    UINT surfaceWidth = 0, surfaceHeight = 0;
    // Code Modification - Surface Radiosity Filter: Filter the low-resolution surface lighting before resolve.
    ComPtr<ID3D11ComputeShader> filterSurfaceSamples;
    ComPtr<ID3D11ShaderResourceView> filteredSurfaceSamplesSRV;
    ComPtr<ID3D11UnorderedAccessView> filteredSurfaceSamplesUAV;
    // End of Code Modification - Surface Radiosity Filter
    // Code Modification - Screen Probe Directional Lighting: Luminance direction per probe, filtered with the same weights as the radiance.
    // The textures are always bound with the surface samples because the shaders declare them in every surface method.
    ComPtr<ID3D11ShaderResourceView> surfaceDirectionSRV, filteredSurfaceDirectionSRV;
    ComPtr<ID3D11UnorderedAccessView> surfaceDirectionUAV, filteredSurfaceDirectionUAV;
    // End of Code Modification - Screen Probe Directional Lighting
    // Code Modification - Surface Radiosity History: Read the previous atlas while publishing each slot at most once.
    Buffer surfaceHistory[2], surfaceClaims;
    Buffer surfaceDebugSamples; // Code Modification - Surface Radiosity Debug: Allocate only while the overlay is requested.
#if defined(CRY_RENDERER_DIRECT3D) && CRY_RENDERER_DIRECT3D == 120
    // Code Modification - Probe GI DX12: A reflected UAV needs a descriptor even when its write branch is disabled.
    Buffer inactiveDebugTarget;
    // End of Code Modification - Probe GI DX12
#endif
    bool surfaceDebugReady = false; // Code Modification - Surface Radiosity Debug
    uint32_t readSurfaceHistory = 0;
    bool resetSurfaceHistory = true;
    bool lastSurfaceScreenTraces = false; // Code Modification - Screen-Space Probe Gather
    // Code Modification - Probe GI Surface Stability: Keys from the two anchor layouts are not interchangeable.
    uint32_t lastSurfaceAnchorMode = 0;
    float lastSurfaceAnchorSpacing = 0.0f;
    UINT surfaceHistoryCapacity = 0;
    // End of Code Modification - Probe GI Surface Stability
    // Code Modification - Screen Probe Filtering: Ping-pong probe radiance and the receiver each probe was traced from.
    struct ProbeImage
    {
        ComPtr<ID3D11Texture2D> texture;
        ComPtr<ID3D11ShaderResourceView> srv;
        ComPtr<ID3D11UnorderedAccessView> uav;
    };
    ComPtr<ID3D11ComputeShader> screenProbeTemporal;
    ProbeImage screenProbeHistory[2], screenProbeGeometry[2];
    ProbeImage screenProbeDirectionHistory[2]; // Code Modification - Screen Probe Directional Lighting
    UINT screenProbeHistoryWidth = 0, screenProbeHistoryHeight = 0;
    uint32_t readScreenProbeHistory = 0;
    bool screenProbeHistoryValid = false;
    float previousWorldToClip[16] = {};
    bool CreateProbeImage(UINT w, UINT h, DXGI_FORMAT format, ProbeImage& image, std::string& error)
    {
        D3D11_TEXTURE2D_DESC desc = {};
        desc.Width = w; desc.Height = h; desc.MipLevels = desc.ArraySize = 1;
        desc.Format = format;
        desc.SampleDesc.Count = 1;
        desc.Usage = D3D11_USAGE_DEFAULT;
        desc.BindFlags = D3D11_BIND_SHADER_RESOURCE | D3D11_BIND_UNORDERED_ACCESS;
        ProbeImage created;
        if (!Check(device->CreateTexture2D(&desc, nullptr, created.texture.GetAddressOf()), "Create screen probe history", error) ||
            !CreateImageViews(created.texture.Get(), format, created.srv.GetAddressOf(), created.uav.GetAddressOf(), error))
            return false;
        image = std::move(created);
        return true;
    }
    bool PrepareScreenProbeHistory(std::string& error)
    {
        if (!screenProbeTemporal && !Compile(device.Get(), shaderDirectory, bvhIncludeDirectory,
            L"ProbeGIGather.hlsl", "ScreenProbeTemporalCS", screenProbeTemporal, error,
            field.Settings().localHistoryGroups == 2, sourceReader))
            return false;
        if (screenProbeHistoryWidth == surfaceWidth && screenProbeHistoryHeight == surfaceHeight && screenProbeHistory[0].texture)
            return true;
        for (uint32_t i = 0; i < 2; ++i)
            if (!CreateProbeImage(surfaceWidth, surfaceHeight, DXGI_FORMAT_R16G16B16A16_FLOAT, screenProbeHistory[i], error) ||
                !CreateProbeImage(surfaceWidth, surfaceHeight, DXGI_FORMAT_R32G32B32A32_FLOAT, screenProbeGeometry[i], error) ||
                !CreateProbeImage(surfaceWidth, surfaceHeight, DXGI_FORMAT_R16G16B16A16_FLOAT, screenProbeDirectionHistory[i], error)) // Code Modification - Screen Probe Directional Lighting
                return false;
        screenProbeHistoryWidth = surfaceWidth;
        screenProbeHistoryHeight = surfaceHeight;
        screenProbeHistoryValid = false; // New images hold no reprojectable data.
        return true;
    }
    void ReleaseScreenProbeHistory()
    {
        for (uint32_t i = 0; i < 2; ++i)
        {
            screenProbeHistory[i] = {};
            screenProbeGeometry[i] = {};
            screenProbeDirectionHistory[i] = {}; // Code Modification - Screen Probe Directional Lighting
        }
        screenProbeHistoryWidth = screenProbeHistoryHeight = 0;
        screenProbeHistoryValid = false;
    }
    // End of Code Modification - Screen Probe Filtering
    // Code Modification - Screen Probe A-Trous Filter: Two wavelet passes after the temporal stage; the first writes the free
    // filtered-samples texture, the second this image, which the gather then reads. Created only while the filter is enabled.
    ComPtr<ID3D11ComputeShader> screenProbeAtrousFirst, screenProbeAtrousSecond;
    ProbeImage screenProbeAtrous;
    bool PrepareScreenProbeAtrous(std::string& error)
    {
        if (!screenProbeAtrousFirst && !Compile(device.Get(), shaderDirectory, bvhIncludeDirectory,
            L"ProbeGIGather.hlsl", "ScreenProbeAtrousFirstCS", screenProbeAtrousFirst, error,
            field.Settings().localHistoryGroups == 2, sourceReader))
            return false;
        if (!screenProbeAtrousSecond && !Compile(device.Get(), shaderDirectory, bvhIncludeDirectory,
            L"ProbeGIGather.hlsl", "ScreenProbeAtrousSecondCS", screenProbeAtrousSecond, error,
            field.Settings().localHistoryGroups == 2, sourceReader))
            return false;
        D3D11_TEXTURE2D_DESC desc = {};
        if (screenProbeAtrous.texture)
            screenProbeAtrous.texture->GetDesc(&desc);
        if (screenProbeAtrous.texture && desc.Width == surfaceWidth && desc.Height == surfaceHeight)
            return true;
        return CreateProbeImage(surfaceWidth, surfaceHeight, DXGI_FORMAT_R16G16B16A16_FLOAT, screenProbeAtrous, error);
    }
    // End of Code Modification - Screen Probe A-Trous Filter
    // Code Modification - Gather Profile Bound: One R32F texel per base tile holds the brightest probe luminance of the 4x4 tile
    // footprint the thin profile search reads. One extra row and column cover the base tile -1 produced by the probe jitter.
    // Created only while r_GIGatherProfileBound is on, so the original path allocates and dispatches nothing new.
    ComPtr<ID3D11ComputeShader> profileBoundShader;
    ProbeImage profileBound;
    bool PrepareProfileBound(std::string& error)
    {
        if (!profileBoundShader && !Compile(device.Get(), shaderDirectory, bvhIncludeDirectory,
            L"ProbeGIGather.hlsl", "ScreenProbeProfileBoundCS", profileBoundShader, error,
            field.Settings().localHistoryGroups == 2, sourceReader))
            return false;
        D3D11_TEXTURE2D_DESC desc = {};
        if (profileBound.texture)
            profileBound.texture->GetDesc(&desc);
        if (profileBound.texture && desc.Width == surfaceWidth + 1 && desc.Height == surfaceHeight + 1)
            return true;
        return CreateProbeImage(surfaceWidth + 1, surfaceHeight + 1, DXGI_FORMAT_R32_FLOAT, profileBound, error);
    }
    // End of Code Modification - Gather Profile Bound
    bool lastScreenProbeGather = false; // Code Modification - Screen Probe Gather
    // End of Code Modification - Surface Radiosity History
    // End of Code Modification - Probe Surface Gather
    ComPtr<ID3D11Buffer> constants;
    ComPtr<ID3D11SamplerState> sampler;
    ComPtr<ID3D11Texture2D> whiteTexture, output;
    ComPtr<ID3D11ShaderResourceView> whiteSRV, outputSRV;
    // Code Modification - RT Reflections Blend Layer: The record is now 112 bytes (64 -> 112, see SSvoBvhHitMaterialMaps).
    Buffer emptyHitMaterialMaps; // Code Modification - Probe GI Emission Maps: One zeroed record matching the renderer's map table stride. (Code Modification - RT Reflections Vegetation Translucency: 48 -> 64)
    ComPtr<ID3D11UnorderedAccessView> outputUAV;
    Buffer probes, clipmaps, indirection, updates, lights, rays, completion, filteredIrradiance;
    Cache cache[2]; uint32_t readCache = 0;
    std::vector<uint32_t> lastCacheUpdates; // Code Modification - Probe GI Cache Synchronization
    struct Pending
    {
        ComPtr<ID3D11Buffer> staging;
        ComPtr<ID3D11Query> ready;
        std::vector<UpdateToken> tokens;
        bool active = false;
    } pending[ReadbackCount];
    Field field;
    Tuning tuning;
    FrameStats stats;
    uint64_t uploadedLayoutRevision = 0; // Code Modification - Probe Layout Upload: A fresh renderer has no resident mapping.
    uint64_t lightingRevision = 0, lightingRefreshRevision = 0;
    bool haveLightingRevision = false, initialized = false;
    UINT width = 0, height = 0;

    // Code Modification - Probe Surface Priority: Read a compact mask without waiting for the GPU.
    ComPtr<ID3D11ComputeShader> markVisible;
    Buffer visibleMaskBuffer;
    ComPtr<ID3D11Buffer> visibleMaskStaging;
    std::vector<uint32_t> visibleMask;
    std::vector<uint32_t> sparseVisibleMask; // Code Modification - Probe Sparse Allocation
    uint64_t visibleMaskLayout = 0, visibleMaskFrame = 0;
    uint64_t pendingMaskLayout = 0, pendingMaskFrame = 0;
    // Code Modification - Probe Demand Retention: Associate the toroidal mask with the world cells it marked.
    std::array<ClipmapDesc, MaxClipmaps> visibleMaskClipmaps{}, pendingMaskClipmaps{};
    // End of Code Modification - Probe Demand Retention
    uint32_t visibilityDispatches = 0;
    bool visibleMaskPending = false;
    // Code Modification - Probe Demand Debug: Share the marker between scheduling and the optional debug view.
    std::wstring shaderDirectory, bvhIncludeDirectory;
    ShaderSourceReader sourceReader = nullptr; // Code Modification - Probe GI Packaged Shaders

    bool InitializeVisibleMask(std::string& error)
    {
        if (markVisible) return true;
        const UINT words = (static_cast<UINT>(field.Current().indirection.size()) + 31u) / 32u; // Code Modification - Probe Sparse Allocation
        ComPtr<ID3D11ComputeShader> shader;
        Buffer buffer;
        ComPtr<ID3D11Buffer> staging;
        if (!Compile(device.Get(), shaderDirectory, bvhIncludeDirectory,
                     L"ProbeGIMarkVisible.hlsl", "MarkVisibleProbesCS", shader, error, false, sourceReader) ||
            !MakeClearableBuffer(device.Get(), words, sizeof(uint32_t), buffer, error)) return false;
        D3D11_BUFFER_DESC desc = {};
        desc.ByteWidth = words * sizeof(uint32_t);
        desc.Usage = D3D11_USAGE_STAGING;
        desc.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
        if (!Check(device->CreateBuffer(&desc, nullptr, staging.GetAddressOf()), "Create visible probe readback", error))
            return false;
        visibleMask.resize(words);
        visibleMaskBuffer = std::move(buffer);
        visibleMaskStaging = std::move(staging);
        markVisible = std::move(shader);
        return true;
    }

    void ReleaseVisibleMask()
    {
        markVisible.Reset();
        visibleMaskBuffer = {};
        visibleMaskStaging.Reset();
        std::vector<uint32_t>().swap(visibleMask);
        visibleMaskLayout = visibleMaskFrame = 0;
        visibleMaskPending = false;
    }
    // End of Code Modification - Probe Demand Debug

    bool ReadVisibleMask(std::string& error)
    {
        if (!visibleMaskPending) return true;
        D3D11_MAPPED_SUBRESOURCE mapped = {};
        const HRESULT result = context->Map(visibleMaskStaging.Get(), 0, D3D11_MAP_READ, D3D11_MAP_FLAG_DO_NOT_WAIT, &mapped);
        if (result == DXGI_ERROR_WAS_STILL_DRAWING) return true;
        if (!Check(result, "Map visible probe mask", error)) return false;
        memcpy(visibleMask.data(), mapped.pData, visibleMask.size() * sizeof(uint32_t));
        context->Unmap(visibleMaskStaging.Get(), 0);
        visibleMaskLayout = pendingMaskLayout;
        visibleMaskFrame = pendingMaskFrame;
        visibleMaskClipmaps = pendingMaskClipmaps; // Code Modification - Probe Demand Retention
        // Code Modification - Probe Sparse Allocation: Readback marks cells independently of the physical atlas.
        if (field.Settings().sparseSlots)
        {
            if (field.Current().frame - visibleMaskFrame <= 8)
                field.AllocateDemand(visibleMask, visibleMaskClipmaps, sparseVisibleMask);
            else
                sparseVisibleMask.clear();
            visibleMaskLayout = field.Current().layoutRevision;
        }
        // End of Code Modification - Probe Sparse Allocation
        visibleMaskPending = false;
        return true;
    }
    // End of Code Modification - Probe Surface Priority

    // Code Modification - Probe Demand Retention: Discard recycled slots while preserving requests for unchanged cells.
    void KeepVisibleCells(const Snapshot& snapshot)
    {
        if (visibleMaskLayout == 0 || snapshot.frame - visibleMaskFrame > 8
            || visibleMaskLayout == snapshot.layoutRevision)
            return;

        for (size_t slot = 0; slot < snapshot.probes.size(); ++slot)
        {
            const uint32_t bit = 1u << (slot % 32u);
            uint32_t& word = visibleMask[slot / 32u];
            if ((word & bit) == 0)
                continue;

            const ProbeDesc& probe = snapshot.probes[slot];
            const ClipmapDesc& marked = visibleMaskClipmaps[probe.clipmap];
            const int32_t n = static_cast<int32_t>(marked.resolution);
            for (int axis = 0; axis < 3; ++axis)
            {
                const int32_t cell = probe.worldCell[axis];
                if (cell < marked.minCell[axis] || cell >= marked.minCell[axis] + n)
                {
                    word &= ~bit;
                    break;
                }
            }
        }
        visibleMaskLayout = snapshot.layoutRevision;
    }
    // End of Code Modification - Probe Demand Retention

    bool Poll(std::string& error)
    {
        for (Pending& p : pending)
        {
            if (!p.active) continue;
            BOOL ready = FALSE;
            HRESULT result = context->GetData(p.ready.Get(), &ready, sizeof(ready), D3D11_ASYNC_GETDATA_DONOTFLUSH);
            if (result == S_FALSE || (result == S_OK && !ready)) continue;
            if (!Check(result, "Readback query", error)) return false;
            D3D11_MAPPED_SUBRESOURCE map = {};
            result = context->Map(p.staging.Get(), 0, D3D11_MAP_READ, D3D11_MAP_FLAG_DO_NOT_WAIT, &map);
            if (result == DXGI_ERROR_WAS_STILL_DRAWING) continue;
            if (!Check(result, "Map completion", error)) return false;
            const UInt4* records = static_cast<const UInt4*>(map.pData);
            for (size_t i = 0; i < p.tokens.size(); ++i)
            {
                const UpdateToken& token = p.tokens[i]; const UInt4& resultRecord = records[i];
                if (resultRecord.x != token.probe || resultRecord.y != token.generation || resultRecord.z != token.epoch)
                { field.Cancel(token); continue; }
                TraceStatus status = TraceStatus::Unknown;
                // Code Modification - Probe Surface Placement: Reuse the completion record for a cell-relative offset.
                Vec3 cellOffset{};
                const uint32_t completion = resultRecord.w & 3u;
                const bool inactive = completion == 1u && (resultRecord.w & 4u) != 0; // Code Modification - Probe GI Classification
                if (completion == 1u) status = TraceStatus::Complete;
                else if (completion == 2u) status = TraceStatus::InvalidPlacement;
                else if (completion == 3u)
                {
                    status = TraceStatus::Relocate;
                    const uint32_t packed = resultRecord.w >> 2;
                    cellOffset = Vec3(float(packed & 255u), float((packed >> 8) & 255u), float((packed >> 16) & 255u))
                        / 255.0f - Vec3(0.5f, 0.5f, 0.5f);
                }
                // End of Code Modification - Probe Surface Placement
                const uint8_t backfaceRatio = status == TraceStatus::Relocate ? 255u : uint8_t((resultRecord.w >> 8) & 255u); // Code Modification - Probe GI Sphere Debug
                if (field.Commit(token, status, cellOffset, inactive, backfaceRatio)) // Code Modification - Probe GI Classification; Probe GI Sphere Debug
                {
                    if (status == TraceStatus::Complete) ++stats.completed;
                    else if (status == TraceStatus::InvalidPlacement) ++stats.invalid;
                    else if (status == TraceStatus::Unknown) ++stats.unknown;
                }
            }
            context->Unmap(p.staging.Get(), 0);
            p.active = false; p.tokens.clear();
        }
        return true;
    }

    // Code Modification - Probe GI DX12: The device wrapper requires explicit typed descriptors for compute images.
    bool CreateImageViews(ID3D11Texture2D* texture, DXGI_FORMAT format, ID3D11ShaderResourceView** srv,
                          ID3D11UnorderedAccessView** uav, std::string& error)
    {
        D3D11_SHADER_RESOURCE_VIEW_DESC read = {};
        read.Format = format;
        read.ViewDimension = D3D11_SRV_DIMENSION_TEXTURE2D;
        read.Texture2D.MipLevels = 1;
        D3D11_UNORDERED_ACCESS_VIEW_DESC write = {};
        write.Format = format;
        write.ViewDimension = D3D11_UAV_DIMENSION_TEXTURE2D;
        return Check(device->CreateShaderResourceView(texture, &read, srv), "Create probe image SRV", error)
            && Check(device->CreateUnorderedAccessView(texture, &write, uav), "Create probe image UAV", error);
    }
    // End of Code Modification - Probe GI DX12

    bool Resize(UINT w, UINT h, std::string& error)
    {
        if (w == width && h == height && output) return true;
        ComPtr<ID3D11Texture2D> texture;
        ComPtr<ID3D11ShaderResourceView> srv;
        ComPtr<ID3D11UnorderedAccessView> uav;
        D3D11_TEXTURE2D_DESC d = {};
        d.Width = w; d.Height = h; d.MipLevels = d.ArraySize = 1;
        d.Format = DXGI_FORMAT_R32G32B32A32_FLOAT; d.SampleDesc.Count = 1;
        d.Usage = D3D11_USAGE_DEFAULT; d.BindFlags = D3D11_BIND_SHADER_RESOURCE | D3D11_BIND_UNORDERED_ACCESS;
        if (!Check(device->CreateTexture2D(&d, nullptr, texture.GetAddressOf()), "Create output", error) ||
            !CreateImageViews(texture.Get(), d.Format, srv.GetAddressOf(), uav.GetAddressOf(), error)) return false;
        output = std::move(texture); outputSRV = std::move(srv); outputUAV = std::move(uav);
        width = w; height = h;
        return true;
    }

    // Code Modification - Probe GI Direct Gather Output: The host target replaces the own output only when the gather can write it
    // exactly as it writes its own: same size, RGBA32F and UAV capable. Otherwise the caller keeps the own output and the host copy.
    bool PrepareGatherOutput(ID3D11Texture2D* texture, UINT w, UINT h)
    {
        D3D11_TEXTURE2D_DESC d = {};
        texture->GetDesc(&d);
        if (d.Width != w || d.Height != h || d.ArraySize != 1 || d.SampleDesc.Count != 1
            || (d.Format != DXGI_FORMAT_R32G32B32A32_FLOAT && d.Format != DXGI_FORMAT_R32G32B32A32_TYPELESS
                && d.Format != DXGI_FORMAT_R16G16B16A16_FLOAT && d.Format != DXGI_FORMAT_R16G16B16A16_TYPELESS) // Code Modification - Probe GI Half Gather Output
            || (d.BindFlags & D3D11_BIND_UNORDERED_ACCESS) == 0)
            return false;
        if (texture != gatherOutputTexture.Get() || !gatherOutputUAV)
        {
            gatherOutputTexture.Reset();
            gatherOutputUAV.Reset();
            D3D11_UNORDERED_ACCESS_VIEW_DESC write = {};
            write.Format = DXGI_FORMAT_R32G32B32A32_FLOAT;
            // Code Modification - Probe GI Half Gather Output: r_GIGatherHalfOutput hands over an RGBA16F target; the typed store converts.
            if (d.Format == DXGI_FORMAT_R16G16B16A16_FLOAT || d.Format == DXGI_FORMAT_R16G16B16A16_TYPELESS)
                write.Format = DXGI_FORMAT_R16G16B16A16_FLOAT;
            // End of Code Modification - Probe GI Half Gather Output
            write.ViewDimension = D3D11_UAV_DIMENSION_TEXTURE2D;
            if (FAILED(device->CreateUnorderedAccessView(texture, &write, gatherOutputUAV.GetAddressOf())))
            {
                gatherOutputUAV.Reset();
                return false;
            }
            gatherOutputTexture = texture;
        }
        // Nothing reads the own output while the host target is written, so one full-resolution RGBA32F target is enough.
        output.Reset(); outputSRV.Reset(); outputUAV.Reset();
        width = height = 0;
        return true;
    }
    // End of Code Modification - Probe GI Direct Gather Output

    // Code Modification - Probe Surface Gather: Lazily prepare one output sample per screen tile.
    bool ResizeSurfaceSamples(UINT w, UINT h, std::string& error, bool screenTraces, bool projectedAnchors) // Code Modification - Screen-Space Probe Gather, Probe GI Surface Stability
    {
        // Code Modification - Screen-Space Probe Gather: Compile only the active tracing path.
        auto& trace = screenTraces ? traceScreenSurfaces : traceSurfaces;
        const char* entry = screenTraces ? "TraceScreenProbeSurfacesCS" : "TraceProbeSurfacesCS";
        if (!trace && !Compile(device.Get(), shaderDirectory, bvhIncludeDirectory, L"ProbeGITrace.hlsl", entry, trace, error,
            field.Settings().localHistoryGroups == 2, sourceReader))
            return false;
        // End of Code Modification - Screen-Space Probe Gather
        // Code Modification - Surface Radiosity Filter: The resolve and its filter share one sampling layout.
        if (!filterSurfaceSamples && !Compile(device.Get(), shaderDirectory, bvhIncludeDirectory,
            L"ProbeGIGather.hlsl", "FilterSurfaceSamplesCS", filterSurfaceSamples, error,
            field.Settings().localHistoryGroups == 2, sourceReader))
            return false;
        // End of Code Modification - Surface Radiosity Filter
        // Code Modification - Surface Radiosity History: The world-space cache is independent of viewport resolution.
        // Code Modification - Probe GI Surface Stability: The projected grid keeps more resident anchors than the triangle cells.
        const UINT historyCapacity = projectedAnchors ? 131072u : 32768u;
        if (surfaceClaims.resource && surfaceHistoryCapacity != historyCapacity)
        {
            surfaceHistory[0] = {};
            surfaceHistory[1] = {};
            surfaceClaims = {};
            surfaceDebugSamples = {};
        }
        // End of Code Modification - Probe GI Surface Stability
        if (!surfaceClaims.resource)
        {
            constexpr UINT historyStride = 48; // Code Modification - Surface Ray Guiding: Key, radiance, publication and eight packed bin luminances.
            Buffer first, second, claims;
            if (!MakeClearableBuffer(device.Get(), historyCapacity, historyStride, first, error) ||
                !MakeClearableBuffer(device.Get(), historyCapacity, historyStride, second, error) ||
                !MakeClearableBuffer(device.Get(), historyCapacity, sizeof(uint32_t), claims, error))
                return false;
            surfaceHistory[0] = std::move(first);
            surfaceHistory[1] = std::move(second);
            surfaceClaims = std::move(claims);
            surfaceHistoryCapacity = historyCapacity; // Code Modification - Probe GI Surface Stability
            resetSurfaceHistory = false;
        }
        // End of Code Modification - Surface Radiosity History
        if (w == surfaceWidth && h == surfaceHeight && surfaceSamples)
            return true;
        D3D11_TEXTURE2D_DESC desc = {};
        desc.Width = w; desc.Height = h; desc.MipLevels = desc.ArraySize = 1;
        desc.Format = DXGI_FORMAT_R16G16B16A16_FLOAT;
        desc.SampleDesc.Count = 1;
        desc.Usage = D3D11_USAGE_DEFAULT;
        desc.BindFlags = D3D11_BIND_SHADER_RESOURCE | D3D11_BIND_UNORDERED_ACCESS;
        ComPtr<ID3D11Texture2D> texture;
        ComPtr<ID3D11ShaderResourceView> srv;
        ComPtr<ID3D11UnorderedAccessView> uav;
        if (!Check(device->CreateTexture2D(&desc, nullptr, texture.GetAddressOf()), "Create surface samples", error) ||
            !CreateImageViews(texture.Get(), desc.Format, srv.GetAddressOf(), uav.GetAddressOf(), error))
            return false;
        // Code Modification - Surface Radiosity Filter: Publish both textures together after allocation succeeds.
        ComPtr<ID3D11Texture2D> filtered;
        ComPtr<ID3D11ShaderResourceView> filteredSRV;
        ComPtr<ID3D11UnorderedAccessView> filteredUAV;
        if (!Check(device->CreateTexture2D(&desc, nullptr, filtered.GetAddressOf()), "Create filtered surface samples", error) ||
            !CreateImageViews(filtered.Get(), desc.Format, filteredSRV.GetAddressOf(), filteredUAV.GetAddressOf(), error))
            return false;
        filteredSurfaceSamplesSRV = std::move(filteredSRV);
        filteredSurfaceSamplesUAV = std::move(filteredUAV);
        // End of Code Modification - Surface Radiosity Filter
        // Code Modification - Screen Probe Directional Lighting: Same layout as the samples; written only when the feature is enabled.
        {
            ProbeImage direction, filteredDirection;
            if (!CreateProbeImage(w, h, DXGI_FORMAT_R16G16B16A16_FLOAT, direction, error) ||
                !CreateProbeImage(w, h, DXGI_FORMAT_R16G16B16A16_FLOAT, filteredDirection, error))
                return false;
            const float clearValue[4] = {};
            context->ClearUnorderedAccessViewFloat(direction.uav.Get(), clearValue);
            context->ClearUnorderedAccessViewFloat(filteredDirection.uav.Get(), clearValue);
            surfaceDirectionSRV = direction.srv; surfaceDirectionUAV = direction.uav;
            filteredSurfaceDirectionSRV = filteredDirection.srv; filteredSurfaceDirectionUAV = filteredDirection.uav;
        }
        // End of Code Modification - Screen Probe Directional Lighting
        surfaceSamples = std::move(texture);
        surfaceSamplesSRV = std::move(srv);
        surfaceSamplesUAV = std::move(uav);
        surfaceWidth = w; surfaceHeight = h;
        return true;
    }
    // End of Code Modification - Probe Surface Gather

    void Bind(const SceneBindings& scene, const ViewInputs& view, Cache& source)
    {
        // Code Modification - Probe GI Live Sky: Bind the existing cube alongside the trace inputs.
        ID3D11ShaderResourceView* views[14] = {
            probes.srv.Get(), clipmaps.srv.Get(), indirection.srv.Get(), updates.srv.Get(),
            source.irradiance.srv.Get(), source.moments.srv.Get(), source.metadata.srv.Get(),
            lights.srv.Get(), rays.srv.Get(), nullptr, view.worldPosition, view.worldNormalAO, view.diffuseAlbedo,
            scene.skyEnvironment};
        context->CSSetShaderResources(0, 14, views);
        // End of Code Modification - Probe GI Live Sky
        // Code Modification - Probe GI Emission Maps: Slot 57 always holds a material map table; the empty table keeps DX12 descriptors valid.
        ID3D11ShaderResourceView* geometry[8] = {scene.tlas, scene.instances, scene.blas, scene.triangles,
            scene.attributes, scene.materials, scene.materialAtlas ? scene.materialAtlas : whiteSRV.Get(),
            scene.hitMaterialMaps ? scene.hitMaterialMaps : emptyHitMaterialMaps.srv.Get()};
        context->CSSetShaderResources(50, 8, geometry);
        // End of Code Modification - Probe GI Emission Maps
        ID3D11Buffer* cb = constants.Get(); context->CSSetConstantBuffers(0, 1, &cb);
        ID3D11SamplerState* ss = sampler.Get(); context->CSSetSamplers(0, 1, &ss);
    }

    // Code Modification - Probe GI Wide BVH: Returns the trace shader to dispatch. With r_GIProbeWideBvh and a complete wide
    // copy it is the SVO_BVH_WIDE_NODES variant, and SVO_BvhWideNodes is bound; anything else keeps the binary shader.
    // SVO_BvhWideNodes is a plain global of CommonSVOBvh.cfi, so the compiler places it in $Globals, the first constant buffer
    // slot after PGConstants (b0): b1, as the compiler listing of the wide variants shows.
    static constexpr UINT WideNodeConstantSlot = 1;
    ID3D11ComputeShader* SelectTraceShader(const SceneBindings& scene, ComPtr<ID3D11ComputeShader>& wideShader, const char* entry,
                                           ID3D11ComputeShader* binaryShader)
    {
        if (!scene.wideNodes || wideTraceFailed)
            return binaryShader;
        std::string error;
        if (!wideShader && !Compile(device.Get(), shaderDirectory, bvhIncludeDirectory, L"ProbeGITrace.hlsl", entry, wideShader, error,
            field.Settings().localHistoryGroups == 2, sourceReader, true))
        {
            wideTraceFailed = true;
            return binaryShader;
        }
        if (!wideNodeConstants)
        {
            // A DX12 constant-buffer allocation is rounded up to 256 bytes, as for PGConstants.
            D3D11_BUFFER_DESC desc = {}; desc.ByteWidth = 256; desc.Usage = D3D11_USAGE_DEFAULT; desc.BindFlags = D3D11_BIND_CONSTANT_BUFFER;
            if (FAILED(device->CreateBuffer(&desc, nullptr, wideNodeConstants.GetAddressOf())))
            {
                wideTraceFailed = true;
                return binaryShader;
            }
        }
        std::array<float, 64> ranges = {};
        std::memcpy(ranges.data(), scene.wideNodeRanges, sizeof(scene.wideNodeRanges));
        context->UpdateSubresource(wideNodeConstants.Get(), 0, nullptr, ranges.data(), sizeof(ranges), sizeof(ranges));
        ID3D11Buffer* buffer = wideNodeConstants.Get();
        context->CSSetConstantBuffers(WideNodeConstantSlot, 1, &buffer);
        return wideShader.Get();
    }
    // The engine does not expect a constant buffer left in this slot by a native call.
    void ClearWideNodeConstants()
    {
        if (!wideNodeConstants)
            return;
        ID3D11Buffer* none = nullptr;
        context->CSSetConstantBuffers(WideNodeConstantSlot, 1, &none);
    }
    // End of Code Modification - Probe GI Wide BVH
};

// Code Modification - GI Shader Prewarm: Every compute shader this backend can create, including the lazily created screen gather,
// visibility and surface radiosity passes, compiled without a device on a background thread. The render thread later finds the
// bytecode in the shared cache and only creates the shader objects.
bool PrewarmShaders(const wchar_t* shaderDirectory, const wchar_t* bvhIncludeDirectory, bool secondaryLocalHistory,
                    ShaderSourceReader sourceReader, const volatile bool* cancel, std::string& error,
                    unsigned shaderSets) // Code Modification - GI Shader Prewarm Sets
{
    // Code Modification - GI Shader Prewarm Sets: The longest compiles are listed first so they start first on the worker threads.
    struct Entry { const wchar_t* file; const char* entry; bool usesLocalGroups; unsigned sets; bool wideBvh = false; }; // Code Modification - Probe GI Wide BVH: wideBvh
    static const Entry allEntries[] =
    {
        {L"ProbeGITrace.hlsl", "TraceScreenProbeSurfacesCS", true, PrewarmScreenTraceShaders},
        {L"ProbeGITrace.hlsl", "TraceProbeSurfacesCS", true, PrewarmSurfaceShaders},
        {L"ProbeGITrace.hlsl", "TraceProbesCS", true, PrewarmFieldShaders},
        {L"ProbeGIGather.hlsl", "GatherProbesCS", true, PrewarmFieldShaders},
        {L"ProbeGISpatialFilter.hlsl", "FilterProbesCS", false, PrewarmFieldShaders},
        {L"ProbeGIIntegrate.hlsl", "IntegrateProbesCS", true, PrewarmFieldShaders},
        {L"ProbeGIMarkVisible.hlsl", "MarkVisibleProbesCS", false, PrewarmFieldShaders},
        {L"ProbeGIGather.hlsl", "ScreenProbeTemporalCS", true, PrewarmSurfaceShaders | PrewarmScreenTraceShaders},
        {L"ProbeGIGather.hlsl", "FilterSurfaceSamplesCS", true, PrewarmSurfaceShaders | PrewarmScreenTraceShaders},
        {L"ProbeGIGather.hlsl", "ScreenProbeAtrousFirstCS", true, PrewarmSurfaceShaders | PrewarmScreenTraceShaders}, // Code Modification - Screen Probe A-Trous Filter
        {L"ProbeGIGather.hlsl", "ScreenProbeAtrousSecondCS", true, PrewarmSurfaceShaders | PrewarmScreenTraceShaders}, // Code Modification - Screen Probe A-Trous Filter
        {L"ProbeGIGather.hlsl", "ScreenProbeProfileBoundCS", true, PrewarmSurfaceShaders | PrewarmScreenTraceShaders}, // Code Modification - Gather Profile Bound
        {L"ProbeGISyncCache.hlsl", "SyncProbeCacheCS", true, PrewarmFieldShaders},
    };
    std::vector<Entry> entries;
    for (const Entry& entry : allEntries)
        if (entry.sets & shaderSets)
            entries.push_back(entry);
    // Code Modification - Probe GI Wide BVH: The trace entry points of the selected sets, again with the four-wide walk.
    if (shaderSets & PrewarmWideBvhTraceShaders)
    {
        std::vector<Entry> wideEntries;
        for (const Entry& entry : entries)
            if (std::wcscmp(entry.file, L"ProbeGITrace.hlsl") == 0)
            {
                wideEntries.push_back(entry);
                wideEntries.back().wideBvh = true;
            }
        entries.insert(entries.begin(), wideEntries.begin(), wideEntries.end()); // The longest compiles start first.
    }
    // End of Code Modification - Probe GI Wide BVH
    // End of Code Modification - GI Shader Prewarm Sets
    // Code Modification - GI Shader Prewarm Parallel
    return CompileInParallel(entries.size(), [&](size_t index, std::string& message)
    {
        const Entry& entry = entries[index];
        ComPtr<ID3D11ComputeShader> unused;
        return Compile(nullptr, shaderDirectory, bvhIncludeDirectory, entry.file, entry.entry, unused, message,
                       entry.usesLocalGroups && secondaryLocalHistory, sourceReader, entry.wideBvh); // Code Modification - Probe GI Wide BVH: entry.wideBvh
    }, cancel, error);
    // End of Code Modification - GI Shader Prewarm Parallel
}
// End of Code Modification - GI Shader Prewarm

Renderer::Renderer() : m(new Impl) {}
Renderer::~Renderer() = default;
void Renderer::Shutdown() { m.reset(new Impl); }

bool Renderer::Initialize(ID3D11Device* device, ID3D11DeviceContext* context,
                          const Config& config, const wchar_t* shaderDirectory,
                          const wchar_t* bvhIncludeDirectory, std::string& error,
                          FieldBufferAllocator fieldAllocator, void* allocatorContext, ShaderSourceReader sourceReader)
{
    error.clear(); Shutdown();
    // Code Modification - Probe GI DX12: The wrapper exposes the engine immediate context directly.
#if defined(CRY_RENDERER_DIRECT3D) && CRY_RENDERER_DIRECT3D == 120
    if (!device || !context || !shaderDirectory || !bvhIncludeDirectory || device->GetDeviceContext() != context)
    { error = "Probe GI requires the renderer's immediate context and two shader paths"; return false; }
#else
    if (!device || !context || !shaderDirectory || !bvhIncludeDirectory ||
        device->GetFeatureLevel() < D3D_FEATURE_LEVEL_11_0 || context->GetType() != D3D11_DEVICE_CONTEXT_IMMEDIATE)
    { error = "Probe GI requires a feature-level 11 device, its immediate context, and two shader paths"; return false; }
    ComPtr<ID3D11Device> owner; context->GetDevice(owner.GetAddressOf());
    if (owner.Get() != device) { error = "The context belongs to a different device"; return false; }
#endif
    // End of Code Modification - Probe GI DX12
    // Integration uses fixed groupshared arrays of 256 elements. Reject larger
    // ray grids before allocation or dispatch instead of indexing outside them.
    if (config.rayResolution < 4 || config.rayResolution > 16 || config.updateBudget > 65535u)
    { error = "The SM5 backend requires rayResolution in [4,16] and updateBudget <= 65535"; return false; }
    // Code Modification - Probe Local Lighting Groups: The compute and reflection layouts support at most two local atlases.
    if (config.localHistoryGroups > 2)
    { error = "The SM5 backend supports at most two local history groups"; return false; }
    // End of Code Modification - Probe Local Lighting Groups
    if (!m->field.Configure(config, &error)) return false;
    m->device = device; m->context = context;
    const UINT capacity = static_cast<UINT>(m->field.Current().probes.size());
    const UINT budget = std::min(config.updateBudget, capacity);
    const UINT rays = config.rayResolution * config.rayResolution;
    // Code Modification - Probe Local Lighting Groups: Share the specialized shader choice across every cache consumer.
    const bool secondaryLocalHistory = config.localHistoryGroups == 2;
    if (!Compile(device, shaderDirectory, bvhIncludeDirectory, L"ProbeGITrace.hlsl", "TraceProbesCS", m->trace, error, secondaryLocalHistory, sourceReader) ||
        !Compile(device, shaderDirectory, bvhIncludeDirectory, L"ProbeGIIntegrate.hlsl", "IntegrateProbesCS", m->integrate, error, secondaryLocalHistory, sourceReader) ||
        !Compile(device, shaderDirectory, bvhIncludeDirectory, L"ProbeGISpatialFilter.hlsl", "FilterProbesCS", m->filter, error, false, sourceReader) ||
        !Compile(device, shaderDirectory, bvhIncludeDirectory, L"ProbeGIGather.hlsl", "GatherProbesCS", m->gather, error, secondaryLocalHistory, sourceReader) ||
        !Compile(device, shaderDirectory, bvhIncludeDirectory, L"ProbeGISyncCache.hlsl", "SyncProbeCacheCS", m->syncCache, error, secondaryLocalHistory, sourceReader)) return false; // Code Modification - Probe GI Cache Synchronization
    // End of Code Modification - Probe Local Lighting Groups
    if (!MakeBuffer(device, capacity, sizeof(ProbeDesc), false, m->probes, error, fieldAllocator, allocatorContext) ||
        !MakeBuffer(device, config.clipmapCount, sizeof(ClipmapDesc), false, m->clipmaps, error, fieldAllocator, allocatorContext) ||
        !MakeBuffer(device, static_cast<UINT>(m->field.Current().indirection.size()), 4, false, m->indirection, error, fieldAllocator, allocatorContext) || // Code Modification - Probe Sparse Allocation
        !MakeBuffer(device, budget, 4, false, m->updates, error) ||
        !MakeBuffer(device, MaxProbeLights, sizeof(Light), false, m->lights, error) || // Code Modification - Probe Light Budget
        !MakeBuffer(device, budget * rays * (config.localHistoryGroups == 2 ? 2 : 1), 32, true, m->rays, error) || // Code Modification - Probe Local Lighting Groups
        !MakeBuffer(device, budget, 16, true, m->completion, error)) return false;
    // Code Modification - Probe Local Lighting History: Append a second directional atlas only in split mode.
    const UINT irradianceTexels = capacity * config.irradianceResolution * config.irradianceResolution;
    const UINT cacheTexels = irradianceTexels * (1u + config.localHistoryGroups); // Code Modification - Probe Local Lighting Groups
    // End of Code Modification - Probe Local Lighting History
    for (Cache& cache : m->cache)
        if (!MakeBuffer(device, cacheTexels, 16, true, cache.irradiance, error, fieldAllocator, allocatorContext) ||
            !MakeBuffer(device, capacity * config.occlusionResolution * config.occlusionResolution, 8, true, cache.moments, error, fieldAllocator, allocatorContext) ||
            !MakeBuffer(device, capacity, 16, true, cache.metadata, error, fieldAllocator, allocatorContext)) return false;
    if (!MakeBuffer(device, capacity * config.irradianceResolution * config.irradianceResolution, 16, true, m->filteredIrradiance, error, fieldAllocator, allocatorContext)) return false;
    D3D11_BUFFER_DESC cb = {}; cb.ByteWidth = sizeof(Constants); cb.Usage = D3D11_USAGE_DEFAULT; cb.BindFlags = D3D11_BIND_CONSTANT_BUFFER;
    if (!Check(device->CreateBuffer(&cb, nullptr, m->constants.GetAddressOf()), "Create constants", error)) return false;
    D3D11_SAMPLER_DESC sampler = {};
    sampler.Filter = D3D11_FILTER_MIN_MAG_MIP_LINEAR;
    sampler.AddressU = sampler.AddressV = sampler.AddressW = D3D11_TEXTURE_ADDRESS_WRAP;
    sampler.MaxLOD = std::numeric_limits<float>::max(); sampler.ComparisonFunc = D3D11_COMPARISON_NEVER;
    if (!Check(device->CreateSamplerState(&sampler, m->sampler.GetAddressOf()), "Create sampler", error)) return false;
    D3D11_TEXTURE2D_DESC white = {}; white.Width = white.Height = white.MipLevels = white.ArraySize = 1;
    white.Format = DXGI_FORMAT_R8G8B8A8_UNORM; white.SampleDesc.Count = 1;
    white.Usage = D3D11_USAGE_IMMUTABLE; white.BindFlags = D3D11_BIND_SHADER_RESOURCE;
#if defined(CRY_RENDERER_DIRECT3D) && CRY_RENDERER_DIRECT3D == 120
    // Code Modification - Probe GI DX12 Fallback Texture: The DX12 texture layer accepts only default usage and reports an error for
    // immutable textures on every Probe GI initialization; default usage with initial data is equivalent for this read-only texel.
    white.Usage = D3D11_USAGE_DEFAULT;
    // End of Code Modification - Probe GI DX12 Fallback Texture
#endif
    const UINT whitePixel = 0xffffffffu;
    // Code Modification - Probe GI DX12: The deferred upload uses the slice pitch to bound the CPU-side copy.
    D3D11_SUBRESOURCE_DATA initial = {}; initial.pSysMem = &whitePixel;
    initial.SysMemPitch = initial.SysMemSlicePitch = sizeof(whitePixel);
    // End of Code Modification - Probe GI DX12
    if (!Check(device->CreateTexture2D(&white, &initial, m->whiteTexture.GetAddressOf()), "Create material fallback", error)) return false;
    D3D11_SHADER_RESOURCE_VIEW_DESC whiteView = {}; whiteView.Format = white.Format;
    whiteView.ViewDimension = D3D11_SRV_DIMENSION_TEXTURE2DARRAY; whiteView.Texture2DArray.MipLevels = whiteView.Texture2DArray.ArraySize = 1;
    if (!Check(device->CreateShaderResourceView(m->whiteTexture.Get(), &whiteView, m->whiteSRV.GetAddressOf()), "Create material fallback SRV", error)) return false;
    // Code Modification - RT Reflections Blend Layer: SSvoBvhHitMaterialMaps grew from 64 to 112 bytes with the blend layer fields.
    if (!MakeBuffer(device, 1, 112, false, m->emptyHitMaterialMaps, error)) return false; // Code Modification - Probe GI Emission Maps; Code Modification - RT Reflections Vegetation Translucency
    // End of Code Modification - RT Reflections Blend Layer
    for (Impl::Pending& pending : m->pending)
    {
        D3D11_BUFFER_DESC stage = {}; stage.ByteWidth = budget * 16;
        stage.Usage = D3D11_USAGE_STAGING; stage.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
        if (!Check(device->CreateBuffer(&stage, nullptr, pending.staging.GetAddressOf()), "Create readback", error)) return false;
        D3D11_QUERY_DESC query = {}; query.Query = D3D11_QUERY_EVENT;
        if (!Check(device->CreateQuery(&query, pending.ready.GetAddressOf()), "Create readback query", error)) return false;
    }
    // Code Modification - Probe Surface Priority: Keep the marker and its staging buffer out of the disabled path.
    // Code Modification - Probe Demand Debug: Keep the source paths for late debug activation.
    m->sourceReader = sourceReader; // Code Modification - Probe GI Packaged Shaders
    m->shaderDirectory = shaderDirectory;
    m->bvhIncludeDirectory = bvhIncludeDirectory;
    if ((config.sparseSlots || config.visiblePriority != VisiblePriority::Disabled) && !m->InitializeVisibleMask(error)) // Code Modification - Probe Sparse Allocation
        return false;
    // End of Code Modification - Probe Demand Debug
    // End of Code Modification - Probe Surface Priority
    m->initialized = true;
    return true;
}

bool Renderer::Render(const SceneBindings& scene, const Lighting& lighting,
                      const ViewInputs& view, uint64_t frame, std::string& error)
{
    error.clear(); m->stats = FrameStats();
    if (!m->initialized) { error = "Probe GI is not initialized"; return false; }
    if (!view.worldPosition || !view.worldNormalAO || (view.applyAlbedo && !view.diffuseAlbedo) ||
        !view.width || !view.height || view.width > 16384 || view.height > 16384 || !IsFinite(view.cameraPosition) ||
        !(view.preExposure > 0) || !std::isfinite(view.preExposure) || lighting.lightCount > MaxProbeLights || // Code Modification - Probe Light Budget
        (lighting.lightCount && !lighting.lights) || !IsFinite(lighting.skyUpper) || !IsFinite(lighting.skyLower))
    { error = "Invalid view or light inputs"; return false; }
    if (!IsFinite(scene.coverageCenter) || !std::isfinite(scene.coverageRadius) || scene.coverageRadius < 0 ||
        (scene.materialAtlas && !scene.materialTextureSize) || ((scene.instanceCount == 0) != (scene.tlasCount == 0)))
    { error = "Invalid scene coverage, material atlas size, or BVH counts"; return false; }
    const Tuning& tuning = m->tuning;
    const float tuningValues[] = {tuning.rayBias, tuning.normalBias, tuning.viewBias, tuning.visibilityFloor,
        tuning.minVariance, tuning.feedbackGain, tuning.radianceClamp, tuning.occlusionExponent,
        tuning.backfaceThreshold, tuning.minFrontfaceDistance, tuning.spatialFilterStrength, tuning.emissionScale,
        tuning.clipmapBlendCells, tuning.farViewBias, tuning.recurrentSaturation, tuning.surfaceGather}; // Code Modification - Probe Distant Sampling
    for (float value : tuningValues)
        if (!std::isfinite(value)) { error = "Tuning values must be finite"; return false; }
    for (uint32_t i = 0; i < lighting.lightCount; ++i)
    {
        const Light& light = lighting.lights[i];
        if (light.type > 2 || !IsFinite(Vec3(light.position[0], light.position[1], light.position[2])) ||
            !IsFinite(Vec3(light.direction[0], light.direction[1], light.direction[2])) ||
            !IsFinite(Vec3(light.color[0], light.color[1], light.color[2])) ||
            !std::isfinite(light.range) || !std::isfinite(light.intensity) ||
            !std::isfinite(light.cosInner) || !std::isfinite(light.cosOuter) ||
            !std::isfinite(light.attenuationBulbSize)) // Code Modification - Probe Light Attenuation
        { error = "Light entries require finite values and type 0, 1, or 2"; return false; }
    }
    if (scene.instanceCount && (!scene.tlas || !scene.instances || !scene.blas || !scene.triangles || !scene.attributes || !scene.materials || !scene.tlasCount))
    { error = "The scene snapshot is missing required geometry views"; return false; }
    if (!m->Poll(error)) return false;
    if (m->haveLightingRevision)
    {
        // Code Modification - Surface Radiosity History: Discard cached lighting after a discontinuous light change.
        if (m->lightingRevision != lighting.revision)
        {
            m->field.InvalidateLighting();
            m->resetSurfaceHistory = true;
            m->screenProbeHistoryValid = false; // Code Modification - Screen Probe Filtering: Accumulated probes refer to the old lighting.
        }
        // End of Code Modification - Surface Radiosity History
        else if (m->lightingRefreshRevision != lighting.refreshRevision) m->field.MarkLightingDirty();
    }
    m->lightingRevision = lighting.revision; m->lightingRefreshRevision = lighting.refreshRevision;
    m->haveLightingRevision = true;
    m->field.SetRelocationSteps(view.probeRelocation ? 4u : 1u); // Code Modification - Probe GI Relocation: A few moves let a probe converge.
    m->field.SetClassification(view.probeClassification); // Code Modification - Probe GI Classification
    if (!m->field.BeginFrame(view.cameraPosition, frame, &error)) return false;
    // Code Modification - Probe GI Direct Gather Output: Without a host target (r_GIGatherSkipFullResCopy 0) this is the original resize.
    m->wroteGatherOutputTexture = false;
    const bool useGatherOutputTexture = view.gatherOutputTexture && m->PrepareGatherOutput(view.gatherOutputTexture, view.width, view.height);
    if (!view.gatherOutputTexture && m->gatherOutputTexture)
    {
        m->gatherOutputTexture.Reset();
        m->gatherOutputUAV.Reset();
    }
    if (!useGatherOutputTexture && !m->Resize(view.width, view.height, error)) return false;
    // End of Code Modification - Probe GI Direct Gather Output
    // Code Modification - Probe Surface Gather: Skip all supplemental work while tracing is unavailable.
    const bool useSurfaceGather = m->tuning.surfaceGather > 0.0f && scene.allowTraceUpdates && scene.instanceCount != 0;
    // Code Modification - Screen-Space Probe Gather: Do not mix already accumulated samples from different tracing methods.
    const bool useScreenProbeGather = useSurfaceGather && view.screenProbeGather;
    const bool useScreenTraces = useScreenProbeGather && view.surfaceScreenTraces;
    const bool useAdaptiveProbes = useScreenProbeGather && view.adaptiveScreenProbes; // Code Modification - Adaptive Screen Probes
    // Code Modification - Screen Probe Full Resolution Gather: Twice the tile size at full resolution keeps the probe density.
    // Code Modification - Frame Cost Reduction: 24 pixel tiles (r_GIScreenProbeTileScale) are a further step of the large layout.
    const bool screenProbeHugeTiles = useScreenProbeGather && view.screenProbeTilePixels == 24u;
    const bool screenProbeLargeTiles = useScreenProbeGather && (view.screenProbeTilePixels == 12u || screenProbeHugeTiles);
    const uint32_t tilePixels = useScreenProbeGather ? (screenProbeHugeTiles ? 24u : screenProbeLargeTiles ? 12u : 6u) : 8u; // Keep the compute dispatch and receiver layout aligned.
    // End of Code Modification - Frame Cost Reduction
    // End of Code Modification - Screen Probe Full Resolution Gather
    if (m->lastSurfaceScreenTraces != useScreenTraces || m->lastScreenProbeGather != useScreenProbeGather)
    {
        m->resetSurfaceHistory = true;
        m->lastSurfaceScreenTraces = useScreenTraces;
        m->lastScreenProbeGather = useScreenProbeGather;
    }
    // Code Modification - Probe GI Surface Stability: A new anchor layout or spacing starts from an empty history.
    const uint32_t surfaceAnchorMode = view.surfaceAnchorMode != 0 ? 1u : 0u;
    const float surfaceAnchorSpacing = Clamp(view.surfaceAnchorSpacing, 0.06f, 1.0f);
    if (m->lastSurfaceAnchorMode != surfaceAnchorMode || (surfaceAnchorMode && m->lastSurfaceAnchorSpacing != surfaceAnchorSpacing))
    {
        m->resetSurfaceHistory = true;
        m->lastSurfaceAnchorMode = surfaceAnchorMode;
        m->lastSurfaceAnchorSpacing = surfaceAnchorSpacing;
    }
    // End of Code Modification - Probe GI Surface Stability
    // End of Code Modification - Screen-Space Probe Gather
    if (useSurfaceGather && !m->ResizeSurfaceSamples((view.width + tilePixels - 1) / tilePixels,
        ((view.height + tilePixels - 1) / tilePixels) * (useAdaptiveProbes ? 2 : 1), error, useScreenTraces, surfaceAnchorMode != 0)) // Code Modification - Adaptive Screen Probes
        return false;
    // End of Code Modification - Probe Surface Gather
    // Code Modification - Screen Probe Filtering: Allocate the screen history only while the temporal stage is selected.
    const uint32_t screenProbeFiltering = useScreenProbeGather ? std::min(view.screenProbeFiltering, 2u) : 0u;
    if (screenProbeFiltering >= 2u)
    {
        if (!m->PrepareScreenProbeHistory(error))
            return false;
    }
    else if (m->screenProbeHistory[0].texture)
        m->ReleaseScreenProbeHistory();
    // End of Code Modification - Screen Probe Filtering
    // Code Modification - Screen Probe A-Trous Filter: Runs on the accumulated probes, so it needs the temporal stage.
    const bool screenProbeAtrous = view.screenProbeAtrous && screenProbeFiltering >= 2u && useSurfaceGather;
    if (screenProbeAtrous)
    {
        if (!m->PrepareScreenProbeAtrous(error))
            return false;
    }
    else if (m->screenProbeAtrous.texture)
        m->screenProbeAtrous = {};
    // End of Code Modification - Screen Probe A-Trous Filter
    // Code Modification - Gather Profile Bound: The thin profile search only runs with the wide upsample (bit 64).
    const bool gatherProfileBound = view.gatherProfileBound && view.surfaceWideUpsample && useSurfaceGather;
    if (gatherProfileBound)
    {
        if (!m->PrepareProfileBound(error))
            return false;
    }
    else if (m->profileBound.texture)
        m->profileBound = {};
    // End of Code Modification - Gather Profile Bound
    // Code Modification - Surface Radiosity Debug: Resource failure here leaves the lighting output usable.
    m->surfaceDebugReady = false;
    if (!view.debugSurfaceAnchors)
        m->surfaceDebugSamples = {};
    else if (useSurfaceGather && !m->surfaceDebugSamples.resource)
    {
        D3D11_BUFFER_DESC claimsDesc = {};
        m->surfaceClaims.resource->GetDesc(&claimsDesc);
        std::string debugError;
        Buffer samples;
        if (MakeClearableBuffer(m->device.Get(), claimsDesc.ByteWidth / sizeof(uint32_t), 8 * sizeof(float), samples, debugError))
            m->surfaceDebugSamples = std::move(samples);
    }
    const bool writeSurfaceDebug = useSurfaceGather && view.debugSurfaceAnchors && m->surfaceDebugSamples.uav;
#if defined(CRY_RENDERER_DIRECT3D) && CRY_RENDERER_DIRECT3D == 120
    // Code Modification - Probe GI DX12: Prepare the disabled overlay binding before advancing either history.
    if (useSurfaceGather && !writeSurfaceDebug && !m->inactiveDebugTarget.uav)
    {
        Buffer inactive;
        if (!MakeBuffer(m->device.Get(), 1, 8 * sizeof(float), true, inactive, error))
            return false;
        m->inactiveDebugTarget = std::move(inactive);
    }
    // End of Code Modification - Probe GI DX12
#endif
    // End of Code Modification - Surface Radiosity Debug
    Impl::Pending* readback = nullptr;
    for (Impl::Pending& pending : m->pending) if (!pending.active) { readback = &pending; break; }
    std::vector<UpdateToken> tokens;
    const Snapshot& snapshot = m->field.Current();
    // Code Modification - Probe Demand Debug: Keep debug activation independent of the field layout and history.
    const Config& config = m->field.Settings();
    if (view.debugVisibleProbes && !m->markVisible && !m->InitializeVisibleMask(error)) return false;
    if (!config.sparseSlots && !view.debugVisibleProbes && config.visiblePriority == VisiblePriority::Disabled && m->markVisible) // Code Modification - Probe Sparse Allocation
        m->ReleaseVisibleMask();
    // End of Code Modification - Probe Demand Debug
    // Code Modification - Probe Surface Priority: Recentered slots cannot inherit marks from their old cells.
    // Code Modification - Probe GI BVH Continuity: Defer sparse allocations while no new probes can be traced.
    if (scene.allowTraceUpdates && !m->ReadVisibleMask(error)) return false;
    // Code Modification - Probe Sparse Allocation: Sparse readback has already translated demand to physical slots.
    if (!config.sparseSlots && m->markVisible) m->KeepVisibleCells(snapshot);
    const auto* visibleMask = config.sparseSlots || config.visiblePriority != VisiblePriority::Disabled ? GetVisibleProbeMask() : nullptr;
    // End of Code Modification - Probe Sparse Allocation
    // End of Code Modification - Probe Surface Priority
    // Code Modification - Probe Update Priority: Forward the current view without changing the trace budget.
    // Code Modification - Probe Surface Priority: Reuse the scheduling result instead of scanning the field again.
    UpdateSelectionStats selection;
    // Code Modification - Probe GI BVH Continuity: Keep existing irradiance without scheduling against an incomplete scene.
    if (scene.allowTraceUpdates && readback)
        tokens = m->field.BuildUpdateList(view.updateBudgetLimit, view.updateViewDirection, visibleMask, // Code Modification - Probe GI Performance: Per-frame limit.
            config.visiblePriority != VisiblePriority::Disabled ? &selection : nullptr); // Code Modification - Probe Demand Debug
    m->stats.visiblePrioritized = selection.visiblePrioritized;
    const bool needsVisibleMask = config.sparseSlots || view.debugVisibleProbes || config.visiblePriority == VisiblePriority::Continuous || selection.needsInitialMarks; // Code Modification - Probe Sparse Allocation
    // End of Code Modification - Probe Surface Priority
    const Tuning& t = m->tuning;
    Constants cb = {};
    cb.capacity = static_cast<uint32_t>(snapshot.probes.size()); cb.clipmaps = config.clipmapCount;
    cb.updates = static_cast<uint32_t>(tokens.size()); cb.frame = static_cast<uint32_t>(frame);
    cb.rays = config.rayResolution * config.rayResolution; cb.irradianceResolution = config.irradianceResolution;
    cb.occlusionResolution = config.occlusionResolution; cb.lights = lighting.lightCount;
    cb.traceDistance = config.maxRayDistance; cb.rayBias = std::max(t.rayBias, 1.0e-5f);
    cb.history = config.historyWeight; cb.feedback = Clamp(t.feedbackGain, 0, 0.99f);
    cb.normalBias = std::max(t.normalBias, 0.0f); cb.viewBias = std::max(t.viewBias, 0.0f);
    cb.visibilityFloor = Clamp(t.visibilityFloor, 0, 1); cb.minVariance = std::max(t.minVariance, 1.0e-8f);
    cb.radianceClamp = std::max(t.radianceClamp, 0.01f); cb.occlusionExponent = std::max(t.occlusionExponent, 1.0f);
    cb.backfaceThreshold = Clamp(t.backfaceThreshold, 0, 1); cb.minFrontDistance = std::max(t.minFrontfaceDistance, 0.0f);
    CopyVec(cb.camera, view.cameraPosition); cb.skyMissAllowed = scene.skyMissAllowed ? 1u : 0u;
    CopyVec(cb.skyUpper, lighting.skyUpper); CopyVec(cb.skyLower, lighting.skyLower);
    cb.width = view.width; cb.height = view.height;
    CopyVec(cb.coverageCenter, scene.coverageCenter); cb.coverageRadius = std::max(scene.coverageRadius, 0.0f);
    cb.tlasCount = scene.tlasCount; cb.instanceCount = scene.instanceCount;
    cb.coverageComplete = scene.coverageComplete ? 1u : 0u;
    // Code Modification - Probe GI Live Sky: Only enable sampling when the cube has an SRV.
    cb.liveSkyScale = scene.skyEnvironment ? std::max(scene.skyEnvironmentScale, 0.0f) : 0.0f;
    cb.materialTextureSize = scene.materialAtlas ? scene.materialTextureSize : 0;
    cb.preExposure = view.preExposure; cb.applyAlbedo = view.applyAlbedo ? 1u : 0u;
    // Code Modification - Probe Local Lighting History: The optional single-layer filter is unavailable in split mode.
    // Code Modification - Probe Local Lighting Groups: A zero epoch also disables the associated shader reads.
    cb.localEpochs[0] = config.localHistoryGroups > 0 ? lighting.localEpochs[0] : 0;
    cb.localEpochs[1] = config.localHistoryGroups > 1 ? lighting.localEpochs[1] : 0;
    cb.clipmapBlendCells = Clamp(t.clipmapBlendCells, 1.0f, 4.0f); // Code Modification - Probe Cascade Transition
    cb.distanceBlend = t.distanceBlend ? 1u : 0u; // Code Modification - Probe Distance Transition
    cb.filterMatchedVisibility = t.filterMatchedVisibility; // Code Modification - Probe Visibility Outliers
    cb.recurrentSaturation = Clamp(t.recurrentSaturation, 0.0f, 1.0f); // Code Modification - Probe Bounce Chroma
    cb.surfaceGather = useSurfaceGather ? Clamp(t.surfaceGather, 0.0f, 1.0f) : 0.0f; // Code Modification - Probe Surface Gather
    cb.surfaceFlags = (writeSurfaceDebug ? 1u : 0u) | (useScreenProbeGather ? 2u : 0u)
        | (scene.hitMaterialMaps ? 16u : 0u) // Code Modification - Probe GI Emission Maps: Sample emittance maps only when the table is bound.
        | (useAdaptiveProbes ? 4u : 0u); // Code Modification - Adaptive Screen Probes
    // Code Modification - Surface Grazing Coverage: Only the projected grid is continuous enough to skip the density fade.
    if (view.surfaceGrazingCoverage && view.surfaceAnchorMode != 0u && useSurfaceGather)
        cb.surfaceFlags |= 32u;
    // End of Code Modification - Surface Grazing Coverage
    // Code Modification - Screen Probe Directional Lighting: Directional reuse needs per-probe traces (Screen Probe Gather filtering 1 or 2).
    // Code Modification - Screen Probe Debug Views: The ray statistics views reuse the direction image, so directional lighting
    // is off while they are shown.
    const uint32_t screenProbeDebugView = useScreenProbeGather && useSurfaceGather ? std::min(view.screenProbeDebugView, 9u) : 0u;
    const bool screenProbeDebugRayStats = screenProbeDebugView == 5u || screenProbeDebugView == 6u || screenProbeDebugView == 9u;
    if (view.screenProbeDirectional && useScreenProbeGather && screenProbeFiltering != 0u && useSurfaceGather && !screenProbeDebugRayStats)
        cb.surfaceFlags |= 128u;
    // End of Code Modification - Screen Probe Debug Views
    // End of Code Modification - Screen Probe Directional Lighting
    // Code Modification - Screen Probe Jitter: Bit 14 lies above the ray-count field in bits 8 to 13.
    if (view.screenProbeJitter && useScreenProbeGather && screenProbeFiltering >= 2u && useSurfaceGather)
        cb.surfaceFlags |= 16384u;
    // End of Code Modification - Screen Probe Jitter
    // Code Modification - Screen Probe History Support: Bit 15; read only by the screen probe temporal pass.
    if (view.screenProbeHistorySupport && useScreenProbeGather && screenProbeFiltering >= 2u && useSurfaceGather)
        cb.surfaceFlags |= 32768u;
    // End of Code Modification - Screen Probe History Support
    // Code Modification - Screen Probe Long History: Bit 17; read only by the screen probe temporal pass.
    const bool screenProbeLongHistory = view.screenProbeLongHistory && useScreenProbeGather && screenProbeFiltering >= 2u && useSurfaceGather;
    if (screenProbeLongHistory)
        cb.surfaceFlags |= 131072u;
    // End of Code Modification - Screen Probe Long History
    // Code Modification - Screen Probe Sky: Bit 18; only the surface traces of Screen Probe Gather read it, so the world probe
    // field keeps its own rule for misses (e_ti_ProbeGI_AllowSkyMiss).
    if (view.screenProbeOwnsSky && useScreenProbeGather && useSurfaceGather)
        cb.surfaceFlags |= 262144u;
    // End of Code Modification - Screen Probe Sky
    // Code Modification - Screen Probe Light Sampling: Bit 19; only the surface traces of Screen Probe Gather read it.
    if (view.screenProbeLightSampling && useScreenProbeGather && useSurfaceGather)
        cb.surfaceFlags |= 524288u;
    // Code Modification - Screen Probe Debug Views: Bits 20 to 23.
    cb.surfaceFlags |= screenProbeDebugView << 20u;
    // End of Code Modification - Screen Probe Debug Views
    // Code Modification - Screen Probe Near Field: Bit 24; only the surface traces of Screen Probe Gather read it.
    if (view.screenProbeNearField && useScreenProbeGather && useSurfaceGather)
        cb.surfaceFlags |= 16777216u;
    // End of Code Modification - Screen Probe Near Field
    // Code Modification - Screen Probe Checkerboard: Bit 25; skipped probes need the spatial fill and the temporal history (filtering 2).
    if (view.screenProbeCheckerboard && useScreenProbeGather && screenProbeFiltering >= 2u && useSurfaceGather)
        cb.surfaceFlags |= 33554432u;
    // End of Code Modification - Screen Probe Checkerboard
    // Code Modification - Screen Probe Full Resolution Gather: Bit 26 tells the shaders the screen probe tile is 12 pixels.
    if (screenProbeLargeTiles)
        cb.surfaceFlags |= 67108864u;
    // Code Modification - Frame Cost Reduction: Bit 28 doubles the 12 pixel tile to 24.
    if (screenProbeHugeTiles)
        cb.surfaceFlags |= 268435456u;
    // End of Code Modification - Frame Cost Reduction
    // End of Code Modification - Screen Probe Full Resolution Gather
    // End of Code Modification - Screen Probe Light Sampling
    // Code Modification - Surface Guide Stratification: Bit 16; only changes rays that guiding already steers. Surface Radiosity only:
    // it lowered noise in both test scenes there, while Screen Probe Gather fresh probes showed a worse kitchen tail (p99 1.70 -> 2.31).
    if (view.surfaceGuideStratification && view.surfaceRayGuiding > 0.0f && useSurfaceGather && !useScreenProbeGather)
        cb.surfaceFlags |= 65536u;
    // End of Code Modification - Surface Guide Stratification
    // Code Modification - Surface Wide Upsample: The wider search only changes pixels the nearest four tiles leave uncovered.
    if (view.surfaceWideUpsample && useSurfaceGather)
        cb.surfaceFlags |= 64u;
    // End of Code Modification - Surface Wide Upsample
    // Code Modification - Frame Cost Reduction: Bit 27; the gather samples the world field only where it still has weight.
    if (view.gatherSkipCoveredField && useSurfaceGather)
        cb.surfaceFlags |= 134217728u;
    // End of Code Modification - Frame Cost Reduction
    // Code Modification - Gather Profile Bound: Bit 29; the gather reads the per-tile bound before the thin profile search.
    if (gatherProfileBound)
        cb.surfaceFlags |= 536870912u;
    // End of Code Modification - Gather Profile Bound
    // Code Modification - Probe Bounce Coverage: The demand pass reads only this frame's completed traces.
    if (view.bounceCoverage && useSurfaceGather)
        cb.surfaceFlags |= 8u;
    // End of Code Modification - Probe Bounce Coverage
    // Code Modification - Surface Ray Budget: Encode the additional rays above the legacy eight in the free upper bits.
    cb.surfaceFlags |= (std::min(64u, std::max(8u, view.surfaceRays)) - 8u) << 8u;
    // End of Code Modification - Surface Ray Budget
    cb.publicationFadeFrames = std::min(t.publicationFadeFrames, 16u); // Code Modification - Probe Publication Fade
    // Code Modification - Probe GI Surface Stability: Values outside the supported ranges fall back to the original path.
    cb.surfaceAnchorMode = useSurfaceGather ? surfaceAnchorMode : 0u;
    cb.surfaceAnchorSpacing = surfaceAnchorSpacing;
    cb.surfaceHistoryFrames = view.surfaceHistoryFrames >= 5u ? std::min(view.surfaceHistoryFrames, 31u) : 0u;
    cb.surfaceFireflyRatio = std::isfinite(view.surfaceFireflyRatio) ? std::max(view.surfaceFireflyRatio, 0.0f) : 0.0f;
    cb.feedbackCoverage = t.feedbackCoverage != 0 ? 1u : 0u;
    // End of Code Modification - Probe GI Surface Stability
    // Code Modification - Screen Probe Filtering: History from the previous camera is valid only after a completed temporal pass.
    cb.screenProbeFiltering = screenProbeFiltering;
    cb.screenProbeTemporalFrames = Clamp(view.screenProbeTemporalFrames, 1.0f, screenProbeLongHistory ? 96.0f : 64.0f); // Code Modification - Screen Probe Long History
    cb.screenProbeHistoryValid = screenProbeFiltering >= 2u && m->screenProbeHistoryValid ? 1u : 0u;
    std::copy(m->previousWorldToClip, m->previousWorldToClip + 16, cb.previousWorldToClip);
    // End of Code Modification - Screen Probe Filtering
    cb.surfaceRayGuiding = std::isfinite(view.surfaceRayGuiding) ? Clamp(view.surfaceRayGuiding, 0.0f, 0.9f) : 0.0f; // Code Modification - Surface Ray Guiding
    cb.surfaceSpatialFilter = std::isfinite(view.surfaceSpatialFilter) ? Clamp(view.surfaceSpatialFilter, 0.0f, 2.0f) : 0.0f; // Code Modification - Surface Spatial Filter
    cb.farViewBias = Clamp(t.farViewBias, 0.0f, 0.8f); // Code Modification - Probe Distant Sampling
    cb.filterStrength = config.localHistoryGroups ? 0.0f : Clamp(t.spatialFilterStrength, 0, 1);
    // End of Code Modification - Probe Local Lighting Groups
    cb.emissionScale = std::max(t.emissionScale, 0.0f);
    // End of Code Modification - Probe Local Lighting History
    // Code Modification - Probe Surface Placement: Project with the same camera that populated the G-buffer.
    cb.surfacePlacement = (view.surfacePlacement ? 1u : 0u) | (view.probeRelocation ? 2u : 0u)
        | (view.probeClassification ? 4u : 0u) // Code Modification - Probe GI Relocation: bit 1; Probe GI Classification: bit 2.
        | (view.smoothProbeWeights ? 8u : 0u) // Code Modification - Probe GI Smooth Weights: bit 3.
        | (view.probeFireflyClamp ? 16u : 0u); // Code Modification - Probe GI Firefly Clamp: bit 4.
    std::copy(view.worldToClip, view.worldToClip + 16, cb.worldToClip);
    std::copy(view.worldToClip, view.worldToClip + 16, m->previousWorldToClip); // Code Modification - Screen Probe Filtering: The next frame reprojects against this camera.
    // End of Code Modification - Probe Surface Placement
    SavedState saved(m->context.Get());
    ID3D11DeviceContext* context = m->context.Get();
    // Code Modification - Probe GI Pass Timing: With -gipasslog, timestamp queries on this same context bracket each pass (the
    // engine profiler sections are recorded on another command list under D3D12 and do not). Nothing is created without the flag.
    const bool passTiming = view.passTiming && m->passTimer.Begin(m->device.Get(), context, "Probe GI");
    const auto passMark = [&](const char* name) { if (passTiming) m->passTimer.Mark(context, name); };
    // End of Code Modification - Probe GI Pass Timing
    Upload(context, m->probes.resource.Get(), snapshot.probes.data(), snapshot.probes.size() * sizeof(ProbeDesc));
    // Code Modification - Probe Layout Upload: Probe flags can change without changing the clipmap lookup tables.
    if (m->uploadedLayoutRevision != snapshot.layoutRevision)
    {
        Upload(context, m->clipmaps.resource.Get(), snapshot.clipmaps.data(), snapshot.clipmaps.size() * sizeof(ClipmapDesc));
        Upload(context, m->indirection.resource.Get(), snapshot.indirection.data(), snapshot.indirection.size() * sizeof(uint32_t));
        m->uploadedLayoutRevision = snapshot.layoutRevision;
    }
    // End of Code Modification - Probe Layout Upload
    Upload(context, m->lights.resource.Get(), lighting.lights, lighting.lightCount * sizeof(Light));
    // Code Modification - Probe GI DX12: A constant-buffer allocation is rounded up to 256 bytes on this backend.
#if defined(CRY_RENDERER_DIRECT3D) && CRY_RENDERER_DIRECT3D == 120
    std::array<uint8_t, (sizeof(Constants) + 255) & ~size_t(255)> padded = {};
    std::memcpy(padded.data(), &cb, sizeof(cb));
    context->UpdateSubresource(m->constants.Get(), 0, nullptr, padded.data(), sizeof(padded), sizeof(padded));
#else
    context->UpdateSubresource(m->constants.Get(), 0, nullptr, &cb, 0, 0);
#endif
    // End of Code Modification - Probe GI DX12
    if (!tokens.empty())
    {
        std::vector<uint32_t> indices; indices.reserve(tokens.size());
        // Code Modification - Probe Surface Priority: Report how many selected probes hit the prior mask.
        for (const UpdateToken& token : tokens)
        {
            indices.push_back(token.probe);
            if (visibleMask && ((*visibleMask)[token.probe / 32u] & (1u << (token.probe % 32u))))
                ++m->stats.visibleScheduled;
        }
        // End of Code Modification - Probe Surface Priority
        Cache& previous = m->cache[m->readCache]; Cache& next = m->cache[1 - m->readCache];
        // Code Modification - Probe GI Cache Synchronization: Only the last published batch differs between the two caches.
        if (!m->lastCacheUpdates.empty())
        {
            Upload(context, m->updates.resource.Get(), m->lastCacheUpdates.data(), m->lastCacheUpdates.size() * sizeof(uint32_t));
            m->Bind(scene, view, previous);
            ID3D11UnorderedAccessView* targets[] = {
                next.irradiance.uav.Get(), next.moments.uav.Get(), next.metadata.uav.Get()
            };
            context->CSSetUnorderedAccessViews(0, 3, targets, nullptr);
            context->CSSetShader(m->syncCache.Get(), nullptr, 0);
            context->Dispatch(static_cast<UINT>(m->lastCacheUpdates.size()), 1, 1);
            passMark("PGI_SYNC"); // Code Modification - Probe GI Pass Timing
            SavedState::ClearCompute(context);
        }
        Upload(context, m->updates.resource.Get(), indices.data(), indices.size() * sizeof(uint32_t));
        // End of Code Modification - Probe GI Cache Synchronization
        m->Bind(scene, view, previous);
        // The trace result SRV and UAV refer to one resource; unbind the SRV.
        ID3D11ShaderResourceView* noRaySRV = nullptr; context->CSSetShaderResources(8, 1, &noRaySRV);
        ID3D11UnorderedAccessView* traceUAV = m->rays.uav.Get();
        context->CSSetUnorderedAccessViews(0, 1, &traceUAV, nullptr);
        // Code Modification - Probe GI Wide BVH
        // Code Modification - Field Trace Ray Groups: One group of 64 threads per 64 rays of a probe, one ray per thread. The original
        // dispatch has one group per probe whose threads trace up to three rays in a row (144 rays = 64 + 64 + 16).
        ID3D11ComputeShader* rayGroupsShader = view.fieldTraceRayGroups ? m->PrepareTraceRayGroups() : nullptr;
        if (rayGroupsShader)
        {
            context->CSSetShader(m->SelectTraceShader(scene, m->traceRayGroupsWide, "TraceProbesRayGroupsCS", rayGroupsShader), nullptr, 0);
            context->Dispatch(cb.updates, (cb.rays + 63u) / 64u, 1); passMark("PGI_FIELD_TRACE"); // Code Modification - Probe GI Pass Timing
        }
        else
        {
        context->CSSetShader(m->SelectTraceShader(scene, m->traceWide, "TraceProbesCS", m->trace.Get()), nullptr, 0);
        context->Dispatch(cb.updates, 1, 1); passMark("PGI_FIELD_TRACE"); // Code Modification - Probe GI Pass Timing
        }
        // End of Code Modification - Field Trace Ray Groups
        m->ClearWideNodeConstants();
        // End of Code Modification - Probe GI Wide BVH
        SavedState::ClearCompute(context); m->Bind(scene, view, previous);
        ID3D11UnorderedAccessView* integration[4] = {next.irradiance.uav.Get(), next.moments.uav.Get(), next.metadata.uav.Get(), m->completion.uav.Get()};
        context->CSSetUnorderedAccessViews(0, 4, integration, nullptr);
        context->CSSetShader(m->integrate.Get(), nullptr, 0); context->Dispatch(cb.updates, 1, 1); passMark("PGI_FIELD_INTEGRATE"); // Code Modification - Probe GI Pass Timing
        SavedState::ClearCompute(context);
        if (cb.filterStrength > 0)
        {
            context->CopyResource(m->filteredIrradiance.resource.Get(), next.irradiance.resource.Get());
            m->Bind(scene, view, next);
            ID3D11UnorderedAccessView* target = m->filteredIrradiance.uav.Get();
            context->CSSetUnorderedAccessViews(0, 1, &target, nullptr);
            context->CSSetShader(m->filter.Get(), nullptr, 0); context->Dispatch(cb.updates, 1, 1); passMark("PGI_FIELD_FILTER"); // Code Modification - Probe GI Pass Timing
            SavedState::ClearCompute(context);
            std::swap(next.irradiance, m->filteredIrradiance);
        }
        context->CopyResource(readback->staging.Get(), m->completion.resource.Get());
        context->End(readback->ready.Get()); readback->tokens = std::move(tokens); readback->active = true;
        m->readCache = 1 - m->readCache;
        m->lastCacheUpdates = std::move(indices); // Code Modification - Probe GI Cache Synchronization
    }
    m->Bind(scene, view, m->cache[m->readCache]);
    // Code Modification - Probe Surface Gather: Trace at the visible anchors and bind the result only for diffuse resolve.
    if (useSurfaceGather)
    {
        // Code Modification - Surface Radiosity History: Keep unvisited entries available during camera movement.
        Buffer& source = m->surfaceHistory[m->readSurfaceHistory];
        Buffer& target = m->surfaceHistory[1 - m->readSurfaceHistory];
        const UINT zero[4] = {};
        if (m->resetSurfaceHistory)
        {
            context->ClearUnorderedAccessViewUint(source.clearUAV.Get(), zero);
            m->resetSurfaceHistory = false;
        }
        context->CopyResource(target.resource.Get(), source.resource.Get());
        context->ClearUnorderedAccessViewUint(m->surfaceClaims.clearUAV.Get(), zero);
        ID3D11ShaderResourceView* previous = source.srv.Get();
        context->CSSetShaderResources(9, 1, &previous);
        // Code Modification - Surface Radiosity Debug: Publish only this dispatch's populated anchors.
        ID3D11UnorderedAccessView* debugSamples = writeSurfaceDebug ? m->surfaceDebugSamples.uav.Get() : nullptr;
        if (debugSamples)
            context->ClearUnorderedAccessViewUint(m->surfaceDebugSamples.clearUAV.Get(), zero);
#if defined(CRY_RENDERER_DIRECT3D) && CRY_RENDERER_DIRECT3D == 120
        // Code Modification - Probe GI DX12: Preserve the UAV slot when the debug overlay is disabled.
        else
            debugSamples = m->inactiveDebugTarget.uav.Get();
        // End of Code Modification - Probe GI DX12
#endif
        // Code Modification - Screen Probe Directional Lighting: u5 receives the probe luminance direction.
        ID3D11UnorderedAccessView* targets[] = {nullptr, m->surfaceSamplesUAV.Get(), target.uav.Get(), m->surfaceClaims.uav.Get(), debugSamples,
            m->surfaceDirectionUAV.Get()};
        context->CSSetUnorderedAccessViews(0, 6, targets, nullptr);
        // End of Code Modification - Screen Probe Directional Lighting
        m->surfaceDebugReady = writeSurfaceDebug;
        // End of Code Modification - Surface Radiosity Debug
        m->readSurfaceHistory = 1 - m->readSurfaceHistory;
        // End of Code Modification - Surface Radiosity History
        // Code Modification - Probe GI Wide BVH: The wide variant when r_GIProbeWideBvh selects it.
        context->CSSetShader(useScreenTraces
            ? m->SelectTraceShader(scene, m->traceScreenSurfacesWide, "TraceScreenProbeSurfacesCS", m->traceScreenSurfaces.Get())
            : m->SelectTraceShader(scene, m->traceSurfacesWide, "TraceProbeSurfacesCS", m->traceSurfaces.Get()), nullptr, 0); // Code Modification - Screen-Space Probe Gather
        // End of Code Modification - Probe GI Wide BVH
        context->Dispatch((m->surfaceWidth + 7) / 8, (m->surfaceHeight + 7) / 8, 1);
        passMark("PGI_SURFACE_TRACE"); // Code Modification - Probe GI Pass Timing
        m->ClearWideNodeConstants(); // Code Modification - Probe GI Wide BVH
        SavedState::ClearCompute(context);
        m->Bind(scene, view, m->cache[m->readCache]);
        // Code Modification - Surface Radiosity Filter: Reconstruct across continuous surfaces only.
        ID3D11ShaderResourceView* surfaceSRV = m->surfaceSamplesSRV.Get();
        context->CSSetShaderResources(9, 1, &surfaceSRV);
        ID3D11UnorderedAccessView* filtered = m->filteredSurfaceSamplesUAV.Get();
        context->CSSetUnorderedAccessViews(1, 1, &filtered, nullptr);
        // Code Modification - Screen Probe Directional Lighting: Filter the direction with the radiance weights.
        ID3D11ShaderResourceView* rawDirection = m->surfaceDirectionSRV.Get();
        context->CSSetShaderResources(15, 1, &rawDirection);
        ID3D11UnorderedAccessView* filteredDirection = m->filteredSurfaceDirectionUAV.Get();
        context->CSSetUnorderedAccessViews(4, 1, &filteredDirection, nullptr);
        // End of Code Modification - Screen Probe Directional Lighting
        context->CSSetShader(m->filterSurfaceSamples.Get(), nullptr, 0);
        context->Dispatch((m->surfaceWidth + 7) / 8, (m->surfaceHeight + 7) / 8, 1);
        passMark("PGI_SURFACE_FILTER"); // Code Modification - Probe GI Pass Timing
        SavedState::ClearCompute(context);
        m->Bind(scene, view, m->cache[m->readCache]);
        ID3D11ShaderResourceView* filteredSRV = m->filteredSurfaceSamplesSRV.Get();
        context->CSSetShaderResources(9, 1, &filteredSRV);
        ID3D11ShaderResourceView* finalDirection = m->filteredSurfaceDirectionSRV.Get(); // Code Modification - Screen Probe Directional Lighting
        context->CSSetShaderResources(15, 1, &finalDirection); // Code Modification - Screen Probe Directional Lighting
        // End of Code Modification - Surface Radiosity Filter
        // Code Modification - Screen Probe Filtering: Reproject and accumulate the filtered probes before the per-pixel gather.
        if (screenProbeFiltering >= 2u)
        {
            const uint32_t read = m->readScreenProbeHistory, write = 1u - read;
            ID3D11ShaderResourceView* history[] = {m->screenProbeHistory[read].srv.Get(), m->screenProbeGeometry[read].srv.Get()};
            context->CSSetShaderResources(13, 2, history);
            ID3D11UnorderedAccessView* outputs[] = {m->screenProbeHistory[write].uav.Get(), m->screenProbeGeometry[write].uav.Get()};
            context->CSSetUnorderedAccessViews(2, 2, outputs, nullptr);
            // Code Modification - Screen Probe Directional Lighting: Accumulate the direction with the same reprojection weights.
            ID3D11ShaderResourceView* directionInputs[] = {m->filteredSurfaceDirectionSRV.Get(), m->screenProbeDirectionHistory[read].srv.Get()};
            context->CSSetShaderResources(15, 2, directionInputs);
            ID3D11UnorderedAccessView* directionOutput = m->screenProbeDirectionHistory[write].uav.Get();
            context->CSSetUnorderedAccessViews(5, 1, &directionOutput, nullptr);
            // End of Code Modification - Screen Probe Directional Lighting
            context->CSSetShader(m->screenProbeTemporal.Get(), nullptr, 0);
            context->Dispatch((m->surfaceWidth + 7) / 8, (m->surfaceHeight + 7) / 8, 1);
            passMark("PGI_SCREEN_TEMPORAL"); // Code Modification - Probe GI Pass Timing
            SavedState::ClearCompute(context);
            m->Bind(scene, view, m->cache[m->readCache]);
            ID3D11ShaderResourceView* accumulated = m->screenProbeHistory[write].srv.Get();
            context->CSSetShaderResources(9, 1, &accumulated);
            ID3D11ShaderResourceView* accumulatedDirection = m->screenProbeDirectionHistory[write].srv.Get(); // Code Modification - Screen Probe Directional Lighting
            context->CSSetShaderResources(15, 1, &accumulatedDirection); // Code Modification - Screen Probe Directional Lighting
            m->readScreenProbeHistory = write;
            m->screenProbeHistoryValid = true;
            // Code Modification - Screen Probe A-Trous Filter: Filter a copy for the gather; the history itself stays unfiltered
            // so the filter never feeds back into the accumulation.
            if (screenProbeAtrous)
            {
                ID3D11UnorderedAccessView* firstOutput = m->filteredSurfaceSamplesUAV.Get();
                context->CSSetUnorderedAccessViews(1, 1, &firstOutput, nullptr);
                context->CSSetShader(m->screenProbeAtrousFirst.Get(), nullptr, 0);
                context->Dispatch((m->surfaceWidth + 7) / 8, (m->surfaceHeight + 7) / 8, 1);
                SavedState::ClearCompute(context);
                m->Bind(scene, view, m->cache[m->readCache]);
                ID3D11ShaderResourceView* firstResult = m->filteredSurfaceSamplesSRV.Get();
                context->CSSetShaderResources(9, 1, &firstResult);
                ID3D11UnorderedAccessView* secondOutput = m->screenProbeAtrous.uav.Get();
                context->CSSetUnorderedAccessViews(1, 1, &secondOutput, nullptr);
                context->CSSetShader(m->screenProbeAtrousSecond.Get(), nullptr, 0);
                context->Dispatch((m->surfaceWidth + 7) / 8, (m->surfaceHeight + 7) / 8, 1);
                SavedState::ClearCompute(context);
                m->Bind(scene, view, m->cache[m->readCache]);
                ID3D11ShaderResourceView* filtered = m->screenProbeAtrous.srv.Get();
                context->CSSetShaderResources(9, 1, &filtered);
                ID3D11ShaderResourceView* accumulatedDirection = m->screenProbeDirectionHistory[write].srv.Get(); // Code Modification - Screen Probe Directional Lighting
                context->CSSetShaderResources(15, 1, &accumulatedDirection); // Code Modification - Screen Probe Directional Lighting
            }
            // End of Code Modification - Screen Probe A-Trous Filter
        }
        // End of Code Modification - Screen Probe Filtering
    }
    // End of Code Modification - Probe Surface Gather
#if defined(CRY_RENDERER_DIRECT3D) && CRY_RENDERER_DIRECT3D == 120
    // Code Modification - Probe GI DX12: The field-only gather still declares a 2D surface input.
    if (!useSurfaceGather)
    {
        context->CSSetShaderResources(9, 1, &view.diffuseAlbedo);
        context->CSSetShaderResources(15, 1, &view.diffuseAlbedo); // Code Modification - Screen Probe Directional Lighting: Declared direction input.
    }
    // End of Code Modification - Probe GI DX12
#endif
    // Code Modification - Gather Profile Bound: Built from the probes now bound at slot 9 (the same input the gather reads), so
    // the bound covers exactly the radiances the thin profile search would average. t17 then feeds the gather.
    if (gatherProfileBound)
    {
        ID3D11UnorderedAccessView* boundOutput = m->profileBound.uav.Get();
        context->CSSetUnorderedAccessViews(6, 1, &boundOutput, nullptr);
        context->CSSetShader(m->profileBoundShader.Get(), nullptr, 0);
        context->Dispatch((m->surfaceWidth + 8) / 8, (m->surfaceHeight + 8) / 8, 1);
        passMark("PGI_PROFILE_BOUND"); // Code Modification - Probe GI Pass Timing
        ID3D11UnorderedAccessView* noOutput = nullptr;
        context->CSSetUnorderedAccessViews(6, 1, &noOutput, nullptr);
        ID3D11ShaderResourceView* bound = m->profileBound.srv.Get();
        context->CSSetShaderResources(17, 1, &bound);
    }
#if defined(CRY_RENDERER_DIRECT3D) && CRY_RENDERER_DIRECT3D == 120
    else // The gather declares t17; DX12 needs a valid descriptor there even though the off path never reads it.
        context->CSSetShaderResources(17, 1, &view.diffuseAlbedo);
#endif
    // End of Code Modification - Gather Profile Bound
    // Code Modification - Screen Probe Debug Views: Bind the stage under inspection instead of the final probes. The views
    // only change bindings; every pass still runs as in the normal path so the timings stay comparable.
    if (screenProbeDebugView != 0u && useSurfaceGather)
    {
        ID3D11ShaderResourceView* stage = nullptr;
        if (screenProbeDebugView == 2u || screenProbeDebugView == 8u)
            stage = m->surfaceSamplesSRV.Get();
        else if (screenProbeDebugView == 3u)
            stage = m->filteredSurfaceSamplesSRV.Get();
        else if ((screenProbeDebugView == 4u || screenProbeDebugView == 7u) && screenProbeFiltering >= 2u)
            stage = m->screenProbeHistory[m->readScreenProbeHistory].srv.Get();
        if (stage)
            context->CSSetShaderResources(9, 1, &stage);
        if (screenProbeDebugRayStats)
        {
            ID3D11ShaderResourceView* stats = m->surfaceDirectionSRV.Get();
            context->CSSetShaderResources(15, 1, &stats);
        }
    }
    // End of Code Modification - Screen Probe Debug Views
    ID3D11UnorderedAccessView* out = m->outputUAV.Get(); context->CSSetUnorderedAccessViews(0, 1, &out, nullptr);
    // Code Modification - Probe GI Direct Gather Output: Write the host target in place of the own output; the host then skips its copy.
    if (useGatherOutputTexture)
    {
        out = m->gatherOutputUAV.Get();
        context->CSSetUnorderedAccessViews(0, 1, &out, nullptr);
        m->wroteGatherOutputTexture = true;
    }
    // End of Code Modification - Probe GI Direct Gather Output
    context->CSSetShader(m->gather.Get(), nullptr, 0);
    context->Dispatch((view.width + 7) / 8, (view.height + 7) / 8, 1);
    passMark("PGI_GATHER"); // Code Modification - Probe GI Pass Timing
    SavedState::ClearCompute(context);
    // Code Modification - Probe Surface Priority: Submit the next mask only once staging has become available.
    // Code Modification - Probe GI BVH Continuity: Resume surface demand together with probe tracing.
    if (scene.allowTraceUpdates && needsVisibleMask && !m->visibleMaskPending)
    {
        m->Bind(scene, view, m->cache[m->readCache]);
        ID3D11UnorderedAccessView* marks = m->visibleMaskBuffer.uav.Get();
        const UINT zero[4] = {};
        context->ClearUnorderedAccessViewUint(m->visibleMaskBuffer.clearUAV.Get(), zero);
        context->CSSetUnorderedAccessViews(0, 1, &marks, nullptr);
        context->CSSetShader(m->markVisible.Get(), nullptr, 0);
        context->Dispatch((view.width + 63) / 64, (view.height + 63) / 64, 1);
        SavedState::ClearCompute(context);
        context->CopyResource(m->visibleMaskStaging.Get(), m->visibleMaskBuffer.resource.Get());
        m->pendingMaskLayout = snapshot.layoutRevision;
        // Code Modification - Probe Demand Retention: Record exactly the layout bound to the marker dispatch.
        std::copy(snapshot.clipmaps.begin(), snapshot.clipmaps.end(), m->pendingMaskClipmaps.begin());
        m->pendingMaskFrame = frame;
        m->visibleMaskPending = true;
        ++m->visibilityDispatches;
    }
    m->stats.visibilityDispatches = m->visibilityDispatches;
    // End of Code Modification - Probe Surface Priority
    // Code Modification - Probe GI Pass Timing
    if (passTiming)
    {
        passMark("PGI_MARK_VISIBLE");
        m->passTimer.End(context);
    }
    // End of Code Modification - Probe GI Pass Timing
    m->stats.scheduled = cb.updates; m->stats.primaryRays = uint64_t(cb.updates) * cb.rays;
    m->stats.field = m->field.GetStatistics();
    return true;
}

void Renderer::InvalidateLighting() { m->field.InvalidateLighting(); }
void Renderer::MarkLightingDirty() { m->field.MarkLightingDirty(); }
void Renderer::InvalidateGeometry(const Bounds& b, float distance) { m->field.InvalidateGeometry(b, distance); }
void Renderer::InvalidateAllGeometry() { m->field.InvalidateAllGeometry(); }
void Renderer::RefreshGeometry(const Bounds& changed, float influenceDistance)
{
    m->field.RefreshGeometry(changed, influenceDistance);
}
// Code Modification - Probe Surface Placement: Changing position policy invalidates the field without recompiling kernels.
void Renderer::ResetPlacement()
{
    m->field.Reset();
    m->haveLightingRevision = false;
}
// End of Code Modification - Probe Surface Placement
ID3D11ShaderResourceView* Renderer::GetOutputSRV() const { return m->outputSRV.Get(); }
ID3D11Texture2D* Renderer::GetOutputTexture() const { return m->output.Get(); }
bool Renderer::WroteGatherOutputTexture() const { return m->wroteGatherOutputTexture; } // Code Modification - Probe GI Direct Gather Output
// Code Modification - Surface Radiosity Debug: Avoid exposing anchors retained from a different view or disabled pass.
ID3D11Buffer* Renderer::GetSurfaceDebugSamples() const
{
    return m->surfaceDebugReady ? m->surfaceDebugSamples.resource.Get() : nullptr;
}
// End of Code Modification - Surface Radiosity Debug
const FrameStats& Renderer::GetFrameStats() const { return m->stats; }
const Config& Renderer::GetConfig() const { return m->field.Settings(); }
const Snapshot& Renderer::GetProbeSnapshot() const { return m->field.Current(); }
// Code Modification - Probe GI Sphere Debug
bool Renderer::GetProbeDebugInfo(uint32_t index, uint64_t& lastCompletion, uint8_t& backfaceRatio) const
{
    return m->field.GetProbeDebugInfo(index, lastCompletion, backfaceRatio);
}
// End of Code Modification - Probe GI Sphere Debug
// Code Modification - Probe Demand Debug: A recentered or expired mask cannot identify current probe slots.
const std::vector<uint32_t>* Renderer::GetVisibleProbeMask() const
{
    const auto& snapshot = m->field.Current();
    // Code Modification - Probe Sparse Allocation: Debug and scheduling consume physical slot masks.
    if (!m->markVisible || m->visibleMaskLayout != snapshot.layoutRevision || snapshot.frame - m->visibleMaskFrame > 8)
        return nullptr;
    return m->field.Settings().sparseSlots
        ? (m->sparseVisibleMask.empty() ? nullptr : &m->sparseVisibleMask)
        : &m->visibleMask;
    // End of Code Modification - Probe Sparse Allocation
}
// End of Code Modification - Probe Demand Debug
Tuning& Renderer::GetTuning() { return m->tuning; }

// Code Modification - Probe GI: Export the same buffers that feed the final gather.
FieldResources Renderer::GetFieldResources() const
{
    const auto& cache = m->cache[m->readCache];
    return {m->probes.resource.Get(), m->clipmaps.resource.Get(), m->indirection.resource.Get(),
        cache.irradiance.resource.Get(), cache.moments.resource.Get(), cache.metadata.resource.Get()};
}
// End of Code Modification - Probe GI

}}
