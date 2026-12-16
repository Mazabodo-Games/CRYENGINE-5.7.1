// Copyright 2026 Mazabodo. Custom addition to CRYENGINE 5.7.1, shared with the CRYENGINE community.
// Anyone interested is welcome to use and improve it.

// Code Modification - DLSS Streamline: New file. See StreamlineDLSS.h for the design notes.
#include "StdAfx.h"
#include "StreamlineDLSS.h"

#include "Common/RenderView.h"
#include "DriverD3D.h"
#include <CrySystem/ICmdLine.h>

#if defined(CRY_DLSS_STREAMLINE) && CRY_PLATFORM_WINDOWS && ((CRY_RENDERER_DIRECT3D >= 110) && !CRY_RENDERER_VULKAN)
	#define DLSS_SL_ENABLED 1
#else
	#define DLSS_SL_ENABLED 0
#endif

#if DLSS_SL_ENABLED
	// The SDK headers are consumed as-is; the interposer is loaded dynamically, so no import library is linked.
	// The renderer remaps the D3D11 interface names to its DX12 wrapper classes and defines MAX_FRAMES_IN_FLIGHT,
	// which collide with the SDK's own forward declarations and constants. Hide them while the SDK is parsed.
	#pragma push_macro("ID3D11Resource")
	#pragma push_macro("ID3D11Buffer")
	#pragma push_macro("ID3D11Texture2D")
	#pragma push_macro("ID3D12Resource")
	#pragma push_macro("MAX_FRAMES_IN_FLIGHT")
	#undef ID3D11Resource
	#undef ID3D11Buffer
	#undef ID3D11Texture2D
	#undef ID3D12Resource
	#undef MAX_FRAMES_IN_FLIGHT
	#include <sl.h>
	#include <sl_consts.h>
	#include <sl_dlss.h>
	// Code Modification - DLSS Reflex and Frame Generation
	#include <sl_reflex.h> // includes sl_pcl.h
	#include <sl_dlss_g.h>
	// End of Code Modification - DLSS Reflex and Frame Generation
	#include <sl_dlss_d.h> // Code Modification - DLSS Ray Reconstruction
	#include <sl_helpers.h> // getResultAsStr
	// The signature check uses WINTRUST_SIGNATURE_SETTINGS, which wintrust.h only declares for Windows 8+ targets,
	// while the engine builds against an older _WIN32_WINNT. Raise the target only for this SDK header.
	#pragma push_macro("NTDDI_VERSION")
	#pragma push_macro("_WIN32_WINNT")
	#undef NTDDI_VERSION
	#undef _WIN32_WINNT
	#define NTDDI_VERSION 0x06020000 // NTDDI_WIN8
	#define _WIN32_WINNT  0x0602     // _WIN32_WINNT_WIN8
	#include <wintrust.h>
	#include <sl_security.h>
	#pragma pop_macro("_WIN32_WINNT")
	#pragma pop_macro("NTDDI_VERSION")
	#pragma pop_macro("MAX_FRAMES_IN_FLIGHT")
	#pragma pop_macro("ID3D12Resource")
	#pragma pop_macro("ID3D11Texture2D")
	#pragma pop_macro("ID3D11Buffer")
	#pragma pop_macro("ID3D11Resource")
#endif

namespace
{
#if DLSS_SL_ENABLED
// Entry points resolved from sl.interposer.dll. Names differ from the SDK helpers to avoid clashing with the
// inline wrappers in sl_dlss.h, which rely on a statically linked slGetFeatureFunction.
struct SStreamlineApi
{
	PFun_slInit*                    init = nullptr;
	PFun_slShutdown*                shutdown = nullptr;
	PFun_slIsFeatureSupported*      isFeatureSupported = nullptr;
	PFun_slSetD3DDevice*            setD3DDevice = nullptr;
	PFun_slGetFeatureRequirements*  getFeatureRequirements = nullptr;
	PFun_slGetFeatureVersion*       getFeatureVersion = nullptr;
	PFun_slUpgradeInterface*        upgradeInterface = nullptr;
	PFun_slGetFeatureFunction*      getFeatureFunction = nullptr;
	PFun_slGetNewFrameToken*        getNewFrameToken = nullptr;
	PFun_slSetConstants*            setConstants = nullptr;
	PFun_slSetTagForFrame*          setTagForFrame = nullptr;
	PFun_slEvaluateFeature*         evaluateFeature = nullptr;
	PFun_slFreeResources*           freeResources = nullptr;
	PFun_slDLSSGetOptimalSettings*  dlssGetOptimalSettings = nullptr;
	PFun_slDLSSSetOptions*          dlssSetOptions = nullptr;
	// Code Modification - DLSS Reflex and Frame Generation
	PFun_slReflexSetOptions*        reflexSetOptions = nullptr;
	PFun_slReflexSleep*             reflexSleep = nullptr;
	PFun_slPCLSetMarker*            pclSetMarker = nullptr;
	PFun_slDLSSGSetOptions*         dlssgSetOptions = nullptr;
	PFun_slDLSSGGetState*           dlssgGetState = nullptr;
	// End of Code Modification - DLSS Reflex and Frame Generation
	// Code Modification - DLSS Ray Reconstruction
	PFun_slDLSSDSetOptions*         dlssdSetOptions = nullptr;
	// End of Code Modification - DLSS Ray Reconstruction
};
SStreamlineApi g_sl;

// Code Modification - DLSS Reflex and Frame Generation: The markers of one frame come from three threads (main, render,
// DX12 submission). slGetNewFrameToken hands out slots of one shared ring that every call with a different index
// advances, so a token fetched on one thread can be renumbered by another before it is used. SL only reads the index
// through operator uint32_t, so each call gets its own token object with a fixed index instead.
struct SFrameIndexToken : public sl::FrameToken
{
	explicit SFrameIndexToken(uint32 index) : m_index(index) {}
	virtual operator uint32_t() const override { return m_index; }
	uint32 m_index;
};

template<typename T>
bool ResolveFeatureFunction(sl::Feature feature, const char* name, T*& out)
{
	void* pFn = nullptr;
	out = (g_sl.getFeatureFunction(feature, name, pFn) == sl::Result::eOk) ? reinterpret_cast<T*>(pFn) : nullptr;
	return out != nullptr;
}

bool PluginExists(const std::wstring& dir, const wchar_t* name)
{
	return ::GetFileAttributesW((dir + L"\\" + name).c_str()) != INVALID_FILE_ATTRIBUTES;
}
// End of Code Modification - DLSS Reflex and Frame Generation

const sl::ViewportHandle& MainViewport()
{
	static const sl::ViewportHandle viewport(0u);
	return viewport;
}

void SLLogCallback(sl::LogType type, const char* msg)
{
	// SL may call this from its own threads; CryLog is thread safe.
	if (!msg)
		return;
	if (type == sl::LogType::eError)
		CryWarning(VALIDATOR_MODULE_RENDERER, VALIDATOR_WARNING, "[Streamline] %s", msg);
	else if (CRendererCVars::CV_r_DLSS_Log > 1 || type == sl::LogType::eWarn)
		CryLog("[Streamline] %s", msg);
}

sl::DLSSMode ToSLMode(int mode)
{
	switch (mode)
	{
	case 1:  return sl::DLSSMode::eDLAA;
	case 2:  return sl::DLSSMode::eMaxQuality;
	case 3:  return sl::DLSSMode::eBalanced;
	case 4:  return sl::DLSSMode::eMaxPerformance;
	case 5:  return sl::DLSSMode::eUltraPerformance;
	default: return sl::DLSSMode::eOff;
	}
}

sl::DLSSPreset ToSLPreset(int preset)
{
	// Only the presets the 2.14 SDK still documents as selectable. Everything else falls back to the runtime default,
	// which lets a driver/OTA model update keep working.
	switch (preset)
	{
	// Code Modification - DLSS Model Generation: CNN presets kept selectable for DLSS 3 comparisons.
	case 5:  return sl::DLSSPreset::ePresetE;
	case 6:  return sl::DLSSPreset::ePresetF;
	// End of Code Modification - DLSS Model Generation
	case 10: return sl::DLSSPreset::ePresetJ;
	case 11: return sl::DLSSPreset::ePresetK;
	case 12: return sl::DLSSPreset::ePresetL;
	case 13: return sl::DLSSPreset::ePresetM;
	default: return sl::DLSSPreset::eDefault;
	}
}

void ToSL(const Matrix44A& m, sl::float4x4& out)
{
	// Engine render matrices follow the D3D row-vector convention, which is what SL expects (row-major, no jitter).
	out.setRow(0, sl::float4(m.m00, m.m01, m.m02, m.m03));
	out.setRow(1, sl::float4(m.m10, m.m11, m.m12, m.m13));
	out.setRow(2, sl::float4(m.m20, m.m21, m.m22, m.m23));
	out.setRow(3, sl::float4(m.m30, m.m31, m.m32, m.m33));
}

template<typename T>
bool Resolve(HMODULE hModule, const char* name, T*& out)
{
	out = reinterpret_cast<T*>(::GetProcAddress(hModule, name));
	return out != nullptr;
}

std::wstring GetRendererDirectory()
{
	HMODULE hSelf = nullptr;
	wchar_t path[MAX_PATH] = {};
	if (::GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
	                         reinterpret_cast<LPCWSTR>(&GetRendererDirectory), &hSelf) &&
	    ::GetModuleFileNameW(hSelf, path, MAX_PATH))
	{
		std::wstring dir(path);
		const size_t slash = dir.find_last_of(L"\\/");
		if (slash != std::wstring::npos)
			dir.resize(slash);
		return dir;
	}
	return std::wstring();
}

	#if (CRY_RENDERER_DIRECT3D >= 120)
NCryDX12::CResource& GetDX12Resource(CTexture* pTexture)
{
	return DX12_EXTRACT_ICRYDX12RESOURCE(pTexture->GetDevTexture()->GetBaseTexture())->GetDX12Resource();
}
	#endif
#endif // DLSS_SL_ENABLED
}

CStreamlineDLSS& CStreamlineDLSS::Get()
{
	static CStreamlineDLSS s_instance;
	return s_instance;
}

// Code Modification - DLSS Menu Contract: Mirror the state into read-only CVars for settings menus.
void CStreamlineDLSS::PublishMenuState()
{
	CRendererCVars::CV_r_DLSS_Status = int(m_status);
	CRendererCVars::CV_r_DLSS_RenderWidth = CRendererCVars::s_DLSSRenderWidth;
	CRendererCVars::CV_r_DLSS_RenderHeight = CRendererCVars::s_DLSSRenderHeight;
	// Code Modification - DLSS Reflex and Frame Generation: 0 unless sl.dlss_g was loaded at boot and works here.
	CRendererCVars::CV_r_DLSS_FrameGenMax = m_bFrameGenReady ? m_frameGenMax : 0;
	// End of Code Modification - DLSS Reflex and Frame Generation
}
// End of Code Modification - DLSS Menu Contract

const char* CStreamlineDLSS::GetStatusText() const
{
	switch (m_status)
	{
	case EStatus::NotRequested:      return "not requested (r_DLSS_Streamline 0, or -1 with DLSS and FG off at boot)"; // Code Modification - DLSS Streamline Auto Load
	case EStatus::NotCompiled:       return "renderer built without Streamline headers";
	case EStatus::InterposerMissing: return "sl.interposer.dll not found next to the renderer";
	case EStatus::SignatureInvalid:  return "sl.interposer.dll signature check failed";
	case EStatus::InitFailed:        return "slInit failed";
	case EStatus::DeviceFailed:      return "slSetD3DDevice failed";
	case EStatus::Unsupported:       return "DLSS not supported on this adapter/driver/OS";
	case EStatus::Ready:             return "ready";
	}
	return "unknown";
}

#if DLSS_SL_ENABLED
// Code Modification - DLSS Auto Load: Cheap adapter check (display device PCI vendor id) done before the device exists.
// No DXGI call here: Streamline requires its interposer to be loaded before any DXGI/D3D object exists, and a DXGI
// factory created first made the DX12 launcher exit right after "Creating window" (exit code 1, no frames).
static bool HasNvidiaAdapter()
{
	DISPLAY_DEVICEW device = {};
	device.cb = sizeof(device);
	for (DWORD i = 0; ::EnumDisplayDevicesW(nullptr, i, &device, 0); ++i, device.cb = sizeof(device))
	{
		if (wcsstr(device.DeviceID, L"VEN_10DE"))
			return true;
	}
	return false;
}
// End of Code Modification - DLSS Auto Load
#endif

// Code Modification - DLSS Default Mode: r_DLSS_Enable is the on/off switch and r_DLSS_QualityPreset picks the mode
// (Quality by default). Preset 0 is the custom mode: r_DLSS_ScalePercent then gives the input size, and the SL mode
// whose own ratio is closest to it is used for the optimal-settings query and the model preset (DLAA 100%,
// Quality 66.7%, Balanced 58%, Performance 50%, Ultra Performance 33.3%). Presets 1..5 always ignore the percentage.
int CStreamlineDLSS::GetCustomScalePercent()
{
	return CRendererCVars::CV_r_DLSS_QualityPreset == 0 ? crymath::clamp(CRendererCVars::CV_r_DLSS_ScalePercent, 0, 100) : 0;
}

int CStreamlineDLSS::GetSelectedMode()
{
	if (CRendererCVars::CV_r_DLSS_Enable <= 0)
		return 0;
	if (CRendererCVars::CV_r_DLSS_QualityPreset == 0)
	{
		const int scalePercent = GetCustomScalePercent();
		if (scalePercent <= 0)
			return 2; // custom mode without a percentage: fall back to Quality
		return scalePercent >= 100 ? 1 : scalePercent >= 62 ? 2 : scalePercent >= 54 ? 3 : scalePercent >= 42 ? 4 : 5;
	}
	return crymath::clamp(CRendererCVars::CV_r_DLSS_QualityPreset, 1, 5);
}
// End of Code Modification - DLSS Default Mode

void CStreamlineDLSS::PreDeviceInit(bool bD3D12)
{
	m_bD3D12 = bD3D12;
	// Code Modification - DLSS Streamline Boot Arg: "+r_DLSS_Streamline N" on the command line is applied after the
	// device exists, which is too late for slInit. Read it from the command line here so a launch argument can also
	// turn the default (1) off with 0.
	if (gEnv && gEnv->pSystem && gEnv->pSystem->GetICmdLine())
	{
		if (const ICmdLineArg* pArg = gEnv->pSystem->GetICmdLine()->FindArg(eCLAT_Post, "r_DLSS_Streamline"))
			CRendererCVars::CV_r_DLSS_Streamline = pArg->GetIValue();
		// Code Modification - DLSS Streamline Auto Load: The auto mode decides from r_DLSS_Enable and r_DLSS_FG, which
		// a launch argument also applies only after the device exists, so both are read here as well.
		if (const ICmdLineArg* pArg = gEnv->pSystem->GetICmdLine()->FindArg(eCLAT_Post, "r_DLSS_Enable"))
			CRendererCVars::CV_r_DLSS_Enable = pArg->GetIValue();
		if (const ICmdLineArg* pArg = gEnv->pSystem->GetICmdLine()->FindArg(eCLAT_Post, "r_DLSS_FG"))
			CRendererCVars::CV_r_DLSS_FG = pArg->GetIValue();
		if (const ICmdLineArg* pArg = gEnv->pSystem->GetICmdLine()->FindArg(eCLAT_Post, "r_DLSS_FG_Preload"))
			CRendererCVars::CV_r_DLSS_FG_Preload = pArg->GetIValue(); // Code Modification - DLSS Frame Generation Preload
		// End of Code Modification - DLSS Streamline Auto Load
	}
	// End of Code Modification - DLSS Streamline Boot Arg
	if (!CRendererCVars::CV_r_DLSS_Streamline)
	{
		m_status = EStatus::NotRequested;
		return;
	}
	// Code Modification - DLSS Streamline Auto Load: Loading Streamline is not free even while DLSS is off (its swap chain
	// bookkeeping, and with DLSS-G an extra present queue), so the default -1 loads it only when this launch asks for
	// DLSS or a real Frame Generation multiplier. Turning DLSS on later in such a session needs a restart (or 1).
	if (CRendererCVars::CV_r_DLSS_Streamline < 0)
	{
		// Code Modification - DLSS Menu: With r_DLSS_Enable 0 in the cfg Streamline was never loaded, so the Performance Debug
		// menu (and the console) could not turn DLSS on during the session. Streamline cannot be initialized after the device
		// exists, so the auto mode now loads it in the game for DLSS Super Resolution only (DLSS-G, the costly plugin, still
		// follows r_DLSS_FG / r_DLSS_FG_Preload). Measured with DLSS off: same frame time as without Streamline.
		const bool bLoadForRuntimeToggle = !gEnv->IsEditor(); // the editor keeps the boot-time rule (several swap chains)
		if (CRendererCVars::CV_r_DLSS_Enable <= 0 && !IsFrameGenValue(CRendererCVars::CV_r_DLSS_FG) && !bLoadForRuntimeToggle)
		// End of Code Modification - DLSS Menu
		{
			m_status = EStatus::NotRequested;
			CryLogAlways("DLSS: Streamline not loaded (r_DLSS_Streamline -1: r_DLSS_Enable 0 and r_DLSS_FG off at boot)");
			return;
		}
		CryLogAlways("DLSS: Streamline loaded on demand (r_DLSS_Streamline -1, r_DLSS_Enable %d, r_DLSS_FG %d at boot)",
		             CRendererCVars::CV_r_DLSS_Enable, CRendererCVars::CV_r_DLSS_FG);
	}
	// End of Code Modification - DLSS Streamline Auto Load
#if !DLSS_SL_ENABLED
	m_status = EStatus::NotCompiled;
	CryLogAlways("DLSS: %s", GetStatusText());
#else
	// Code Modification - DLSS Auto Load: Streamline is loaded by default so "r_DLSS_Enable 1" works without any cfg. Skip it
	// (no DLL, no hooks, no NGX) when no NVIDIA adapter is present, since DLSS could never run there.
	if (!HasNvidiaAdapter())
	{
		m_status = EStatus::Unsupported;
		CryLogAlways("DLSS: no NVIDIA adapter found, Streamline not loaded");
		return;
	}
	// End of Code Modification - DLSS Auto Load

	const std::wstring dir = GetRendererDirectory();
	const std::wstring interposer = dir + L"\\sl.interposer.dll";

	if (::GetFileAttributesW(interposer.c_str()) == INVALID_FILE_ATTRIBUTES)
	{
		m_status = EStatus::InterposerMissing;
		CryLogAlways("DLSS: %s", GetStatusText());
		return;
	}

	// The Streamline guide requires a signature check before loading the interposer in production. Development
	// builds of SL are unsigned, so r_DLSS_Streamline 2 skips the check explicitly and says so in the log.
	if (CRendererCVars::CV_r_DLSS_Streamline != 2 && !sl::security::verifyEmbeddedSignature(interposer.c_str()))
	{
		m_status = EStatus::SignatureInvalid;
		CryLogAlways("DLSS: %s", GetStatusText());
		return;
	}
	if (CRendererCVars::CV_r_DLSS_Streamline == 2)
		CryLogAlways("DLSS: signature check of sl.interposer.dll skipped (r_DLSS_Streamline 2)");

	HMODULE hModule = ::LoadLibraryExW(interposer.c_str(), nullptr, LOAD_WITH_ALTERED_SEARCH_PATH);
	if (!hModule)
	{
		m_status = EStatus::InterposerMissing;
		CryLogAlways("DLSS: LoadLibrary(sl.interposer.dll) failed, error %u", ::GetLastError());
		return;
	}
	m_hInterposer = hModule;

	bool ok = true;
	ok &= Resolve(hModule, "slInit", g_sl.init);
	ok &= Resolve(hModule, "slShutdown", g_sl.shutdown);
	ok &= Resolve(hModule, "slIsFeatureSupported", g_sl.isFeatureSupported);
	ok &= Resolve(hModule, "slSetD3DDevice", g_sl.setD3DDevice);
	ok &= Resolve(hModule, "slGetFeatureRequirements", g_sl.getFeatureRequirements);
	ok &= Resolve(hModule, "slGetFeatureVersion", g_sl.getFeatureVersion);
	ok &= Resolve(hModule, "slUpgradeInterface", g_sl.upgradeInterface);
	ok &= Resolve(hModule, "slGetFeatureFunction", g_sl.getFeatureFunction);
	ok &= Resolve(hModule, "slGetNewFrameToken", g_sl.getNewFrameToken);
	ok &= Resolve(hModule, "slSetConstants", g_sl.setConstants);
	ok &= Resolve(hModule, "slSetTagForFrame", g_sl.setTagForFrame);
	ok &= Resolve(hModule, "slEvaluateFeature", g_sl.evaluateFeature);
	ok &= Resolve(hModule, "slFreeResources", g_sl.freeResources);
	if (!ok)
	{
		m_status = EStatus::InitFailed;
		CryLogAlways("DLSS: sl.interposer.dll is missing required exports");
		return;
	}

	// Code Modification - DLSS Reflex and Frame Generation: Reflex/PCL are requested when their DLLs ship next to the renderer.
	// DLSS-G only when Frame Generation is asked for at boot (command line or cfg): once loaded it makes the game render
	// off-screen and adds a present queue even while FG is off, so the default path must not load it. It is also kept
	// out of the editor (several swap chains, DLSS-G supports one) and D3D11 (DLSS-G is D3D12/Vulkan only).
	if (gEnv && gEnv->pSystem && gEnv->pSystem->GetICmdLine())
	{
		if (const ICmdLineArg* pArg = gEnv->pSystem->GetICmdLine()->FindArg(eCLAT_Post, "r_DLSS_FG"))
			CRendererCVars::CV_r_DLSS_FG = pArg->GetIValue();
	}
	static sl::Feature features[4]; // Code Modification - DLSS Ray Reconstruction: one more slot for sl.dlss_d
	uint32 numFeatures = 0;
	features[numFeatures++] = sl::kFeatureDLSS;
	m_bReflexLoaded = PluginExists(dir, L"sl.reflex.dll") && PluginExists(dir, L"sl.pcl.dll");
	if (m_bReflexLoaded)
		features[numFeatures++] = sl::kFeatureReflex; // sl.pcl is loaded by SL itself
	else
		CryLogAlways("DLSS: sl.reflex.dll/sl.pcl.dll not found, Reflex and Frame Generation unavailable");
	m_bFrameGenLoaded = false;
	// Code Modification - DLSS Frame Generation Preload: A menu turns FG on at run time, but DLSS-G can only be loaded at
	// boot, so r_DLSS_FG 0 at boot made every later request fail. Measured on the hidden 4K harness (rt-viewanddebug,
	// FG off): GPU busy time per frame equal with and without sl.dlss_g (native 4.35/4.51 vs 4.64/4.51 ms, DLSS Quality
	// 5.57 vs 5.62 ms), but it reserves about 440 MiB of video memory (nvidia-smi, 5283 -> 5702 MiB). So preloading is an
	// opt-in (r_DLSS_FG_Preload 1); by default DLSS-G is only loaded when r_DLSS_FG asks for Frame Generation at boot.
	const bool bPreloadFrameGen = CRendererCVars::CV_r_DLSS_FG_Preload != 0 && bD3D12 && !gEnv->IsEditor();
	if (IsFrameGenValue(CRendererCVars::CV_r_DLSS_FG) || bPreloadFrameGen) // Code Modification - DLSS Frame Generation Values: 1 is 1x, nothing to load
	// End of Code Modification - DLSS Frame Generation Preload
	{
		if (!bD3D12)
			CryLogAlways("DLSS: Frame Generation requires D3D12, sl.dlss_g not loaded");
		else if (gEnv->IsEditor())
			CryLogAlways("DLSS: Frame Generation is not used in the editor, sl.dlss_g not loaded");
		else if (!m_bReflexLoaded || !PluginExists(dir, L"sl.dlss_g.dll") || !PluginExists(dir, L"nvngx_dlssg.dll"))
			CryLogAlways("DLSS: sl.dlss_g.dll/nvngx_dlssg.dll (or Reflex) not found, Frame Generation unavailable");
		else
			m_bFrameGenLoaded = true;
	}
	if (m_bFrameGenLoaded)
		features[numFeatures++] = sl::kFeatureDLSS_G;
	// End of Code Modification - DLSS Reflex and Frame Generation
	// Code Modification - DLSS Ray Reconstruction: Requested when its DLLs ship next to the renderer (game only; RR needs
	// the HDR evaluate, which editor viewports do not use). Loading it creates nothing on the GPU: the NGX feature is
	// only created by the first RR evaluate (r_DLSS_RR 1).
	m_bRRLoaded = !gEnv->IsEditor() && PluginExists(dir, L"sl.dlss_d.dll") && PluginExists(dir, L"nvngx_dlssd.dll");
	// Code Modification - DLSS Ray Reconstruction D3D11: Under D3D11 sl.dlss_d reports support, but every evaluate fails
	// with eErrorExceptionHandler and the process then hangs while unloading, so RR is only requested on D3D12.
	#if (CRY_RENDERER_DIRECT3D < 120)
	if (m_bRRLoaded)
		CryLogAlways("DLSS: Ray Reconstruction not requested under D3D11 (evaluate fails there); use D3D12");
	m_bRRLoaded = false;
	#endif
	// End of Code Modification - DLSS Ray Reconstruction D3D11
	if (m_bRRLoaded)
		features[numFeatures++] = sl::kFeatureDLSS_RR;
	// End of Code Modification - DLSS Ray Reconstruction
	static std::wstring pluginDir;
	pluginDir = dir;
	static const wchar_t* pluginPaths[1];
	pluginPaths[0] = pluginDir.c_str();

	sl::Preferences pref{};
	pref.showConsole = false;
	pref.logLevel = CRendererCVars::CV_r_DLSS_Log > 1 ? sl::LogLevel::eVerbose : sl::LogLevel::eDefault;
	pref.logMessageCallback = &SLLogCallback;
	pref.pathsToPlugins = pluginPaths;
	pref.numPathsToPlugins = 1;
	pref.featuresToLoad = features;
	pref.numFeaturesToLoad = numFeatures; // Code Modification - DLSS Reflex and Frame Generation
	pref.engine = sl::EngineType::eCustom;
	// NGX refuses to create its context for a custom engine without a project GUID ("Please provide correct
	// application id when calling slInit"), which disables DLSS. Without an NVIDIA application id, a stable
	// project GUID plus a plain numeric engine version is the identification NGX accepts.
	pref.engineVersion = "5.7.1";
	pref.projectId = "5b7d2c64-3e1a-4f2b-9c8d-71a4e0f6d2b9";
	// Manual hooking: the renderer keeps creating DXGI/D3D objects itself; only the swap chain is upgraded so that
	// SL can run its per-present bookkeeping. eDisableCLStateTracking keeps the engine responsible for restoring
	// command list state, which it already does after native passes.
	pref.flags = sl::PreferenceFlags::eUseManualHooking | sl::PreferenceFlags::eDisableCLStateTracking |
	             sl::PreferenceFlags::eUseFrameBasedResourceTagging; // slSetTagForFrame is the 2.14 tagging model
	if (CRendererCVars::CV_r_DLSS_AllowOTA)
		pref.flags |= sl::PreferenceFlags::eAllowOTA | sl::PreferenceFlags::eLoadDownloadedPlugins;
	pref.renderAPI = bD3D12 ? sl::RenderAPI::eD3D12 : sl::RenderAPI::eD3D11;

	const sl::Result res = g_sl.init(pref, sl::kSDKVersion);
	if (res != sl::Result::eOk)
	{
		m_status = EStatus::InitFailed;
		CryLogAlways("DLSS: slInit failed: %s", sl::getResultAsStr(res));
		return;
	}

	m_status = EStatus::DeviceFailed; // until OnDeviceCreated succeeds
	CryLogAlways("DLSS: Streamline %u.%u.%u initialized (%s, manual hooking)", SL_VERSION_MAJOR, SL_VERSION_MINOR, SL_VERSION_PATCH, bD3D12 ? "D3D12" : "D3D11");
	// Code Modification - DLSS Reflex and Frame Generation
	CryLogAlways("DLSS: plugins requested: DLSS%s%s%s", m_bReflexLoaded ? ", Reflex/PCL" : "", m_bFrameGenLoaded ? (IsFrameGenValue(CRendererCVars::CV_r_DLSS_FG) ? ", DLSS-G (r_DLSS_FG at boot)" : ", DLSS-G (preloaded, r_DLSS_FG_Preload 1)") : "", // Code Modification - DLSS Frame Generation Preload
	             m_bRRLoaded ? ", DLSS-RR" : ""); // Code Modification - DLSS Ray Reconstruction
	// End of Code Modification - DLSS Reflex and Frame Generation
#endif
}

void CStreamlineDLSS::OnDeviceCreated(void* pNativeDevice, const void* pAdapterLuid, uint32 luidSize)
{
#if DLSS_SL_ENABLED
	if (m_status != EStatus::DeviceFailed || !pNativeDevice)
		return;

	// Code Modification - DLSS Reflex and Frame Generation: With DLSS-G the device was already handed over in
	// OnNativeD3D12DeviceCreated, before the command queues were created.
	sl::Result res = m_bDeviceSet ? sl::Result::eOk : g_sl.setD3DDevice(pNativeDevice);
	// End of Code Modification - DLSS Reflex and Frame Generation
	if (res != sl::Result::eOk)
	{
		CryLogAlways("DLSS: slSetD3DDevice failed: %s", sl::getResultAsStr(res));
		return;
	}
	m_bDeviceSet = true; // Code Modification - DLSS Reflex and Frame Generation

	sl::AdapterInfo adapter{};
	adapter.deviceLUID = static_cast<uint8_t*>(const_cast<void*>(pAdapterLuid));
	adapter.deviceLUIDSizeInBytes = luidSize;
	res = g_sl.isFeatureSupported(sl::kFeatureDLSS, adapter);
	if (res != sl::Result::eOk)
	{
		m_status = EStatus::Unsupported;
		CryLogAlways("DLSS: Super Resolution unavailable: %s", sl::getResultAsStr(res));
		LogSupportDetails();
		return;
	}

	void* pFn = nullptr;
	if (g_sl.getFeatureFunction(sl::kFeatureDLSS, "slDLSSGetOptimalSettings", pFn) == sl::Result::eOk)
		g_sl.dlssGetOptimalSettings = reinterpret_cast<PFun_slDLSSGetOptimalSettings*>(pFn);
	pFn = nullptr;
	if (g_sl.getFeatureFunction(sl::kFeatureDLSS, "slDLSSSetOptions", pFn) == sl::Result::eOk)
		g_sl.dlssSetOptions = reinterpret_cast<PFun_slDLSSSetOptions*>(pFn);

	if (!g_sl.dlssGetOptimalSettings || !g_sl.dlssSetOptions)
	{
		m_status = EStatus::Unsupported;
		CryLogAlways("DLSS: sl.dlss feature functions are missing");
		return;
	}

	// Code Modification - DLSS Ray Reconstruction: Optional; Super Resolution works without it.
	m_bRRReady = false;
	if (m_bRRLoaded)
	{
		const sl::Result rrRes = g_sl.isFeatureSupported(sl::kFeatureDLSS_RR, adapter);
		m_bRRReady = rrRes == sl::Result::eOk && ResolveFeatureFunction(sl::kFeatureDLSS_RR, "slDLSSDSetOptions", g_sl.dlssdSetOptions);
		CryLogAlways("DLSS: Ray Reconstruction %s%s", m_bRRReady ? "available (r_DLSS_RR 1 with r_DLSS_HDR 1)" : "unavailable: ",
		             m_bRRReady ? "" : (rrRes != sl::Result::eOk ? sl::getResultAsStr(rrRes) : "slDLSSDSetOptions missing"));
	}
	// End of Code Modification - DLSS Ray Reconstruction

	m_status = EStatus::Ready;
	LogSupportDetails();
	InitLatencyAndFrameGen(&adapter); // Code Modification - DLSS Reflex and Frame Generation
#endif
}

void CStreamlineDLSS::LogSupportDetails()
{
#if DLSS_SL_ENABLED
	sl::FeatureRequirements req{};
	if (g_sl.getFeatureRequirements(sl::kFeatureDLSS, req) == sl::Result::eOk)
	{
		CryLogAlways("DLSS: requirements D3D11=%d D3D12=%d VK=%d, OS detected %u.%u.%u (required %u.%u.%u), driver detected %u.%u.%u (required %u.%u.%u)",
		             (req.flags & sl::FeatureRequirementFlags::eD3D11Supported) ? 1 : 0,
		             (req.flags & sl::FeatureRequirementFlags::eD3D12Supported) ? 1 : 0,
		             (req.flags & sl::FeatureRequirementFlags::eVulkanSupported) ? 1 : 0,
		             req.osVersionDetected.major, req.osVersionDetected.minor, req.osVersionDetected.build,
		             req.osVersionRequired.major, req.osVersionRequired.minor, req.osVersionRequired.build,
		             req.driverVersionDetected.major, req.driverVersionDetected.minor, req.driverVersionDetected.build,
		             req.driverVersionRequired.major, req.driverVersionRequired.minor, req.driverVersionRequired.build);
	}
	sl::FeatureVersion ver{};
	if (g_sl.getFeatureVersion(sl::kFeatureDLSS, ver) == sl::Result::eOk)
	{
		CryLogAlways("DLSS: sl.dlss %u.%u.%u, NGX runtime %u.%u.%u, status: %s",
		             ver.versionSL.major, ver.versionSL.minor, ver.versionSL.build,
		             ver.versionNGX.major, ver.versionNGX.minor, ver.versionNGX.build, GetStatusText());
	}
#endif
}

void CStreamlineDLSS::UpgradeSwapChain(void** ppSwapChain)
{
#if DLSS_SL_ENABLED
	// Only once slInit succeeded; with r_DLSS_Streamline 0 the swap chain stays the native object.
	if (!ppSwapChain || !*ppSwapChain || !g_sl.upgradeInterface ||
	    (m_status != EStatus::Ready && m_status != EStatus::DeviceFailed && m_status != EStatus::Unsupported))
		return;

	// Code Modification - DLSS Swap Chain Refcount: The SL proxy takes its own reference on the native swap chain but
	// slUpgradeInterface does not release the caller's one (SL's own factory path does). Without this Release the native
	// swap chain outlives the engine ("native swap chain still has refcount" at quit; D3D11 then hangs on exit).
	IUnknown* pNativeSwapChain = static_cast<IUnknown*>(*ppSwapChain);
	const sl::Result res = g_sl.upgradeInterface(ppSwapChain);
	if (res == sl::Result::eOk && *ppSwapChain != pNativeSwapChain)
		pNativeSwapChain->Release();
	// End of Code Modification - DLSS Swap Chain Refcount
	if (res != sl::Result::eOk)
		CryLogAlways("DLSS: slUpgradeInterface(swap chain) failed: %s", sl::getResultAsStr(res));
	else if (CRendererCVars::CV_r_DLSS_Log)
		CryLogAlways("DLSS: swap chain upgraded to the Streamline proxy");
#endif
}

void CStreamlineDLSS::Shutdown()
{
#if DLSS_SL_ENABLED
	if (g_sl.shutdown && m_status != EStatus::NotRequested && m_status != EStatus::InterposerMissing &&
	    m_status != EStatus::SignatureInvalid && m_status != EStatus::InitFailed)
	{
		// Resources were released in RT_ShutDown (ReleaseResources); shut SL down before the device goes away.
		// Code Modification - DLSS Reflex and Frame Generation: Stop interpolating first: no inputs arrive anymore and
		// the swap chain still presents while the engine tears down.
		if (m_bFrameGenReady && g_sl.dlssgSetOptions)
		{
			sl::DLSSGOptions off{};
			g_sl.dlssgSetOptions(MainViewport(), off);
		}
		// End of Code Modification - DLSS Reflex and Frame Generation
		g_sl.shutdown();
	}
	g_sl = SStreamlineApi();
	// Code Modification - DLSS Reflex and Frame Generation: The SL device proxy (if any) is not released: the graphics
	// queue proxy created from it keeps a raw pointer to it and outlives this call.
	m_bReflexLoaded = m_bReflexReady = m_bFrameGenLoaded = m_bFrameGenReady = m_bFrameGenRunning = false;
	m_bMarkersActive = false;
	m_bDeviceSet = false;
	// End of Code Modification - DLSS Reflex and Frame Generation
	m_bRRLoaded = m_bRRReady = m_bRRFeatureHeld = m_bSRFeatureHeld = false; // Code Modification - DLSS Ray Reconstruction
	// Code Modification - DLSS Streamline Lifetime: The interposer stays mapped until process exit. DXGI/D3D objects that
	// the engine releases after this point (deferred swap chain and resource releases) may still call into SL code.
	m_hInterposer = nullptr;
	// End of Code Modification - DLSS Streamline Lifetime
#endif
	m_status = EStatus::NotRequested;
	m_bActiveThisFrame = false;
	CRendererCVars::s_DLSSDisplayWidth = CRendererCVars::s_DLSSDisplayHeight = 0;
	CRendererCVars::s_DLSSRenderWidth = CRendererCVars::s_DLSSRenderHeight = 0;
}

bool CStreamlineDLSS::IsRequested() const
{
	// Stereo and supersampling keep the native path: they have their own render-output lifetimes.
	// Code Modification - DLSS Editor Viewports: Sandbox perspective viewports use DLSS SR/DLAA when r_DLSS_Editor is 1
	// (the default); 0 keeps every editor viewport on the original path. Frame Generation is never loaded in the editor.
	return m_status == EStatus::Ready && CRendererCVars::CV_r_DLSS_Enable > 0 &&
	       (!gcpRendD3D->IsEditorMode() || CRendererCVars::CV_r_DLSS_Editor > 0) &&
	       !gcpRendD3D->IsStereoEnabled() && CRendererCVars::CV_r_Supersampling <= 1;
	// End of Code Modification - DLSS Editor Viewports
}

// Code Modification - DLSS Editor Viewports: Per display context state (see SViewportSlot in the header).
void CStreamlineDLSS::SaveSlot(SViewportSlot& slot) const
{
	slot.contextId = m_currentContextId;
	slot.viewportId = m_currentViewportId;
	slot.bEditor = m_bEditorSlot;
	slot.bResetRequested = m_bResetRequested;
	slot.lastMode = m_lastMode;
	slot.lastPreset = m_lastPreset;
	slot.lastFrameId = m_lastFrameId;
	slot.displayWidth = m_displayWidth;
	slot.displayHeight = m_displayHeight;
	slot.renderWidth = m_renderWidth;
	slot.renderHeight = m_renderHeight;
	slot.cachedMode = m_cachedMode;
	slot.cachedDisplayWidth = m_cachedDisplayWidth;
	slot.cachedDisplayHeight = m_cachedDisplayHeight;
	slot.cachedScalePercent = m_cachedScalePercent;
	slot.lastLoggedPresetKey = m_lastLoggedPresetKey;
	slot.retiredFrames = m_retiredFrames;
	slot.lastUsedFrame = m_lastUsedFrame;
	slot.jitterIndex = m_jitterIndex;
	slot.bHasPrevView = m_bHasPrevView;
	slot.lastCameraPos = m_lastCameraPos;
	slot.prevView = m_prevView;
	slot.pOutputTarget = m_pOutputTarget;
	slot.pRetiredOutput = m_pRetiredOutput;
}

void CStreamlineDLSS::LoadSlot(const SViewportSlot& slot)
{
	m_currentContextId = slot.contextId;
	m_currentViewportId = slot.viewportId;
	m_bEditorSlot = slot.bEditor;
	m_bResetRequested = slot.bResetRequested;
	m_lastMode = slot.lastMode;
	m_lastPreset = slot.lastPreset;
	m_lastFrameId = slot.lastFrameId;
	m_displayWidth = slot.displayWidth;
	m_displayHeight = slot.displayHeight;
	m_renderWidth = slot.renderWidth;
	m_renderHeight = slot.renderHeight;
	m_cachedMode = slot.cachedMode;
	m_cachedDisplayWidth = slot.cachedDisplayWidth;
	m_cachedDisplayHeight = slot.cachedDisplayHeight;
	m_cachedScalePercent = slot.cachedScalePercent;
	m_lastLoggedPresetKey = slot.lastLoggedPresetKey;
	m_retiredFrames = slot.retiredFrames;
	m_lastUsedFrame = slot.lastUsedFrame;
	m_jitterIndex = slot.jitterIndex;
	m_bHasPrevView = slot.bHasPrevView;
	m_lastCameraPos = slot.lastCameraPos;
	m_prevView = slot.prevView;
	m_pOutputTarget = slot.pOutputTarget;
	m_pRetiredOutput = slot.pRetiredOutput;
}

void CStreamlineDLSS::RetireSlot(SViewportSlot& slot)
{
#if DLSS_SL_ENABLED
	if (m_status == EStatus::Ready && g_sl.freeResources && slot.lastMode > 0)
		g_sl.freeResources(sl::kFeatureDLSS, sl::ViewportHandle(slot.viewportId));
#endif
	// SL drops its reference to the native output with a delay: keep the textures a few frames (UpdateRetired).
	if (slot.pOutputTarget)
		m_retiredTextures.emplace_back(slot.pOutputTarget, 0);
	if (slot.pRetiredOutput)
		m_retiredTextures.emplace_back(slot.pRetiredOutput, 0);
	slot.pOutputTarget = slot.pRetiredOutput = nullptr;
	if (CRendererCVars::CV_r_DLSS_Log)
		CryLogAlways("DLSS: released viewport %u (display context %u)", slot.viewportId, slot.contextId);
}

void CStreamlineDLSS::UpdateRetired()
{
	for (size_t i = 0; i < m_retiredTextures.size();)
	{
		if (++m_retiredTextures[i].second > 4)
		{
			SAFE_RELEASE(m_retiredTextures[i].first);
			m_retiredTextures[i] = m_retiredTextures.back();
			m_retiredTextures.pop_back();
		}
		else
			++i;
	}
}

void CStreamlineDLSS::SelectSlot(uint32 contextId, bool bEditor)
{
	if (contextId == m_currentContextId)
		return;
	if (m_currentContextId != ~0u)
	{
		m_slots.emplace_back();
		SaveSlot(m_slots.back());
	}
	auto it = std::find_if(m_slots.begin(), m_slots.end(), [contextId](const SViewportSlot& s) { return s.contextId == contextId; });
	if (it != m_slots.end())
	{
		LoadSlot(*it);
		m_slots.erase(it);
	}
	else
	{
		// A new context: fresh history on a new SL viewport. The first one is viewport 0, so the game keeps the same
		// handle as before and DLSS-G finds its inputs there.
		SViewportSlot fresh;
		fresh.contextId = contextId;
		fresh.viewportId = m_nextViewportId++;
		fresh.bEditor = bEditor;
		fresh.lastUsedFrame = gRenDev->GetRenderFrameID();
		LoadSlot(fresh);
		if (bEditor && CRendererCVars::CV_r_DLSS_Log)
			CryLogAlways("DLSS: editor viewport %u for display context %u", fresh.viewportId, contextId);
	}
	m_bEditorSlot = bEditor;

	// Parked viewports that have not rendered for a while (hidden tab, closed without notification) give their
	// memory back; they start again with a history reset when they render next.
	const int now = gRenDev->GetRenderFrameID();
	for (size_t i = 0; i < m_slots.size();)
	{
		if (m_slots[i].bEditor && now - m_slots[i].lastUsedFrame > 600 && (m_slots[i].pOutputTarget || m_slots[i].lastMode > 0))
		{
			RetireSlot(m_slots[i]);
			m_slots[i].lastMode = m_slots[i].cachedMode = -1;
			m_slots[i].bResetRequested = true;
			m_slots[i].bHasPrevView = false;
		}
		++i;
	}
}

void CStreamlineDLSS::ReleaseContext(uint32 contextId)
{
	if (contextId == m_currentContextId)
	{
		SViewportSlot current;
		SaveSlot(current);
		RetireSlot(current);
		m_currentContextId = ~0u;
		m_bActiveThisFrame = false;
		m_bEditorSlot = false;
		return;
	}
	for (size_t i = 0; i < m_slots.size(); ++i)
	{
		if (m_slots[i].contextId == contextId)
		{
			RetireSlot(m_slots[i]);
			m_slots.erase(m_slots.begin() + i);
			return;
		}
	}
}

void CStreamlineDLSS::DeactivateForContext()
{
	m_bActiveThisFrame = false;
	CRendererCVars::s_DLSSDisplayWidth = CRendererCVars::s_DLSSDisplayHeight = 0;
	CRendererCVars::s_DLSSRenderWidth = CRendererCVars::s_DLSSRenderHeight = 0;
}

uint32 CStreamlineDLSS::GetJitterIndex(uint32 frameCounter) const
{
	return m_bEditorSlot ? m_jitterIndex : frameCounter;
}

void CStreamlineDLSS::AdjustPreviousView(SRenderViewInfo& viewInfo) const
{
	if (m_bEditorSlot && m_bActiveThisFrame)
		viewInfo.prevCameraMatrix = m_bHasPrevView ? m_prevView : viewInfo.viewMatrix;
}

float CStreamlineDLSS::GetFrameMipBias(float nativeBias) const
{
	if (!gcpRendD3D->IsEditorMode())
		return m_bActiveThisFrame ? GetMipBias() : nativeBias;
	// Kept for 2 s after the last DLSS viewport frame (r_DLSS_Enable 0 or r_DLSS_Editor 0 then restore the native bias).
	return (gRenDev->GetRenderFrameID() - m_editorMipBiasFrame) < 120 ? m_editorMipBias : nativeBias;
}
// End of Code Modification - DLSS Editor Viewports

bool CStreamlineDLSS::UpdateResolution(int displayWidth, int displayHeight, uint32 contextId, bool bEditorViewport)
{
	// Code Modification - DLSS Editor Viewports: Swap in the state of this display context (a no-op in the game).
	SelectSlot(contextId, bEditorViewport);
	m_lastUsedFrame = gRenDev->GetRenderFrameID();
	UpdateRetired();
	// End of Code Modification - DLSS Editor Viewports
	// Code Modification - DLSS Menu Contract: Refresh the read-only menu CVars on every exit path of this per-frame call.
	// Code Modification - DLSS Reflex and Frame Generation: Reflex and DLSS-G options follow the DLSS state decided below.
	struct SPublishOnExit { CStreamlineDLSS& self; ~SPublishOnExit() { self.UpdateLatencyAndFrameGen(); self.PublishMenuState(); } } publishOnExit{ *this };
	// End of Code Modification - DLSS Reflex and Frame Generation
	// End of Code Modification - DLSS Menu Contract
	// Code Modification - DLSS Streamline Lifetime: Release a retired output once SL can no longer reference it.
	if (m_pRetiredOutput && ++m_retiredFrames > 4)
		SAFE_RELEASE(m_pRetiredOutput);
	// End of Code Modification - DLSS Streamline Lifetime
	m_bActiveThisFrame = false;
	CRendererCVars::s_DLSSDisplayWidth = CRendererCVars::s_DLSSDisplayHeight = 0;
	CRendererCVars::s_DLSSRenderWidth = CRendererCVars::s_DLSSRenderHeight = 0;

#if DLSS_SL_ENABLED
	if (!IsRequested() || displayWidth <= 0 || displayHeight <= 0)
	{
		if (m_lastMode > 0)
		{
			// On -> Off: drop the DLSS feature and output so the native path carries no DLSS memory.
			ReleaseResources(false);
		}
		m_lastMode = 0;
		return false;
	}

	const int mode = GetSelectedMode(); // Code Modification - DLSS Default Mode
	// Code Modification - DLSS Render Scale: A custom percentage of the current output re-queries the range too.
	const int scalePercent = GetCustomScalePercent(); // only with r_DLSS_QualityPreset 0
	if (mode != m_cachedMode || displayWidth != m_cachedDisplayWidth || displayHeight != m_cachedDisplayHeight || scalePercent != m_cachedScalePercent)
	// End of Code Modification - DLSS Render Scale
	{
		sl::DLSSOptions options{};
		options.mode = ToSLMode(mode);
		options.outputWidth = displayWidth;
		options.outputHeight = displayHeight;
		options.colorBuffersHDR = sl::Boolean::eFalse;
		sl::DLSSOptimalSettings settings{};
		const sl::Result res = g_sl.dlssGetOptimalSettings(options, settings);
		if (res != sl::Result::eOk || settings.optimalRenderWidth == 0 || settings.optimalRenderHeight == 0)
		{
			CryLogAlways("DLSS: slDLSSGetOptimalSettings failed for mode %d at %dx%d: %s", mode, displayWidth, displayHeight, sl::getResultAsStr(res));
			m_cachedMode = -1;
			return false;
		}

		m_cachedMode = mode;
		m_cachedDisplayWidth = displayWidth;
		m_cachedDisplayHeight = displayHeight;
		m_renderWidth = int(settings.optimalRenderWidth);
		m_renderHeight = int(settings.optimalRenderHeight);
		// Code Modification - DLSS Render Scale: r_DLSS_ScalePercent picks the input size as a percentage of the live
		// output (window) size, clamped to the dynamic range DLSS accepts for the selected mode.
		m_cachedScalePercent = scalePercent;
		if (scalePercent > 0)
		{
			const int wantW = std::max(1, displayWidth * scalePercent / 100);
			const int wantH = std::max(1, displayHeight * scalePercent / 100);
			const int minW = settings.renderWidthMin ? int(settings.renderWidthMin) : wantW;
			const int minH = settings.renderHeightMin ? int(settings.renderHeightMin) : wantH;
			const int maxW = settings.renderWidthMax ? int(settings.renderWidthMax) : wantW;
			const int maxH = settings.renderHeightMax ? int(settings.renderHeightMax) : wantH;
			m_renderWidth = crymath::clamp(wantW, minW, maxW);
			m_renderHeight = crymath::clamp(wantH, minH, maxH);
			if (m_renderWidth != wantW || m_renderHeight != wantH)
				CryLogAlways("DLSS: r_DLSS_ScalePercent %d%% (%dx%d) is outside the range of mode %d, clamped", scalePercent, wantW, wantH, mode);
			else
				CryLogAlways("DLSS: custom scale %d%% (r_DLSS_QualityPreset 0) -> render %dx%d", scalePercent, m_renderWidth, m_renderHeight);
		}
		// End of Code Modification - DLSS Render Scale
		m_bResetRequested = true;
		CryLogAlways("DLSS: mode %d -> render %dx%d, output %dx%d (dynamic range %ux%u..%ux%u)", mode, m_renderWidth, m_renderHeight,
		             displayWidth, displayHeight, settings.renderWidthMin, settings.renderHeightMin, settings.renderWidthMax, settings.renderHeightMax);
	}

	m_displayWidth = displayWidth;
	m_displayHeight = displayHeight;
	m_lastMode = mode;
	m_bActiveThisFrame = true;
	// Code Modification - DLSS Editor Viewports: Own jitter phase per viewport, and one mip bias for all editor contexts
	// (rounded to 1/8 so viewports of slightly different ratios do not rebuild the sampler states on every switch).
	if (m_bEditorSlot)
	{
		++m_jitterIndex;
		m_editorMipBias = floorf(GetMipBias() * 8.0f + 0.5f) / 8.0f;
		m_editorMipBiasFrame = gRenDev->GetRenderFrameID();
	}
	// End of Code Modification - DLSS Editor Viewports

	// Code Modification - DLSS HDR Evaluate: Back on the LDR evaluate (r_DLSS_HDR 0): drop the HDR output so the default
	// path keeps no extra allocation. Ray Reconstruction and Super Resolution hold separate NGX features; the one that
	// is not used this frame is freed (switching back re-creates it and resets the history).
	if (m_pHDROutputTarget && !IsHDREvaluateRequested())
	{
		m_retiredTextures.emplace_back(m_pHDROutputTarget, 0);
		m_pHDROutputTarget = nullptr;
	}
	if (m_bRRFeatureHeld && !IsRayReconstructionActive())
	{
		g_sl.freeResources(sl::kFeatureDLSS_RR, sl::ViewportHandle(m_currentViewportId));
		m_bRRFeatureHeld = false;
		m_bResetRequested = true;
	}
	// End of Code Modification - DLSS HDR Evaluate

	CRendererCVars::s_DLSSDisplayWidth = displayWidth;
	CRendererCVars::s_DLSSDisplayHeight = displayHeight;
	CRendererCVars::s_DLSSRenderWidth = m_renderWidth;
	CRendererCVars::s_DLSSRenderHeight = m_renderHeight;
	return true;
#else
	return false;
#endif
}

CTexture* CStreamlineDLSS::GetOutputTarget(int width, int height, ETEX_Format format)
{
	// Code Modification - DLSS Performance: A format change (r_DLSS_OutputCopy toggled) re-creates the output like a resize.
	if (m_pOutputTarget && (m_pOutputTarget->GetWidth() != width || m_pOutputTarget->GetHeight() != height ||
	                        m_pOutputTarget->GetDstFormat() != format))
	// End of Code Modification - DLSS Performance
	{
		// Code Modification - DLSS Streamline Lifetime: The DLSS feature keeps references to the native output; free it
		// first, otherwise the engine's deferred release finds an extra ref-count on "$DLSSOutput".
		ReleaseResources(false);
		// End of Code Modification - DLSS Streamline Lifetime
	}
	if (!m_pOutputTarget)
	{
		// R10G10B10A2 supports typed UAV stores everywhere and holds the display-referred phase 1 output.
		// Code Modification - DLSS Streamline Lifetime: A new name per generation, so a retired output that SL may still
		// reference is never found and resized by GetOrCreateRenderTarget.
		static uint32 s_outputGeneration = 0;
		char outputName[32];
		cry_sprintf(outputName, "$DLSSOutput_%u", s_outputGeneration++);
		// End of Code Modification - DLSS Streamline Lifetime
		m_pOutputTarget = CTexture::GetOrCreateRenderTarget(outputName, width, height, Clr_Transparent, eTT_2D,
		                                                    FT_NOMIPS | FT_DONT_STREAM | FT_USAGE_RENDERTARGET | FT_USAGE_UNORDERED_ACCESS, format); // Code Modification - DLSS Performance
		m_bResetRequested = true;
	}
	return CTexture::IsTextureExist(m_pOutputTarget) ? m_pOutputTarget : nullptr;
}

void CStreamlineDLSS::ReleaseResources(bool bImmediate)
{
	// Code Modification - DLSS Streamline Lifetime: Free the SL/NGX feature before the engine releases the output, so
	// no SL-held reference is left on the native resource when its deferred release runs.
#if DLSS_SL_ENABLED
	if (m_status == EStatus::Ready && g_sl.freeResources)
		g_sl.freeResources(sl::kFeatureDLSS, sl::ViewportHandle(m_currentViewportId)); // Code Modification - DLSS Editor Viewports
	// Code Modification - DLSS Ray Reconstruction
	if (m_status == EStatus::Ready && g_sl.freeResources && m_bRRFeatureHeld)
		g_sl.freeResources(sl::kFeatureDLSS_RR, sl::ViewportHandle(m_currentViewportId));
	m_bRRFeatureHeld = false;
	// End of Code Modification - DLSS Ray Reconstruction
#endif
	// Code Modification - DLSS HDR Evaluate: The HDR output follows the lifetime rules of the LDR output.
	if (m_pHDROutputTarget)
	{
		if (bImmediate)
		{
			SAFE_RELEASE(m_pHDROutputTarget);
		}
		else
		{
			m_retiredTextures.emplace_back(m_pHDROutputTarget, 0);
			m_pHDROutputTarget = nullptr;
		}
	}
	// End of Code Modification - DLSS HDR Evaluate
	if (bImmediate)
	{
		SAFE_RELEASE(m_pRetiredOutput);
		SAFE_RELEASE(m_pOutputTarget);
		// Code Modification - DLSS Editor Viewports: Renderer shutdown: every parked viewport goes too.
		for (SViewportSlot& slot : m_slots)
		{
#if DLSS_SL_ENABLED
			if (m_status == EStatus::Ready && g_sl.freeResources && slot.lastMode > 0)
				g_sl.freeResources(sl::kFeatureDLSS, sl::ViewportHandle(slot.viewportId));
#endif
			SAFE_RELEASE(slot.pOutputTarget);
			SAFE_RELEASE(slot.pRetiredOutput);
		}
		m_slots.clear();
		for (auto& retired : m_retiredTextures)
			SAFE_RELEASE(retired.first);
		m_retiredTextures.clear();
		// End of Code Modification - DLSS Editor Viewports
	}
	else if (m_pOutputTarget)
	{
		// Keep it alive until SL has dropped its reference (released in UpdateResolution). New outputs use another name.
		SAFE_RELEASE(m_pRetiredOutput);
		m_pRetiredOutput = m_pOutputTarget;
		m_pOutputTarget = nullptr;
		m_retiredFrames = 0;
	}
	// End of Code Modification - DLSS Streamline Lifetime
	m_bResetRequested = true;
}

// Code Modification - DLSS HDR Evaluate
bool CStreamlineDLSS::IsHDREvaluateRequested() const
{
	// Game context only: editor viewports keep the LDR evaluate (their overlays and previews expect it).
	return m_bActiveThisFrame && !m_bEditorSlot && CRendererCVars::CV_r_DLSS_HDR != 0;
}

CTexture* CStreamlineDLSS::GetHDROutputTarget(int width, int height)
{
	if (m_pHDROutputTarget && (m_pHDROutputTarget->GetWidth() != width || m_pHDROutputTarget->GetHeight() != height))
	{
		// SL may still reference the old output for a few frames: retire it instead of resizing it in place.
		m_retiredTextures.emplace_back(m_pHDROutputTarget, 0);
		m_pHDROutputTarget = nullptr;
	}
	if (!m_pHDROutputTarget)
	{
		static uint32 s_hdrGeneration = 0;
		char name[32];
		cry_sprintf(name, "$DLSSOutputHDR_%u", s_hdrGeneration++);
		// Same format as the scene HDR target, so the tone mapper reads DLSS output exactly like the native input.
		m_pHDROutputTarget = CTexture::GetOrCreateRenderTarget(name, width, height, Clr_Transparent, eTT_2D,
		                                                       FT_NOMIPS | FT_DONT_STREAM | FT_USAGE_RENDERTARGET | FT_USAGE_UNORDERED_ACCESS, eTF_R16G16B16A16F);
		m_bResetRequested = true;
	}
	return CTexture::IsTextureExist(m_pHDROutputTarget) ? m_pHDROutputTarget : nullptr;
}

void CStreamlineDLSS::TagHUDLessColor(CTexture* pColor)
{
#if DLSS_SL_ENABLED
	if (!m_bFrameGenRunning || !CTexture::IsTextureExist(pColor))
		return;
	uint32_t frameIndex = uint32_t(gRenDev->GetRenderFrameID());
	sl::FrameToken* pFrame = nullptr;
	if (g_sl.getNewFrameToken(pFrame, &frameIndex) != sl::Result::eOk || !pFrame)
		return;
	void* pCmdList = nullptr;
	void* pNative = nullptr;
	uint32 state = 0;
	#if (CRY_RENDERER_DIRECT3D >= 120)
	NCryDX12::CCommandList* pDX12CommandList = GetDeviceObjectFactory().GetCoreCommandList().GetDX12CommandList();
	NCryDX12::CResource& res = GetDX12Resource(pColor);
	const D3D12_RESOURCE_STATES srvState = D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE | D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE;
	pDX12CommandList->TrackResourceSRVUsage(res, srvState);
	pDX12CommandList->PendingResourceBarriers();
	pCmdList = pDX12CommandList->GetD3D12CommandList();
	pNative = res.GetD3D12Resource();
	state = uint32(srvState);
	#else
	pCmdList = gcpRendD3D->GetDeviceContext();
	pNative = pColor->GetDevTexture()->GetBaseTexture();
	#endif
	sl::Extent extent{ 0, 0, uint32_t(pColor->GetWidth()), uint32_t(pColor->GetHeight()) };
	sl::Resource hudlessRes(sl::ResourceType::eTex2d, pNative, state);
	sl::ResourceTag hudlessTag(&hudlessRes, sl::kBufferTypeHUDLessColor, sl::ResourceLifecycle::eOnlyValidNow, &extent);
	g_sl.setTagForFrame(*pFrame, MainViewport(), &hudlessTag, 1, pCmdList);
	#if (CRY_RENDERER_DIRECT3D >= 120)
	pDX12CommandList->SetResourceAndSamplerStateHeaps();
	#endif
	GetDeviceObjectFactory().GetCoreCommandList().Reset();
#endif
}
// End of Code Modification - DLSS HDR Evaluate

// Code Modification - DLSS Ray Reconstruction
bool CStreamlineDLSS::IsRayReconstructionActive() const
{
	return m_bRRReady && CRendererCVars::CV_r_DLSS_RR != 0 && IsHDREvaluateRequested();
}

void CStreamlineDLSS::SetRayReconstructionGuides(const SRRGuides& guides)
{
	m_rrGuides = guides;
	m_rrGuidesFrame = gRenDev->GetRenderFrameID();
}

bool CStreamlineDLSS::HasRayReconstructionGuidesThisFrame() const
{
	return m_rrGuidesFrame == gRenDev->GetRenderFrameID();
}
// End of Code Modification - DLSS Ray Reconstruction

Vec2 CStreamlineDLSS::GetJitterSample(uint32 frameCounter) const
{
	// DLSS guide: Halton(2,3) with at least 8 * (display/render)^2 phases so every output pixel receives samples.
	const float ratio = m_renderWidth > 0 ? float(m_displayWidth) / float(m_renderWidth) : 1.0f;
	const uint32 phases = std::max(8u, uint32(ceilf(8.0f * ratio * ratio)));
	const uint32 index = (frameCounter % phases) + 1; // Halton(0) is 0 for every base: skip it
	auto halton = [](uint32 i, uint32 base)
	{
		float f = 1.0f, r = 0.0f;
		while (i > 0)
		{
			f /= float(base);
			r += f * float(i % base);
			i /= base;
		}
		return r;
	};
	return Vec2(halton(index, 2) - 0.5f, halton(index, 3) - 0.5f);
}

// Code Modification - DLSS Present Fallback: A frame that was rendered with the DLSS jitter but presented without the
// DLSS output shows the raw jittered render: edges shake by up to half a render pixel every frame and nothing is
// antialiased. That used to happen without any log line (only evaluate errors were logged), so say why, throttled.
void CStreamlineDLSS::LogPresentFallback(int frameId, const char* reason)
{
	if (!reason)
		reason = m_lastFailure ? m_lastFailure : "unknown";
	if (frameId - m_lastFallbackLogFrame > 300 || reason != m_lastFallbackReason)
	{
		m_lastFallbackLogFrame = frameId;
		m_lastFallbackReason = reason;
		CryLogAlways("DLSS: frame %d presented without the DLSS output (%s); the jittered render size image is shown", frameId, reason);
	}
}

void CStreamlineDLSS::LogTrace(int frameId, const Vec2& jitterNDC, int renderWidth, int renderHeight) const
{
	// r_DLSS_Log 3: one line per evaluated frame, to compare the jitter phase and the history state of each viewport.
	if (CRendererCVars::CV_r_DLSS_Log >= 3)
		CryLogAlways("DLSS trace: frame %d viewport %u context %u jitter index %u jitter %.3f %.3f px render %dx%d", frameId, m_currentViewportId,
		             m_currentContextId, m_jitterIndex, jitterNDC.x * 0.5f * float(renderWidth), jitterNDC.y * 0.5f * float(renderHeight), renderWidth, renderHeight);
}
// End of Code Modification - DLSS Present Fallback

float CStreamlineDLSS::GetMipBias() const
{
	if (!m_bActiveThisFrame || m_displayWidth <= 0 || m_renderWidth <= 0)
		return 0.0f;
	// DLSS guide: log2(render width / display width) plus an offset (-1 recommended for DLSS).
	return log2f(float(m_renderWidth) / float(m_displayWidth)) + CRendererCVars::CV_r_DLSS_MipBiasOffset;
}

bool CStreamlineDLSS::Evaluate(CTexture* pColor, CTexture* pDepth, CTexture* pMotionVectors, CTexture* pOutput,
                               const SRenderViewInfo& viewInfo, const Vec2& jitterNDC, int frameId,
                               bool bHDR, const SRRGuides* pFallbackGuides)
{
#if DLSS_SL_ENABLED
	if (!m_bActiveThisFrame || !CTexture::IsTextureExist(pColor) || !CTexture::IsTextureExist(pDepth) ||
	    !CTexture::IsTextureExist(pMotionVectors) || !CTexture::IsTextureExist(pOutput))
	{
		m_lastFailure = "inputs missing"; // Code Modification - DLSS Present Fallback
		return false;
	}
	m_lastFailure = nullptr; // Code Modification - DLSS Present Fallback

	const int renderWidth = pColor->GetWidth();
	const int renderHeight = pColor->GetHeight();

	// History reset: explicit request, mode/preset/resolution change, skipped frames (loading, pause, Alt+Tab)
	// or a camera jump larger than r_DLSS_ResetDistance (teleport, cut).
	bool reset = m_bResetRequested || CRendererCVars::CV_r_DLSS_Reset != 0;
	// Code Modification - DLSS Editor Viewports: In the editor every open viewport advances the frame id, so a viewport
	// sees gaps of the number of viewports; only a longer pause (viewport hidden, editor idle) resets its history.
	const sl::ViewportHandle viewport(m_currentViewportId);
	if (m_bEditorSlot)
		reset |= (m_lastFrameId < 0) || (frameId - m_lastFrameId) < 1 || (frameId - m_lastFrameId) > 8;
	else
	// End of Code Modification - DLSS Editor Viewports
	reset |= (m_lastFrameId < 0) || (frameId - m_lastFrameId) != 1;
	reset |= (CRendererCVars::CV_r_DLSS_Preset * 100 + CRendererCVars::CV_r_DLSS_Model) != m_lastPreset; // preset or model family changed
	reset |= CRendererCVars::CV_r_DLSS_ResetDistance > 0.0f &&
	         viewInfo.cameraOrigin.GetDistance(m_lastCameraPos) > CRendererCVars::CV_r_DLSS_ResetDistance;
	// Code Modification - DLSS Ray Reconstruction: RR runs only on the HDR evaluate and needs its three guides; without
	// them the frame falls back to Super Resolution.
	const SRRGuides* pGuides = nullptr;
	if (bHDR && IsRayReconstructionActive())
	{
		const bool bRTGuides = m_rrGuidesFrame == gRenDev->GetRenderFrameID();
		pGuides = bRTGuides ? &m_rrGuides : pFallbackGuides;
		const bool bComplete = pGuides && CTexture::IsTextureExist(pGuides->pDiffuseAlbedo) && CTexture::IsTextureExist(pGuides->pSpecularAlbedo) &&
		                       CTexture::IsTextureExist(pGuides->pNormalRoughness);
		if (!bComplete)
			pGuides = nullptr;
		const int guideSource = pGuides ? (bRTGuides ? 1 : 0) : 2;
		if (guideSource != m_lastRRGuideSource)
		{
			m_lastRRGuideSource = guideSource;
			CryLogAlways("DLSS: Ray Reconstruction guides: %s", guideSource == 1 ? "ray tracing passes" : guideSource == 0 ? "G-buffer fallback (no hit distance)" :
			             "incomplete, Super Resolution used for this frame");
		}
	}
	const bool bRR = pGuides != nullptr;
	// End of Code Modification - DLSS Ray Reconstruction
	// Code Modification - DLSS HDR Evaluate: LDR, HDR and RR inputs are not interchangeable histories.
	const int hdrMode = bRR ? 2 : (bHDR ? 1 : 0);
	reset |= hdrMode != m_lastHDRMode;
	if (hdrMode != m_lastHDRMode && CRendererCVars::CV_r_DLSS_Log)
		CryLogAlways("DLSS: evaluate input %s", hdrMode == 2 ? "HDR, Ray Reconstruction" : hdrMode == 1 ? "HDR (before tone mapping)" : "LDR (after tone mapping)");
	m_lastHDRMode = hdrMode;
	// End of Code Modification - DLSS HDR Evaluate
	if (CRendererCVars::CV_r_DLSS_Reset == 1)
		CRendererCVars::CV_r_DLSS_Reset = 0; // one-shot
	m_bResetRequested = false;
	LogTrace(frameId, jitterNDC, renderWidth, renderHeight); // Code Modification - DLSS Present Fallback
	m_lastFrameId = frameId;
	m_lastPreset = CRendererCVars::CV_r_DLSS_Preset * 100 + CRendererCVars::CV_r_DLSS_Model;
	m_lastCameraPos = viewInfo.cameraOrigin;

	// Code Modification - DLSS Reflex and Frame Generation: The SL frame index is the render frame id, the index the
	// Reflex/PCL markers and the present use, so DLSS-G finds these constants and tags for the frame it presents.
	uint32_t frameIndex = uint32_t(gRenDev->GetRenderFrameID());
	// End of Code Modification - DLSS Reflex and Frame Generation
	sl::FrameToken* pFrame = nullptr;
	if (g_sl.getNewFrameToken(pFrame, &frameIndex) != sl::Result::eOk || !pFrame)
	{
		m_lastFailure = "slGetNewFrameToken failed"; // Code Modification - DLSS Present Fallback
		return false;
	}

	// Common constants ---------------------------------------------------------------------------------------
	sl::Constants consts{};
	const Matrix44A& proj = viewInfo.unjitteredProjMatrix;
	ToSL(proj, consts.cameraViewToClip);
	ToSL(Matrix44A(proj.GetInverted()), consts.clipToCameraView);
	ToSL(Matrix44A(IDENTITY), consts.clipToLensClip);

	// clip(current) -> clip(previous): inverse(view * proj) * prevView * proj, all without jitter.
	const Matrix44A viewProj = viewInfo.viewMatrix * proj;
	// Code Modification - DLSS Editor Viewports: The viewport's own previous camera (same one the motion vectors used).
	SRenderViewInfo viewportInfo = viewInfo;
	AdjustPreviousView(viewportInfo);
	const Matrix44A prevViewProj = viewportInfo.prevCameraMatrix * proj;
	// End of Code Modification - DLSS Editor Viewports
	const Matrix44A clipToPrevClip = viewProj.GetInverted() * prevViewProj;
	ToSL(clipToPrevClip, consts.clipToPrevClip);
	ToSL(Matrix44A(clipToPrevClip.GetInverted()), consts.prevClipToClip);

	// jitterNDC was added to proj.m20/m21; convert to pixels. Bit 0 of r_DLSS_JitterSign flips X, bit 1 flips Y.
	// Code Modification - DLSS Jitter Sign: In the row-vector projection clip.w is -z, so adding the offset to m20/m21
	// moves the image by -offset in NDC: -x in pixels, and +y in pixels (NDC +y is up, pixel +y is down). DLSS wants that
	// pixel shift, hence the default 1 (flip X only); the former default 2 gave DLSS the opposite shift on both axes.
	// End of Code Modification - DLSS Jitter Sign
	Vec2 jitterPixels(jitterNDC.x * 0.5f * float(renderWidth), jitterNDC.y * 0.5f * float(renderHeight));
	if (CRendererCVars::CV_r_DLSS_JitterSign & 1) jitterPixels.x = -jitterPixels.x;
	if (CRendererCVars::CV_r_DLSS_JitterSign & 2) jitterPixels.y = -jitterPixels.y;
	consts.jitterOffset = sl::float2(jitterPixels.x, jitterPixels.y);

	// The motion vector pass writes previous UV - current UV, i.e. already normalized to the screen.
	consts.mvecScale = sl::float2(1.0f, 1.0f);
	consts.cameraPinholeOffset = sl::float2(0.0f, 0.0f);
	consts.cameraPos = sl::float3(viewInfo.cameraOrigin.x, viewInfo.cameraOrigin.y, viewInfo.cameraOrigin.z);
	consts.cameraRight = sl::float3(viewInfo.cameraVX.x, viewInfo.cameraVX.y, viewInfo.cameraVX.z);
	consts.cameraUp = sl::float3(viewInfo.cameraVY.x, viewInfo.cameraVY.y, viewInfo.cameraVY.z);
	consts.cameraFwd = sl::float3(viewInfo.cameraVZ.x, viewInfo.cameraVZ.y, viewInfo.cameraVZ.z);
	consts.cameraNear = viewInfo.nearClipPlane;
	consts.cameraFar = viewInfo.farClipPlane;
	consts.cameraFOV = viewInfo.pCamera ? viewInfo.pCamera->GetFov() : DEG2RAD(60.0f);
	consts.cameraAspectRatio = float(renderWidth) / float(std::max(renderHeight, 1));
	consts.depthInverted = (viewInfo.flags & SRenderViewInfo::eFlags_ReverseDepth) ? sl::Boolean::eTrue : sl::Boolean::eFalse;
	consts.cameraMotionIncluded = sl::Boolean::eTrue;
	consts.motionVectors3D = sl::Boolean::eFalse;
	consts.reset = reset ? sl::Boolean::eTrue : sl::Boolean::eFalse;
	consts.motionVectorsJittered = sl::Boolean::eFalse;
	consts.motionVectorsDilated = sl::Boolean::eFalse;

	if (g_sl.setConstants(consts, *pFrame, viewport) != sl::Result::eOk) // Code Modification - DLSS Editor Viewports
	{
		m_lastFailure = "slSetConstants failed"; // Code Modification - DLSS Present Fallback
		return false;
	}

	// Options ------------------------------------------------------------------------------------------------
	sl::DLSSOptions options{};
	// Code Modification - DLSS Toggle Race: Use the mode UpdateResolution chose for this frame. Re-reading the CVars here
	// sees r_DLSS_Enable 0 when it is switched off between the two calls and asks SL to evaluate with eOff
	// ("evaluate failed: eErrorInvalidIntegration"); the frame was already set up for DLSS and finishes with it.
	options.mode = ToSLMode(m_cachedMode);
	// End of Code Modification - DLSS Toggle Race
	options.outputWidth = pOutput->GetWidth();
	options.outputHeight = pOutput->GetHeight();
	// Phase 1 evaluates after tone mapping and the LDR composition (see the report), so the input is display-referred.
	// Code Modification - DLSS HDR Evaluate: With r_DLSS_HDR 1 the input is the scene-referred HDR target. The engine
	// computes its exposure inside the tone mapping shader (no exposure texture exists), so DLSS measures its own.
	options.colorBuffersHDR = bHDR ? sl::Boolean::eTrue : sl::Boolean::eFalse;
	options.useAutoExposure = bHDR ? sl::Boolean::eTrue : sl::Boolean::eFalse;
	// End of Code Modification - DLSS HDR Evaluate
	// Code Modification - DLSS Preset Per Mode: r_DLSS_Preset >= 0 forces one preset on every mode (testing; 0 is the
	// runtime default). The default -1 follows NVIDIA's recommended preset per mode for the r_DLSS_Model family: the
	// DLSS 4.5 Performance/Ultra Performance models (M, L) are tuned for low input resolutions and trade away detail and
	// stability at the higher input resolutions of DLAA/Quality/Balanced, where the DLSS 4 transformer (K) is recommended.
	sl::DLSSPreset highResolutionPreset = sl::DLSSPreset::eDefault; // DLAA, Ultra Quality, Quality, Balanced
	sl::DLSSPreset performancePreset = sl::DLSSPreset::eDefault;
	sl::DLSSPreset ultraPerformancePreset = sl::DLSSPreset::eDefault;
	if (CRendererCVars::CV_r_DLSS_Preset >= 0)
	{
		highResolutionPreset = performancePreset = ultraPerformancePreset = ToSLPreset(CRendererCVars::CV_r_DLSS_Preset);
	}
	else
	{
		switch (CRendererCVars::CV_r_DLSS_Model)
		{
		case 3:  // DLSS 3 (CNN) uses one preset for every mode
		         highResolutionPreset = performancePreset = ultraPerformancePreset = sl::DLSSPreset::ePresetE; break;
		case 4:  // DLSS 4.5 (the latest DLSS 4.x model)
		case 45: // accepted alias
		         highResolutionPreset = sl::DLSSPreset::ePresetK;
		         // Code Modification - DLSS Performance Preset Cost: M made Performance slower than native at 4K on an
		         // RTX 5070: its evaluate cost 2.82 ms against 2.03 ms for K (hidden 4K harness, same frame), more than the
		         // 1080p input saves. K keeps Performance below native where the scene is GPU-bound (r_GI -1 case).
		         // r_DLSS_Preset 13 still selects M.
		         performancePreset = sl::DLSSPreset::ePresetK;
		         // End of Code Modification - DLSS Performance Preset Cost
		         ultraPerformancePreset = sl::DLSSPreset::ePresetL; break;
		default: break; // runtime default for every mode
		}
	}
	options.dlaaPreset = options.ultraQualityPreset = options.qualityPreset = options.balancedPreset = highResolutionPreset;
	options.performancePreset = performancePreset;
	options.ultraPerformancePreset = ultraPerformancePreset;
	// The preset the runtime uses for the mode of this frame (logged below).
	const sl::DLSSPreset preset = options.mode == sl::DLSSMode::eMaxPerformance ? performancePreset :
	                              options.mode == sl::DLSSMode::eUltraPerformance ? ultraPerformancePreset : highResolutionPreset;
	// End of Code Modification - DLSS Preset Per Mode
	// Code Modification - DLSS Ray Reconstruction: RR takes its own options (same mode/output, HDR, packed normal +
	// roughness and the camera matrices that bring the world-space normals into view space).
	if (bRR)
	{
		sl::DLSSDOptions rrOptions{};
		rrOptions.mode = options.mode;
		rrOptions.outputWidth = options.outputWidth;
		rrOptions.outputHeight = options.outputHeight;
		rrOptions.colorBuffersHDR = sl::Boolean::eTrue;
		rrOptions.normalRoughnessMode = sl::DLSSDNormalRoughnessMode::ePacked;
		ToSL(viewInfo.viewMatrix, rrOptions.worldToCameraView);
		ToSL(Matrix44A(viewInfo.viewMatrix.GetInverted()), rrOptions.cameraViewToWorld);
		if (g_sl.dlssdSetOptions(viewport, rrOptions) != sl::Result::eOk)
		{
			m_lastFailure = "slDLSSDSetOptions failed"; // Code Modification - DLSS Present Fallback
			return false;
		}
	}
	else
	// End of Code Modification - DLSS Ray Reconstruction
	if (g_sl.dlssSetOptions(viewport, options) != sl::Result::eOk) // Code Modification - DLSS Editor Viewports
	{
		m_lastFailure = "slDLSSSetOptions failed"; // Code Modification - DLSS Present Fallback
		return false;
	}
	// Code Modification - DLSS Model Generation: SL exposes no query for the preset NGX finally applies, so log the
	// request on every change; the NVIDIA on-screen DLSS indicator (NGX registry setting) shows the effective one.
	// Code Modification - DLSS Preset Per Mode: Log the letter applied to the current mode, not only the enum value.
	const int presetKey = int(options.mode) * 1000 + int(preset);
	if (presetKey != m_lastLoggedPresetKey)
	{
		m_lastLoggedPresetKey = presetKey;
		const int presetValue = int(preset);
		const char presetLetter = presetValue > 0 && presetValue <= 26 ? char('A' + presetValue - 1) : '-';
		CryLogAlways("DLSS: applied preset %c (%d, %s) for SL mode %d, r_DLSS_Model %d, r_DLSS_Preset %d",
		             presetLetter, presetValue, presetValue == 0 ? "runtime default" : CRendererCVars::CV_r_DLSS_Preset >= 0 ? "forced" : "recommended for the mode",
		             int(options.mode), CRendererCVars::CV_r_DLSS_Model, CRendererCVars::CV_r_DLSS_Preset);
	}
	// End of Code Modification - DLSS Preset Per Mode
	// End of Code Modification - DLSS Model Generation

	// Resources ----------------------------------------------------------------------------------------------
	const DXGI_FORMAT depthSrvFormat = DeviceFormats::ConvertToDepthOnly(DeviceFormats::ConvertFromTexFormat(pDepth->GetDstFormat()));
	sl::Extent renderExtent{ 0, 0, uint32_t(renderWidth), uint32_t(renderHeight) };
	sl::Extent outputExtent{ 0, 0, uint32_t(pOutput->GetWidth()), uint32_t(pOutput->GetHeight()) };

	void* pCmdList = nullptr;
	void* pNativeColor = nullptr;
	void* pNativeDepth = nullptr;
	void* pNativeMV = nullptr;
	void* pNativeOut = nullptr;
	uint32 colorState = 0, depthState = 0, mvState = 0, outState = 0;

	#if (CRY_RENDERER_DIRECT3D >= 120)
	CDeviceCommandListRef coreCommandList = GetDeviceObjectFactory().GetCoreCommandList();
	NCryDX12::CCommandList* pDX12CommandList = coreCommandList.GetDX12CommandList();
	NCryDX12::CResource& color = GetDX12Resource(pColor);
	NCryDX12::CResource& depth = GetDX12Resource(pDepth);
	NCryDX12::CResource& mv = GetDX12Resource(pMotionVectors);
	NCryDX12::CResource& out = GetDX12Resource(pOutput);

	// Native work bypasses the engine's resource sets: announce reads/writes so the scheduler issues the barriers
	// and keeps the resources alive, then report the exact states to SL (mandatory on D3D12).
	const D3D12_RESOURCE_STATES srvState = D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE | D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE;
	const D3D12_RESOURCE_STATES depthReadState = D3D12_RESOURCE_STATE_DEPTH_READ | D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE | D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE;
	pDX12CommandList->TrackResourceSRVUsage(color, srvState);
	pDX12CommandList->TrackResourceSRVUsage(depth, depthReadState);
	pDX12CommandList->TrackResourceSRVUsage(mv, srvState);
	pDX12CommandList->TrackResourceUsage(out, D3D12_RESOURCE_STATE_UNORDERED_ACCESS, CMDTYPE_ANY, CMDTYPE_WRITE);
	pDX12CommandList->PendingResourceBarriers();

	pCmdList = pDX12CommandList->GetD3D12CommandList();
	pNativeColor = color.GetD3D12Resource();
	pNativeDepth = depth.GetD3D12Resource();
	pNativeMV = mv.GetD3D12Resource();
	pNativeOut = out.GetD3D12Resource();
	colorState = mvState = uint32(srvState);
	depthState = uint32(depthReadState);
	outState = uint32(D3D12_RESOURCE_STATE_UNORDERED_ACCESS);
	#else
	// D3D11: SL works on the immediate context; resource states must be 0.
	pCmdList = gcpRendD3D->GetDeviceContext();
	pNativeColor = pColor->GetDevTexture()->GetBaseTexture();
	pNativeDepth = pDepth->GetDevTexture()->GetBaseTexture();
	pNativeMV = pMotionVectors->GetDevTexture()->GetBaseTexture();
	pNativeOut = pOutput->GetDevTexture()->GetBaseTexture();
	#endif

	sl::Resource colorRes(sl::ResourceType::eTex2d, pNativeColor, colorState);
	sl::Resource depthRes(sl::ResourceType::eTex2d, pNativeDepth, depthState);
	depthRes.nativeFormat = uint32(depthSrvFormat); // the engine depth is typeless; tell SL how to view it
	sl::Resource mvRes(sl::ResourceType::eTex2d, pNativeMV, mvState);
	sl::Resource outRes(sl::ResourceType::eTex2d, pNativeOut, outState);

	// Code Modification - DLSS Performance: r_DLSS_TagLifecycle 1 tags the evaluate resources as valid until the evaluate,
	// which they are (the evaluate is recorded below on the same command list), so SL does not copy them. DLSS-G reads
	// depth and motion vectors again at present, so frames with Frame Generation keep the original lifecycle.
	const sl::ResourceLifecycle evalLifecycle = (CRendererCVars::CV_r_DLSS_TagLifecycle == 1 && !m_bFrameGenRunning) ?
	                                            sl::ResourceLifecycle::eValidUntilEvaluate : sl::ResourceLifecycle::eOnlyValidNow;
	// End of Code Modification - DLSS Performance
	// Code Modification - DLSS Ray Reconstruction: Up to five guides after the four common tags.
	sl::ResourceTag tags[9] =
	{
		sl::ResourceTag(&colorRes, sl::kBufferTypeScalingInputColor, evalLifecycle, &renderExtent), // Code Modification - DLSS Performance
		sl::ResourceTag(&outRes, sl::kBufferTypeScalingOutputColor, evalLifecycle, &outputExtent),  // Code Modification - DLSS Performance
		sl::ResourceTag(&depthRes, sl::kBufferTypeDepth, evalLifecycle, &renderExtent),             // Code Modification - DLSS Performance
		sl::ResourceTag(&mvRes, sl::kBufferTypeMotionVectors, evalLifecycle, &renderExtent),        // Code Modification - DLSS Performance
	};
	uint32 numTags = 4;
	sl::Resource guideRes[5];
	if (bRR)
	{
		const std::pair<CTexture*, sl::BufferType> guides[] =
		{
			{ pGuides->pDiffuseAlbedo,     sl::kBufferTypeAlbedo },
			{ pGuides->pSpecularAlbedo,    sl::kBufferTypeSpecularAlbedo },
			{ pGuides->pNormalRoughness,   sl::kBufferTypeNormalRoughness },
			{ pGuides->pSpecHitDistance,   sl::kBufferTypeSpecularHitDistance },
			{ pGuides->pSpecMotionVectors, sl::kBufferTypeSpecularMotionVectors },
		};
		for (const auto& guide : guides)
		{
			if (!CTexture::IsTextureExist(guide.first))
				continue;
			const uint32 slot = numTags - 4;
		#if (CRY_RENDERER_DIRECT3D >= 120)
			NCryDX12::CResource& res = GetDX12Resource(guide.first);
			pDX12CommandList->TrackResourceSRVUsage(res, srvState);
			guideRes[slot] = sl::Resource(sl::ResourceType::eTex2d, res.GetD3D12Resource(), uint32(srvState));
		#else
			guideRes[slot] = sl::Resource(sl::ResourceType::eTex2d, guide.first->GetDevTexture()->GetBaseTexture(), 0);
		#endif
			tags[numTags++] = sl::ResourceTag(&guideRes[slot], guide.second, evalLifecycle, &renderExtent); // Code Modification - DLSS Performance
		}
	#if (CRY_RENDERER_DIRECT3D >= 120)
		pDX12CommandList->PendingResourceBarriers();
	#endif
	}
	// End of Code Modification - DLSS Ray Reconstruction

	bool ok = g_sl.setTagForFrame(*pFrame, viewport, tags, numTags, pCmdList) == sl::Result::eOk; // Code Modification - DLSS Editor Viewports
	sl::Result evalResult = sl::Result::eErrorInvalidParameter;
	if (ok)
	{
		const sl::BaseStructure* inputs[] = { &viewport }; // Code Modification - DLSS Editor Viewports
		// Code Modification - DLSS Ray Reconstruction: RR replaces SR; the feature not used keeps no NGX resources.
		evalResult = g_sl.evaluateFeature(bRR ? sl::kFeatureDLSS_RR : sl::kFeatureDLSS, *pFrame, inputs, CRY_ARRAY_COUNT(inputs), pCmdList);
		// Code Modification - DLSS Editor Viewports: eWarnOutOfVRAM is a warning: SL evaluated and wrote the output, it only
		// reports that the process is above its VRAM budget (common in the editor with other GPU applications open).
		// Treating it as a failure discarded the DLSS output and presented the raw jittered render-size image instead,
		// which made every edge shake and look aliased (r_AntialiasingModeEditor had no say, since DLSS owns the AA).
		ok = evalResult == sl::Result::eOk || evalResult == sl::Result::eWarnOutOfVRAM;
		if (evalResult == sl::Result::eWarnOutOfVRAM)
		{
			static int s_lastVRAMWarningFrame = -100000;
			if (frameId - s_lastVRAMWarningFrame > 3000)
			{
				s_lastVRAMWarningFrame = frameId;
				CryLogAlways("DLSS: evaluate warning: %s (above the VRAM budget; the output is still used)", sl::getResultAsStr(evalResult));
			}
		}
		// End of Code Modification - DLSS Editor Viewports
		// Code Modification - DLSS Ray Reconstruction Failure: sl.dlss_d can report support and still fail every evaluate
		// (seen on D3D11: eErrorExceptionHandler). Retrying would alternate HDR RR and the LDR fallback each frame, resetting
		// the history every frame and stalling on the plugin's exception handling, so RR is turned off for this session and
		// the next frames use HDR Super Resolution.
		if (!ok && bRR)
		{
			CryLogAlways("DLSS: Ray Reconstruction disabled for this session after an evaluate failure (%s); Super Resolution is used",
			             sl::getResultAsStr(evalResult));
			m_bRRReady = false;
		}
		// End of Code Modification - DLSS Ray Reconstruction Failure
		if (ok && bRR && m_bSRFeatureHeld)
		{
			g_sl.freeResources(sl::kFeatureDLSS, viewport);
			m_bSRFeatureHeld = false;
		}
		(bRR ? m_bRRFeatureHeld : m_bSRFeatureHeld) = true;
		// End of Code Modification - DLSS Ray Reconstruction
	}
	// Code Modification - DLSS Reflex and Frame Generation: The DLSS output is the scene without UI (it is drawn into the
	// back buffer afterwards), i.e. the HUD-less color DLSS-G uses to keep the UI from being interpolated. It has the
	// back buffer size. Tagged after the evaluate on the same command list, so SL's copy (eOnlyValidNow) sees this
	// frame's image; depth and motion vectors are already tagged above with the same lifecycle.
	// Code Modification - DLSS Reflex and Frame Generation: gates FG (inputs flowing); the streak makes FG wait for 8 consecutive evaluated frames.
	if (ok)
	{
		m_evaluateStreak = (int(frameIndex) == m_lastEvaluatedFrame + 1) ? m_evaluateStreak + 1 : 1;
		m_lastEvaluatedFrame = int(frameIndex);
	}
	// End of Code Modification - DLSS Reflex and Frame Generation
	// Code Modification - DLSS Editor Viewports: This viewport's camera becomes its previous camera for its next frame.
	if (ok && m_bEditorSlot)
	{
		m_prevView = viewInfo.viewMatrix;
		m_bHasPrevView = true;
	}
	// End of Code Modification - DLSS Editor Viewports
	if (ok && m_bFrameGenRunning && !bHDR) // Code Modification - DLSS HDR Evaluate: HDR output is pre-tone-mapping, see TagHUDLessColor
	{
		sl::Resource hudlessRes(sl::ResourceType::eTex2d, pNativeOut, outState);
		sl::ResourceTag hudlessTag(&hudlessRes, sl::kBufferTypeHUDLessColor, sl::ResourceLifecycle::eOnlyValidNow, &outputExtent);
		g_sl.setTagForFrame(*pFrame, MainViewport(), &hudlessTag, 1, pCmdList);
	}
	// End of Code Modification - DLSS Reflex and Frame Generation

	#if (CRY_RENDERER_DIRECT3D >= 120)
	// SL bound its own heaps, root signature and pipeline: give the engine heaps back and force a full rebind.
	pDX12CommandList->SetResourceAndSamplerStateHeaps();
	#endif
	GetDeviceObjectFactory().GetCoreCommandList().Reset();

	if (!ok)
	{
		m_lastFailure = "evaluate failed"; // Code Modification - DLSS Present Fallback
		static int s_lastLoggedFrame = -1000;
		if (frameId - s_lastLoggedFrame > 300)
		{
			s_lastLoggedFrame = frameId;
			CryLogAlways("DLSS: evaluate failed: %s", sl::getResultAsStr(evalResult));
		}
	}
	else if (CRendererCVars::CV_r_DLSS_Log && reset)
	{
		CryLogAlways("DLSS: history reset at frame %d (render %dx%d -> %dx%d, jitter %.3f %.3f px)", frameId, renderWidth, renderHeight,
		             pOutput->GetWidth(), pOutput->GetHeight(), jitterPixels.x, jitterPixels.y);
		// Code Modification - DLSS Editor Viewports: Which viewport, so several editor viewports can be told apart.
		if (m_bEditorSlot)
			CryLogAlways("DLSS: editor viewport %u (display context %u) render %dx%d -> output %dx%d", m_currentViewportId, m_currentContextId,
			             renderWidth, renderHeight, pOutput->GetWidth(), pOutput->GetHeight());
		// End of Code Modification - DLSS Editor Viewports
	}
	return ok;
#else
	return false;
#endif
}
// Code Modification - DLSS Reflex and Frame Generation: Reflex (latency markers + sleep) and DLSS-G (Frame Generation).
//
// Why it is built this way:
//  - DLSS-G requires SL Reflex: the PCL markers tell it which frame index is presented, so it can pick that frame's
//    constants and tags. Present markers are therefore emitted on the thread that really calls Present (the DX12
//    submission thread), not when the render thread queues the present.
//  - With r_DLSS_Reflex 0 and FG off no marker or sleep is issued, so the frame loop is the original one.
//  - DLSS-G is loaded only when r_DLSS_FG is not 0 at boot (see r_DLSS_FG); the queue/swap chain hooks below are only
//    used in that case.
void CStreamlineDLSS::InitLatencyAndFrameGen(const void* pAdapterInfo)
{
#if DLSS_SL_ENABLED
	const sl::AdapterInfo& adapter = *static_cast<const sl::AdapterInfo*>(pAdapterInfo);
	m_bReflexReady = false;
	m_bFrameGenReady = false;
	if (m_bReflexLoaded)
	{
		const sl::Result reflexRes = g_sl.isFeatureSupported(sl::kFeatureReflex, adapter);
		const sl::Result pclRes = g_sl.isFeatureSupported(sl::kFeaturePCL, adapter);
		bool ok = reflexRes == sl::Result::eOk && pclRes == sl::Result::eOk;
		ok = ok && ResolveFeatureFunction(sl::kFeatureReflex, "slReflexSetOptions", g_sl.reflexSetOptions);
		ok = ok && ResolveFeatureFunction(sl::kFeatureReflex, "slReflexSleep", g_sl.reflexSleep);
		ok = ok && ResolveFeatureFunction(sl::kFeaturePCL, "slPCLSetMarker", g_sl.pclSetMarker);
		m_bReflexReady = ok;
		CryLogAlways("DLSS: Reflex %s (reflex: %s, pcl: %s)", ok ? "ready" : "unavailable", sl::getResultAsStr(reflexRes), sl::getResultAsStr(pclRes));
		if (ok)
		{
			// SL requires one slReflexSetOptions call even while Reflex stays off.
			sl::ReflexOptions options{};
			g_sl.reflexSetOptions(options);
			m_lastReflexKey = 0;
		}
	}
	if (m_bFrameGenLoaded)
	{
		const sl::Result res = g_sl.isFeatureSupported(sl::kFeatureDLSS_G, adapter);
		bool ok = res == sl::Result::eOk && m_bReflexReady;
		ok = ok && ResolveFeatureFunction(sl::kFeatureDLSS_G, "slDLSSGSetOptions", g_sl.dlssgSetOptions);
		ok = ok && ResolveFeatureFunction(sl::kFeatureDLSS_G, "slDLSSGGetState", g_sl.dlssgGetState);
		m_bFrameGenReady = ok;
		CryLogAlways("DLSS: Frame Generation %s (%s%s)", ok ? "ready" : "unavailable", sl::getResultAsStr(res), m_bReflexReady ? "" : ", Reflex missing");
	}
#endif
}

void CStreamlineDLSS::UpdateLatencyAndFrameGen()
{
#if DLSS_SL_ENABLED
	if (m_status != EStatus::Ready)
		return;

	// Frame Generation ---------------------------------------------------------------------------------------------
	// Code Modification - DLSS Frame Generation Values: 1 (1x) is handled exactly like 0, so it can never select 2x.
	const int requested = IsFrameGenValue(CRendererCVars::CV_r_DLSS_FG) ? CRendererCVars::CV_r_DLSS_FG : 0;
	// End of Code Modification - DLSS Frame Generation Values
	bool bFrameGen = false;
	if (requested != 0 && !m_bFrameGenReady)
	{
		if (!m_bFrameGenWarned)
			CryLogAlways("DLSS: r_DLSS_FG %d ignored: %s", requested, m_bFrameGenLoaded ? "DLSS-G is not supported here" : "DLSS-G was not loaded at boot (needs D3D12, the game, r_DLSS_FG_Preload 1 or r_DLSS_FG 2/3/4/-1 at boot); restart required"); // Code Modification - DLSS Frame Generation Preload
		m_bFrameGenWarned = true;
	}
	else if (requested == 0)
		m_bFrameGenWarned = false;

	if (m_bFrameGenReady)
	{
		if (m_frameGenMax == 0 || m_lastFrameGenKey < 0)
		{
			// Multi-frame support is only reported once the swap chain exists; query until it is known.
			sl::DLSSGState state{};
			if (g_sl.dlssgGetState(MainViewport(), state, nullptr) == sl::Result::eOk && state.numFramesToGenerateMax > 0)
			{
				m_frameGenMax = int(state.numFramesToGenerateMax) + 1;
				m_bDynamicFrameGen = state.bIsDynamicMFGSupported == sl::Boolean::eTrue;
				CryLogAlways("DLSS: Frame Generation up to %dx, dynamic %s, VSync support %s, status 0x%x", m_frameGenMax,
				             m_bDynamicFrameGen ? "yes" : "no", state.bIsVsyncSupportAvailable == sl::Boolean::eTrue ? "yes" : "no", unsigned(state.status));
			}
		}

		// DLSS-G must be off while its inputs are not produced (DLSS not active: loading, menus without a scene, editor
		// paths) and for the frame in which the back buffer changes size (NVIDIA guide, sections 5.2 and 12).
		const bool bResized = m_displayWidth != m_lastFrameGenDisplayWidth || m_displayHeight != m_lastFrameGenDisplayHeight;
		m_lastFrameGenDisplayWidth = m_displayWidth;
		m_lastFrameGenDisplayHeight = m_displayHeight;
		const bool bInGame = gEnv->pSystem->GetSystemGlobalState() == ESYSTEM_GLOBAL_STATE_RUNNING; // precache/loading frames froze DX12 with FG on from boot
		// The previous frame must have delivered constants and tags: FG switched on during loading (before the first
		// DLSS evaluate) or kept on after the last one (quit) makes DLSS-G present frames without inputs.
		const bool bInputsFlowing = (gRenDev->GetRenderFrameID() - m_lastEvaluatedFrame) <= 1 && m_evaluateStreak >= 8;
		bFrameGen = requested != 0 && m_bActiveThisFrame && !bResized && bInGame && bInputsFlowing;

		sl::DLSSGOptions options{};
		options.flags = sl::DLSSGFlags::eRetainResourcesWhenOff; // short pauses (loading, resize) do not reallocate
		options.mode = sl::DLSSGMode::eOff;
		if (bFrameGen)
		{
			const int maxGenerated = std::max(1, m_frameGenMax - 1);
			if (requested < 0 && m_bDynamicFrameGen)
			{
				options.mode = sl::DLSSGMode::eDynamic;
				options.numFramesToGenerate = uint32_t(maxGenerated);
				options.dynamicTargetFrameRate = std::max(0.0f, CRendererCVars::CV_r_DLSS_FG_TargetFPS);
			}
			else
			{
				// -1 without dynamic support falls back to the highest fixed multiplier.
				options.mode = sl::DLSSGMode::eOn;
				options.numFramesToGenerate = uint32_t(requested < 0 ? maxGenerated : crymath::clamp(requested - 1, 1, maxGenerated));
			}
		}
		const int key = int(options.mode) * 100000 + int(options.numFramesToGenerate) * 10000 + int(options.dynamicTargetFrameRate);
		if (key != m_lastFrameGenKey)
		{
			CryAutoCriticalSection lock(m_frameGenLock); // also set from the presenting thread (OnPresent)
			const sl::Result res = g_sl.dlssgSetOptions(MainViewport(), options);
			CryLogAlways("DLSS: Frame Generation %s (r_DLSS_FG %d, %u generated per rendered frame, target %.1f fps): %s",
			             options.mode == sl::DLSSGMode::eOff ? "off" : options.mode == sl::DLSSGMode::eDynamic ? "dynamic" : "on",
			             requested, options.mode == sl::DLSSGMode::eOff ? 0u : options.numFramesToGenerate, options.dynamicTargetFrameRate, sl::getResultAsStr(res));
			m_lastFrameGenKey = key;
		}

		// Switched off by the user: free the DLSS-G memory a few frames later (presents queued on the submission thread
		// still belong to it). Transient offs keep the resources (eRetainResourcesWhenOff).
		if (bFrameGen)
		{
			m_bFrameGenHeld = true;
			m_frameGenFreeDelay = 4;
		}
		else if (requested == 0 && m_bFrameGenHeld && --m_frameGenFreeDelay <= 0)
		{
			g_sl.freeResources(sl::kFeatureDLSS_G, MainViewport());
			m_bFrameGenHeld = false;
			CryLogAlways("DLSS: Frame Generation resources released");
		}
	}
	m_bFrameGenRunning = bFrameGen;
	// Code Modification - DLSS Presented Frame Rate: OnPresent stops measuring with the markers, so clear it here too.
	if (!bFrameGen)
		CRendererCVars::CV_r_DLSS_PresentedFPS = CRendererCVars::CV_r_DLSS_RenderedFPS = 0.0f;
	// End of Code Modification - DLSS Presented Frame Rate

	// Reflex ---------------------------------------------------------------------------------------------------------
	if (m_bReflexReady)
	{
		// DLSS-G needs Reflex on: force at least "on" while it runs.
		const int mode = bFrameGen ? std::max(1, crymath::clamp(CRendererCVars::CV_r_DLSS_Reflex, 0, 2)) : crymath::clamp(CRendererCVars::CV_r_DLSS_Reflex, 0, 2);
		const bool bMarkers = mode > 0;
		const int fpsLimit = bMarkers ? crymath::clamp(CRendererCVars::CV_r_DLSS_ReflexFPSLimit, 0, 1000) : 0;
		const int key = mode * 10000 + fpsLimit;
		if (key != m_lastReflexKey)
		{
			sl::ReflexOptions options{};
			options.mode = mode == 2 ? sl::ReflexMode::eLowLatencyWithBoost : mode == 1 ? sl::ReflexMode::eLowLatency : sl::ReflexMode::eOff;
			options.frameLimitUs = fpsLimit > 0 ? uint32_t(1000000 / fpsLimit) : 0;
			const sl::Result res = g_sl.reflexSetOptions(options);
			CryLogAlways("DLSS: Reflex mode %d (r_DLSS_Reflex %d%s), frame limit %d fps: %s", mode, CRendererCVars::CV_r_DLSS_Reflex,
			             bFrameGen && CRendererCVars::CV_r_DLSS_Reflex <= 0 ? ", forced on by Frame Generation" : "", fpsLimit, sl::getResultAsStr(res));
			m_lastReflexKey = key;
		}
		m_bMarkersActive = bMarkers;
	}
	else
	{
		m_bMarkersActive = false;
	}
#endif
}

void CStreamlineDLSS::SetMarker(uint32 marker, uint32 frameIndex)
{
#if DLSS_SL_ENABLED
	if (g_sl.pclSetMarker)
		g_sl.pclSetMarker(sl::PCLMarker(marker), SFrameIndexToken(frameIndex));
#endif
}

void CStreamlineDLSS::OnSimulationStart(uint32 frameIndex)
{
#if DLSS_SL_ENABLED
	if (!m_bMarkersActive || !g_sl.reflexSleep)
		return;
	// Reflex sleeps here so the frame starts as late as the GPU allows (lower input latency), then the frame is timed.
	g_sl.reflexSleep(SFrameIndexToken(frameIndex));
	SetMarker(uint32(sl::PCLMarker::eSimulationStart), frameIndex);
#endif
}

void CStreamlineDLSS::OnSimulationEnd(uint32 frameIndex)
{
#if DLSS_SL_ENABLED
	if (m_bMarkersActive)
		SetMarker(uint32(sl::PCLMarker::eSimulationEnd), frameIndex);
#endif
}

void CStreamlineDLSS::OnRenderSubmitStart(uint32 frameIndex)
{
#if DLSS_SL_ENABLED
	if (m_bMarkersActive)
		SetMarker(uint32(sl::PCLMarker::eRenderSubmitStart), frameIndex);
#endif
}

void CStreamlineDLSS::OnRenderSubmitEnd(uint32 frameIndex)
{
#if DLSS_SL_ENABLED
	if (m_bMarkersActive)
		SetMarker(uint32(sl::PCLMarker::eRenderSubmitEnd), frameIndex);
#endif
}

// Code Modification - DLSS Reflex and Frame Generation: Present markers, FG stop for presents without DLSS inputs and
// presented-vs-rendered statistics.
void CStreamlineDLSS::OnPresent(bool bStart, uint32 frameIndex)
{
#if DLSS_SL_ENABLED
	if (!m_bMarkersActive)
		return;
	// Runs on the presenting thread, where DLSS-G wants its options and state calls (NVIDIA guide 6.0).
	if (bStart && m_bFrameGenRunning && int(frameIndex) > m_lastEvaluatedFrame)
	{
		// This present has no DLSS frame behind it (quit, loading screen, a frame that skipped the scene): stop the
		// interpolation before this Present instead of letting DLSS-G run without constants and tags. The render thread
		// switches it back on once evaluated frames flow again.
		CryAutoCriticalSection lock(m_frameGenLock);
		sl::DLSSGOptions options{};
		options.flags = sl::DLSSGFlags::eRetainResourcesWhenOff;
		g_sl.dlssgSetOptions(MainViewport(), options);
		m_bFrameGenRunning = false;
		m_lastFrameGenKey = int(sl::DLSSGMode::eOff) * 100000 + int(options.numFramesToGenerate) * 10000;
	}
	SetMarker(uint32(bStart ? sl::PCLMarker::ePresentStart : sl::PCLMarker::ePresentEnd), frameIndex);
	// Code Modification - DLSS Presented Frame Rate: The engine FPS counters only see rendered frames, so with FG they
	// showed the rendered rate. The presented rate is now always measured while FG runs (one slDLSSGGetState per
	// rendered frame, CPU only) and published in r_DLSS_PresentedFPS for r_displayInfo; r_DLSS_Log 1 also logs it.
	if (!bStart && m_bFrameGenRunning && g_sl.dlssgGetState)
	{
		// numFramesActuallyPresented counts the frames of the last Present only: sum it per present.
		sl::DLSSGState state{};
		if (g_sl.dlssgGetState(MainViewport(), state, nullptr) == sl::Result::eOk)
		{
			m_presentedFrames += state.numFramesActuallyPresented;
			++m_renderedPresents;
		}
		const float now = gEnv->pTimer->GetAsyncCurTime();
		if (m_statsStartTime <= 0.0f)
			m_statsStartTime = now;
		else if (now - m_statsStartTime >= 1.0f)
		{
			const float elapsed = now - m_statsStartTime;
			CRendererCVars::CV_r_DLSS_PresentedFPS = float(m_presentedFrames) / elapsed;
			CRendererCVars::CV_r_DLSS_RenderedFPS = float(m_renderedPresents) / elapsed;
			if (CRendererCVars::CV_r_DLSS_Log > 0)
				CryLogAlways("DLSS: Frame Generation presented %.1f fps, rendered %.1f fps (%.2fx), status 0x%x", float(m_presentedFrames) / elapsed,
				             float(m_renderedPresents) / elapsed, m_renderedPresents ? float(m_presentedFrames) / float(m_renderedPresents) : 0.0f, unsigned(state.status));
			m_presentedFrames = m_renderedPresents = 0;
			m_statsStartTime = now;
		}
	}
	else if (!bStart && !m_bFrameGenRunning && m_statsStartTime > 0.0f)
	{
		// FG paused (loading, resize, off): restart the window so the next line does not average across the pause.
		m_presentedFrames = m_renderedPresents = 0;
		m_statsStartTime = 0.0f;
		CRendererCVars::CV_r_DLSS_PresentedFPS = 0.0f;
		CRendererCVars::CV_r_DLSS_RenderedFPS = 0.0f;
	}
	// End of Code Modification - DLSS Presented Frame Rate
#endif
}
// End of Code Modification - DLSS Reflex and Frame Generation

void CStreamlineDLSS::OnNativeD3D12DeviceCreated(void* pNativeDevice)
{
#if DLSS_SL_ENABLED
	// SL loads its plugins and their hooks in slSetD3DDevice. DLSS-G hooks ID3D12Device::CreateCommandQueue, so the
	// device must be handed over before CryDX12 creates its queues (OnDeviceCreated runs much later).
	if (!m_bFrameGenLoaded || m_bDeviceSet || m_status != EStatus::DeviceFailed || !pNativeDevice)
		return;
	const sl::Result res = g_sl.setD3DDevice(pNativeDevice);
	m_bDeviceSet = res == sl::Result::eOk;
	if (!m_bDeviceSet)
		CryLogAlways("DLSS: early slSetD3DDevice failed: %s", sl::getResultAsStr(res));
#endif
}

bool CStreamlineDLSS::CreateGraphicsQueue(void* pNativeDevice, const void* pQueueDesc, void** ppQueue)
{
#if DLSS_SL_ENABLED && (CRY_RENDERER_DIRECT3D >= 120)
	if (!m_bFrameGenLoaded || !m_bDeviceSet || !g_sl.upgradeInterface || !pNativeDevice || !pQueueDesc || !ppQueue)
		return false;
	if (!m_pProxyDevice)
	{
		void* pDevice = pNativeDevice;
		const sl::Result res = g_sl.upgradeInterface(&pDevice);
		if (res != sl::Result::eOk || pDevice == pNativeDevice)
		{
			CryLogAlways("DLSS: slUpgradeInterface(ID3D12Device) failed: %s", sl::getResultAsStr(res));
			return false;
		}
		// Kept for the process lifetime: SL's queue proxies point to it without holding a reference.
		m_pProxyDevice = pDevice;
	}
	// The returned queue is SL's proxy; it forwards every call to the native queue.
	const HRESULT hr = static_cast<ID3D12Device*>(m_pProxyDevice)->CreateCommandQueue(static_cast<const D3D12_COMMAND_QUEUE_DESC*>(pQueueDesc), __uuidof(ID3D12CommandQueue), ppQueue);
	CryLogAlways("DLSS: graphics queue created through the Streamline device proxy (DLSS-G): 0x%08x", unsigned(hr));
	return SUCCEEDED(hr);
#else
	return false;
#endif
}

bool CStreamlineDLSS::CreateFrameGenSwapChain(void* pNativeFactory, void* pQueue, void* pSwapChainDesc, void** ppSwapChain, long& result)
{
#if DLSS_SL_ENABLED && (CRY_RENDERER_DIRECT3D >= 120)
	if (!m_bFrameGenLoaded || !m_bDeviceSet || !g_sl.upgradeInterface || !pNativeFactory || !pQueue || !ppSwapChain)
		return false;
	// With manual hooking DLSS-G only sees swap chains created through SL's factory proxy; it then creates and owns the
	// real swap chain and returns SL's proxy, which the engine uses for every later call (Present, GetBuffer, ...).
	void* pFactory = pNativeFactory;
	const sl::Result res = g_sl.upgradeInterface(&pFactory);
	if (res != sl::Result::eOk || pFactory == pNativeFactory)
	{
		CryLogAlways("DLSS: slUpgradeInterface(IDXGIFactory) failed: %s", sl::getResultAsStr(res));
		return false;
	}
	// The "ToCall" types are the native DXGI interfaces (the renderer maps the plain names to its own wrappers).
	IDXGIFactory4ToCall* pProxyFactory = static_cast<IDXGIFactory4ToCall*>(pFactory);
	result = pProxyFactory->CreateSwapChain(static_cast<IUnknown*>(pQueue), static_cast<DXGI_SWAP_CHAIN_DESC*>(pSwapChainDesc),
	                                        reinterpret_cast<IDXGISwapChainToCall**>(ppSwapChain));
	pProxyFactory->Release();
	CryLogAlways("DLSS: swap chain created through the Streamline factory proxy (DLSS-G): 0x%08x", unsigned(result));
	return true;
#else
	return false;
#endif
}
// End of Code Modification - DLSS Reflex and Frame Generation
// End of Code Modification - DLSS Streamline
