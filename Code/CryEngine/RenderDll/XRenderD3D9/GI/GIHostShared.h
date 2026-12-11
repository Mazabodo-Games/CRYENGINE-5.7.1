// Copyright 2026 Mazabodo. Custom addition to CRYENGINE 5.7.1, shared with the CRYENGINE community.
// Anyone interested is welcome to use and improve it.

// Code Modification - GI File Layout: Helpers shared by GI/ProbeGI.cpp and GI/SurfelGI.cpp. They were file-local to the single
// translation unit that included both GI hosts; now that each host is its own .cpp they live here, moved unchanged. They stay inline,
// so the function-local statics (the shader prewarm job tables) remain one instance shared by both files. Include after D3D_SVO.h.
#pragma once

#if CRY_PLATFORM_WINDOWS && (CRY_RENDERER_DIRECT3D == 110 || CRY_RENDERER_DIRECT3D == 120)

#include <atomic>
#include <chrono>
#include <functional>
#include <map>
#include <memory>
#include <string>
#include <thread>
#include <vector>

namespace ProbeGIHost
{
inline int Integer(const char* name, int fallback)
{
    ICVar* variable = gEnv->pConsole->GetCVar(name);
    return variable ? variable->GetIVal() : fallback;
}
inline float ReadFloatCVar(const char* name, float fallback)
{
    ICVar* variable = gEnv->pConsole->GetCVar(name);
    return variable ? variable->GetFVal() : fallback;
}
inline uint64 Hash(const void* data, size_t size, uint64 hash = 1469598103934665603ull)
{
    const unsigned char* bytes = static_cast<const unsigned char*>(data);
    for (size_t i = 0; i < size; ++i) { hash ^= bytes[i]; hash *= 1099511628211ull; }
    return hash;
}
inline ProbeGI::Vec3 Vector(const Vec3& value) { return {value.x, value.y, value.z}; }
// Code Modification - GI Shader Disk Cache: The compute backends stay free of the engine filesystem and console, so the host
// resolves the cache settings and hands them over before any of them compiles. With r_GI_ShaderDiskCache, r_GI_ShaderPrewarm
// and r_GI_AsyncModeSwitch all 0 nothing is configured and every backend takes its original compile-only path.
inline void UpdateShaderBytecodeCache()
{
    // Code Modification - GI Shader Compile Log
    static const bool logCompiles = gEnv->pSystem->GetICmdLine()->FindArg(eCLAT_Pre, "probegistabilitylog") != nullptr;
    if (logCompiles)
        ProbeGI::DX11::ShaderCompileLog() = [](const char* line) { CryLogAlways("%s", line); };
    // End of Code Modification - GI Shader Compile Log
    const bool disk = Integer("r_GI_ShaderDiskCache", 0) != 0;
    const bool shared = Integer("r_GI_ShaderPrewarm", 0) != 0 || Integer("r_GI_AsyncModeSwitch", 0) != 0;
    static bool configuredDisk = false, configuredShared = false;
    if (disk == configuredDisk && shared == configuredShared)
        return;
    std::wstring directory;
    std::wstring shippedDirectory; // Code Modification - GI Shader Shipped Cache
    if (disk)
    {
        CryPathString path;
        gEnv->pCryPak->AdjustFileName("%USER%/Shaders/Cache/GICompute", path, ICryPak::FLAGS_FOR_WRITING);
        // Code Modification - GI Shader Disk Cache Location: A second instance of the same project gets the user folder "user(N)",
        // so a cache under it was missed by the next session. Every instance shares the base user folder's cache; the cache files are
        // written under a temporary name and renamed, so concurrent writers never expose a partial file.
        std::string text = path.c_str(); // The fixed path string has no reverse search.
        const size_t shaders = text.rfind("Shaders");
        const size_t at = shaders != std::string::npos ? shaders : text.rfind("shaders");
        if (at != std::string::npos && at >= 2 && text[at - 2] == ')')
        {
            const size_t open = text.rfind('(', at - 2);
            const size_t start = text.find_last_of("\\/", at - 2);
            if (open != std::string::npos && (start == std::string::npos || open > start))
            {
                text.erase(open, at - 1 - open);
                path = text.c_str();
            }
        }
        // End of Code Modification - GI Shader Disk Cache Location
        wchar_t wide[MAX_PATH * 4];
        if (!path.empty() && gEnv->pCryPak->MakeDir(path.c_str()) &&
            MultiByteToWideChar(CP_UTF8, 0, path.c_str(), -1, wide, int(sizeof(wide) / sizeof(wide[0]))) > 0)
        {
            directory = wide;
            CryLogAlways("GI shader disk cache: %s", path.c_str());
        }
    }
    // Code Modification - GI Shader Shipped Cache: With the disk cache on, bytecode distributed with the engine is also read, so the
    // first switch on a new PC finds the shaders without compiling. The folder is filled by copying a user cache built with
    // r_GI_ShaderPrewarm 3; it is never written at runtime.
    if (disk)
    {
        CryPathString shipped;
        gEnv->pCryPak->AdjustFileName("%ENGINE%/Shaders/Cache/GICompute", shipped, ICryPak::FLAGS_FOR_WRITING);
        wchar_t wide[MAX_PATH * 4];
        if (!shipped.empty() && MultiByteToWideChar(CP_UTF8, 0, shipped.c_str(), -1, wide, int(sizeof(wide) / sizeof(wide[0]))) > 0 &&
            (GetFileAttributesW(wide) & FILE_ATTRIBUTE_DIRECTORY) && GetFileAttributesW(wide) != INVALID_FILE_ATTRIBUTES)
        {
            shippedDirectory = wide;
            CryLogAlways("GI shader shipped cache: %s", shipped.c_str());
        }
    }
    ProbeGI::DX11::ConfigureShaderBytecodeCache(directory, shared, shippedDirectory);
    // End of Code Modification - GI Shader Shipped Cache
    configuredDisk = disk;
    configuredShared = shared;
}
// End of Code Modification - GI Shader Disk Cache

// Code Modification - GI Shader Prewarm: The CryFX passes of the GI hosts (ProbeGIPrepare, ProbeGITemporal, ProbeGICompose) compiled
// synchronously the first time a mode used a new permutation, because the global compile mode reads 0 at runtime (older engine
// code sets it to 0 and restores it without synchronization). With r_GI_AsyncModeSwitch they always compile in the background:
// a pass whose shader is not ready does not run, and the frame keeps the previous GI output until it is.
struct SGIAsyncCryFXCompileScope
{
    int previous;
    bool forced;
    SGIAsyncCryFXCompileScope()
        : previous(CRenderer::CV_r_shadersasynccompiling)
        , forced(previous <= 0 && Integer("r_GI_AsyncModeSwitch", 0) != 0)
    {
        if (forced)
            CRenderer::CV_r_shadersasynccompiling = 2;
    }
    ~SGIAsyncCryFXCompileScope()
    {
        if (forced)
            CRenderer::CV_r_shadersasynccompiling = previous;
    }
};
// End of Code Modification - GI Shader Prewarm

// Code Modification - GI Shader Prewarm: The slow part of a GI mode switch was compiling its compute shaders on the render thread.
// A worker thread per backend compiles them into the shared bytecode cache instead: at level start with r_GI_ShaderPrewarm, or
// on the first switch with r_GI_AsyncModeSwitch, which keeps the frame running (without that GI) until the shaders are ready.
// D3DPreprocess and D3DCompile need no device and are safe on another thread; device objects are still created on the render
// thread. The worker runs below normal priority so the compile never starves the game or the rest of the PC.
enum EShaderPrewarmBackend { ShaderPrewarm_Probe, ShaderPrewarm_SplitCascades, ShaderPrewarm_Surfel,
    ShaderPrewarm_ProbeSurface, ShaderPrewarm_ProbeScreenTraces, // Code Modification - GI Shader Prewarm Sets
    ShaderPrewarm_Count };
struct SShaderPrewarmJob
{
    enum EState { NotStarted, Compiling, Ready, Failed };
    std::thread worker;
    std::atomic<int> state{NotStarted};
    volatile bool cancel = false;
    std::string error;          // Written by the worker before it publishes Ready or Failed.
    double seconds = 0.0;       // Same.
    bool reported = false;      // Render thread only.
    ~SShaderPrewarmJob()
    {
        // CSvoRenderer::Release joins the workers; never let a still joinable thread end the process here.
        if (worker.joinable())
            worker.detach();
    }
};
inline SShaderPrewarmJob* ShaderPrewarmJobs()
{
    static SShaderPrewarmJob jobs[ShaderPrewarm_Count];
    return jobs;
}
inline const char* ShaderPrewarmName(int backend)
{
    static const char* const names[ShaderPrewarm_Count] = {"Probe GI", "Split Radiance Cascades", "Surfel GI",
        "Probe GI surface gather", "Probe GI screen traces"}; // Code Modification - GI Shader Prewarm Sets
    return names[backend];
}

// The work runs on the worker; it receives the cancel flag and returns the compile error, if any.
inline void StartShaderPrewarmJob(SShaderPrewarmJob& job, std::function<bool(const volatile bool*, std::string&)> work)
{
    if (job.state.load() != SShaderPrewarmJob::NotStarted)
        return;
    job.cancel = false;
    job.reported = false;
    job.state = SShaderPrewarmJob::Compiling;
    job.worker = std::thread([&job, work]()
    {
        SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_BELOW_NORMAL);
        const auto start = std::chrono::steady_clock::now();
        std::string error;
        const bool compiled = work(&job.cancel, error);
        job.seconds = std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count();
        job.error = error;
        job.state = compiled ? SShaderPrewarmJob::Ready : SShaderPrewarmJob::Failed;
    });
}
inline void StartShaderPrewarm(EShaderPrewarmBackend backend, std::function<bool(const volatile bool*, std::string&)> work)
{
    StartShaderPrewarmJob(ShaderPrewarmJobs()[backend], std::move(work));
}

// Jobs queued by other renderer features through CSvoRenderer::QueueBackgroundShaderWork, keyed by their name. Render thread only.
inline std::map<std::string, std::unique_ptr<SShaderPrewarmJob>>& NamedShaderPrewarmJobs()
{
    static std::map<std::string, std::unique_ptr<SShaderPrewarmJob>> jobs;
    return jobs;
}

// Logs each finished job once, from the render thread.
inline void ReportShaderPrewarm()
{
    for (auto& named : NamedShaderPrewarmJobs())
    {
        SShaderPrewarmJob& job = *named.second;
        const int state = job.state.load();
        if (job.reported || (state != SShaderPrewarmJob::Ready && state != SShaderPrewarmJob::Failed))
            continue;
        job.reported = true;
        if (job.worker.joinable())
            job.worker.join();
        CryLogAlways("GI shader prewarm: %s %s in %.2f s%s%s", named.first.c_str(), state == SShaderPrewarmJob::Ready ? "ready" : "failed",
            job.seconds, job.error.empty() ? "." : ": ", job.error.c_str());
    }
    for (int i = 0; i < ShaderPrewarm_Count; ++i)
    {
        SShaderPrewarmJob& job = ShaderPrewarmJobs()[i];
        const int state = job.state.load();
        if (job.reported || (state != SShaderPrewarmJob::Ready && state != SShaderPrewarmJob::Failed))
            continue;
        job.reported = true;
        if (job.worker.joinable())
            job.worker.join();
        if (state == SShaderPrewarmJob::Ready)
            CryLogAlways("GI shader prewarm: %s ready in %.2f s.", ShaderPrewarmName(i), job.seconds);
        else
            CryLogAlways("GI shader prewarm: %s failed after %.2f s (the switch compiles on the render thread): %s",
                ShaderPrewarmName(i), job.seconds, job.error.c_str());
    }
}

// True when the backend may be created now. With r_GI_AsyncModeSwitch 0 this is always true (the original blocking path).
// Otherwise the first request starts the background compile and the caller skips its GI until the job is done; a failed job
// also returns true, so the render thread compiles and reports the error exactly as before.
using ShaderPrewarmWork = std::function<bool(const volatile bool*, std::string&)>;
inline bool ShaderPrewarmAllowsCreation(EShaderPrewarmBackend backend, ShaderPrewarmWork (*makeWork)())
{
    if (Integer("r_GI_AsyncModeSwitch", 0) == 0)
        return true;
    SShaderPrewarmJob& job = ShaderPrewarmJobs()[backend];
    if (job.state.load() == SShaderPrewarmJob::NotStarted)
        StartShaderPrewarm(backend, makeWork());
    return job.state.load() != SShaderPrewarmJob::Compiling;
}

// Packaged builds read the Probe GI sources from the shader archive; loose files next to the engine come first.
inline bool ReadPackagedProbeSource(const std::wstring& path, std::vector<char>& source)
{
    CryPathString virtualPath;
    for (wchar_t character : path)
        virtualPath += static_cast<char>(character); // Shader entry points and include names are ASCII.
    auto* pak = gEnv->pCryPak;
    FILE* file = pak->FOpen(virtualPath.c_str(), "rb", ICryPak::FOPEN_HINT_QUIET);
    if (!file) return false;
    const auto size = pak->FGetSize(file);
    if (size > 0 && size <= 16 * 1024 * 1024)
        source.resize(size);
    const bool loaded = !source.empty() && pak->FReadRaw(source.data(), 1, source.size(), file) == source.size();
    pak->FClose(file);
    return loaded;
}
inline bool FindSourceDirectories(std::wstring& shaderDirectory, std::wstring& bvhDirectory);

// The background work for the Probe GI backend. Console values are read here, on the render thread, and captured.
inline std::function<bool(const volatile bool*, std::string&)> ProbeShaderPrewarmWork(unsigned shaderSets) // Code Modification - GI Shader Prewarm Sets
{
    std::wstring shaderDirectory, bvhDirectory;
    ProbeGI::DX11::ShaderSourceReader reader = nullptr;
    if (!FindSourceDirectories(shaderDirectory, bvhDirectory))
    {
        shaderDirectory = L"Shaders/ProbeGI";
        bvhDirectory = L"Shaders/HWScripts/CryFX";
        reader = &ReadPackagedProbeSource;
    }
    const bool secondaryLocalHistory = clamp_tpl(Integer("e_ti_ProbeGI_SplitLocalHistory", 0), 0, 2) == 2;
    // Code Modification - Probe GI Wide BVH: The wide trace variants are compiled only while r_GIProbeWideBvh selects them.
    if (Integer("r_GIProbeWideBvh", 0) != 0)
        shaderSets |= ProbeGI::DX11::PrewarmWideBvhTraceShaders;
    // End of Code Modification - Probe GI Wide BVH
    return [shaderDirectory, bvhDirectory, reader, secondaryLocalHistory, shaderSets](const volatile bool* cancel, std::string& error)
    {
        return ProbeGI::DX11::PrewarmShaders(shaderDirectory.c_str(), bvhDirectory.c_str(), secondaryLocalHistory, reader, cancel, error,
            shaderSets);
    };
}
// Code Modification - GI Shader Prewarm Sets: The field shaders every probe method creates, and the lazily created surface shaders.
inline ShaderPrewarmWork ProbeFieldShaderPrewarmWork() { return ProbeShaderPrewarmWork(ProbeGI::DX11::PrewarmFieldShaders); }
inline ShaderPrewarmWork ProbeSurfaceShaderPrewarmWork() { return ProbeShaderPrewarmWork(ProbeGI::DX11::PrewarmSurfaceShaders); }
inline ShaderPrewarmWork ProbeScreenTraceShaderPrewarmWork() { return ProbeShaderPrewarmWork(ProbeGI::DX11::PrewarmScreenTraceShaders); }
// End of Code Modification - GI Shader Prewarm Sets

inline std::function<bool(const volatile bool*, std::string&)> SplitCascadesShaderPrewarmWork()
{
    const int performanceLevel = Integer("e_ti_SRC_Performance", 0);
    return [performanceLevel](const volatile bool* cancel, std::string& error)
    {
        return SplitRadianceCascades::PrewarmShaders(performanceLevel, cancel, error);
    };
}
// End of Code Modification - GI Shader Prewarm
inline ID3D11ShaderResourceView* View(CTexture* texture)
{
    return texture && texture->GetDevTexture()
        ? texture->GetDevTexture()->LookupSRV(EDefaultResourceViews::Default) : nullptr;
}

inline bool FindSourceDirectories(std::wstring& shaderDirectory, std::wstring& bvhDirectory)
{
    wchar_t executable[32768];
    const DWORD count = GetModuleFileNameW(nullptr, executable, DWORD(sizeof(executable) / sizeof(wchar_t)));
    if (!count || count == sizeof(executable) / sizeof(wchar_t)) return false;
    std::wstring root(executable, count);
    for (int level = 0; level < 8; ++level)
    {
        const size_t slash = root.find_last_of(L"/\\");
        if (slash == std::wstring::npos) break;
        root.resize(slash);
        const std::wstring candidate = root + L"\\Engine\\shaders\\ProbeGI";
        const std::wstring include = root + L"\\Engine\\shaders\\HWScripts\\CryFX";
        if (GetFileAttributesW((candidate + L"\\ProbeGITrace.hlsl").c_str()) != INVALID_FILE_ATTRIBUTES &&
            GetFileAttributesW((include + L"\\CommonSVOBvh.cfi").c_str()) != INVALID_FILE_ATTRIBUTES)
        {
            shaderDirectory = candidate; bvhDirectory = include; return true;
        }
    }
    return false;
}
}

#endif
// End of Code Modification - GI File Layout
