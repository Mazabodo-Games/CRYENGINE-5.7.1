// Copyright 2026 Mazabodo. Custom addition to CRYENGINE 5.7.1, shared with the CRYENGINE community.
// Anyone interested is welcome to use and improve it.

// Code Modification - DLSS Streamline: New file. NVIDIA DLSS Super Resolution / DLAA through the Streamline SDK.
//
// Why this file exists:
//  - The renderer has no NGX/DLSS integration. Streamline (sl.interposer.dll + plugins) is loaded at runtime, so the
//    engine builds and runs without the SDK binaries and nothing is loaded unless r_DLSS_Streamline is set at boot.
//  - SL types never leak into this header: callers only see engine types, which keeps the include graph of the
//    renderer unchanged when the SDK headers are missing (CRY_DLSS_STREAMLINE undefined).
//  - Everything that touches the GPU runs on the render thread. Init/shutdown run on the thread that creates or
//    destroys the device, as required by the Streamline programming guide.
#pragma once

struct SRenderViewInfo;
class CTexture;

class CStreamlineDLSS
{
public:
	enum class EStatus
	{
		NotRequested,      // r_DLSS_Streamline was 0 at boot: the native path is untouched.
		NotCompiled,       // Renderer built without the Streamline headers.
		InterposerMissing, // sl.interposer.dll could not be found next to the renderer.
		SignatureInvalid,  // The interposer failed the embedded NVIDIA signature check.
		InitFailed,        // slInit returned an error.
		DeviceFailed,      // slSetD3DDevice returned an error.
		Unsupported,       // slIsFeatureSupported rejected the adapter/driver/OS.
		Ready,
	};

	static CStreamlineDLSS& Get();

	// Device lifetime (main/render thread that owns device creation).
	void PreDeviceInit(bool bD3D12);
	void OnDeviceCreated(void* pNativeDevice, const void* pAdapterLuid, uint32 luidSize);
	void UpgradeSwapChain(void** ppSwapChain);
	void Shutdown();

	// Frame queries (render thread).
	bool        IsAvailable() const { return m_status == EStatus::Ready; }
	bool        IsRequested() const;  // CVar asks for DLSS on a supported device
	// Code Modification - DLSS Default Mode: 0 off, 1 DLAA .. 5 Ultra Performance, from r_DLSS_Enable/QualityPreset.
	static int  GetSelectedMode();
	static int  GetCustomScalePercent(); // r_DLSS_ScalePercent while r_DLSS_QualityPreset is 0, otherwise 0
	// End of Code Modification - DLSS Default Mode
	bool        IsActive() const { return m_bActiveThisFrame; }
	EStatus     GetStatus() const { return m_status; }
	const char* GetStatusText() const;

	// Called from CalculateResolutions with the display (swap chain) size. Publishes the render size override that
	// CRendererCVars::GetCustomResWidth/Height apply to the main scalable context. Returns true when DLSS owns scaling.
	// Code Modification - DLSS Editor Viewports: contextId is the display context id; every context gets its own SL
	// viewport, output target and history. bEditorViewport marks a Sandbox perspective viewport (r_DLSS_Editor).
	bool UpdateResolution(int displayWidth, int displayHeight, uint32 contextId = 0, bool bEditorViewport = false);
	// Editor only: a context without DLSS (preview, 2D view) renders next, so nothing of the last viewport stays active.
	void DeactivateForContext();
	// Render thread: the display context was deleted (viewport closed); its SL feature and output are freed.
	void ReleaseContext(uint32 contextId);
	// Jitter sequence index: the frame counter in game; a per-viewport counter in the editor, where several viewports
	// share the frame counter and each one would otherwise only see every n-th Halton sample.
	uint32 GetJitterIndex(uint32 frameCounter) const;
	// Editor only: the previous camera of the viewport being rendered. The 3D engine keeps one previous camera for all
	// viewports, which would be another viewport's camera when several are open.
	void   AdjustPreviousView(SRenderViewInfo& viewInfo) const;
	// Texture mip bias for the frame. Editor: the last DLSS ratio is kept for all contexts so switching between
	// viewports and previews does not rebuild every sampler state each frame.
	float  GetFrameMipBias(float nativeBias) const;
	bool   IsEditorViewportActive() const { return m_bActiveThisFrame && m_bEditorSlot; }
	// End of Code Modification - DLSS Editor Viewports
	// Code Modification - DLSS Editor Presented Size: Size DLSS writes for the current context. It is the display size,
	// except for an editor viewport with a fixed resolution larger than its window: there DLSS writes the window size and
	// the result is stretched to the larger swap chain (see CD3D9Renderer::CalculateResolutions).
	int    GetOutputWidth() const  { return m_displayWidth; }
	int    GetOutputHeight() const { return m_displayHeight; }
	// End of Code Modification - DLSS Editor Presented Size
	// Code Modification - DLSS Present Fallback: Logs (throttled) a jittered frame that is presented without the DLSS
	// output; reason null = the failure Evaluate recorded. LogTrace prints one line per evaluate with r_DLSS_Log 3.
	void   LogPresentFallback(int frameId, const char* reason = nullptr);
	void   LogTrace(int frameId, const Vec2& jitterNDC, int renderWidth, int renderHeight) const;
	// End of Code Modification - DLSS Present Fallback

	// Jitter for the current frame, as a sub-pixel offset in [-0.5, 0.5] pixels (Halton 2/3).
	Vec2  GetJitterSample(uint32 frameCounter) const;
	// Texture mip bias that matches the render/display ratio.
	float GetMipBias() const;

	// Code Modification - DLSS Ray Reconstruction: Guides for DLSS Ray Reconstruction, at the render size. The ray tracing
	// passes publish them each frame with SetRayReconstructionGuides; null members are left untagged (diffuse albedo,
	// specular albedo and normal + roughness are required by RR, hit distance and specular motion vectors are optional).
	// pNormalRoughness holds the world-space normal in xyz and the linear roughness in w.
	struct SRRGuides
	{
		CTexture* pDiffuseAlbedo = nullptr;
		CTexture* pSpecularAlbedo = nullptr;
		CTexture* pNormalRoughness = nullptr;
		CTexture* pSpecHitDistance = nullptr;
		CTexture* pSpecMotionVectors = nullptr;
	};
	// sl.dlss_d is loaded and supported on this adapter.
	bool IsRayReconstructionAvailable() const { return m_bRRReady; }
	// RR replaces Super Resolution for the frame being rendered (r_DLSS_RR 1, r_DLSS_HDR 1, game context, DLSS active).
	bool IsRayReconstructionActive() const;
	// Render thread, before the DLSS evaluate of the frame (valid for that frame only).
	void SetRayReconstructionGuides(const SRRGuides& guides);
	// True when SetRayReconstructionGuides was called for the frame being rendered: the G-buffer fallback is then unused.
	bool HasRayReconstructionGuidesThisFrame() const;
	// End of Code Modification - DLSS Ray Reconstruction

	// Evaluate DLSS. pColor is the render-resolution LDR image, pOutput a display-resolution UAV target.
	// jitterNDC is the sub-pixel offset that was added to the projection matrix (m20/m21).
	// Code Modification - DLSS HDR Evaluate: bHDR marks pColor/pOutput as scene-referred HDR (r_DLSS_HDR 1); DLSS then
	// computes its own exposure. pFallbackGuides are the G-buffer guides used by Ray Reconstruction when the ray tracing
	// passes set none for this frame.
	bool Evaluate(CTexture* pColor, CTexture* pDepth, CTexture* pMotionVectors, CTexture* pOutput,
	              const SRenderViewInfo& viewInfo, const Vec2& jitterNDC, int frameId,
	              bool bHDR = false, const SRRGuides* pFallbackGuides = nullptr);
	// True when the game frame being rendered should evaluate DLSS on the HDR scene before tone mapping.
	bool      IsHDREvaluateRequested() const;
	// Display-size RGBA16F UAV target that receives the HDR evaluate. Released when the HDR path is not used.
	CTexture* GetHDROutputTarget(int width, int height);
	// The pipeline evaluated in HDR and tone mapped into GetOutputTarget(); ResolveDLSS then only copies it.
	void      MarkHDRFrameResolved(int frameId)          { m_hdrResolvedFrame = frameId; }
	bool      IsHDRFrameResolved(int frameId) const      { return m_bActiveThisFrame && m_hdrResolvedFrame == frameId; }
	// Frame Generation with the HDR evaluate: the tone-mapped display-size image is the HUD-less color.
	void      TagHUDLessColor(CTexture* pColor);
	// End of Code Modification - DLSS HDR Evaluate

	void RequestReset() { m_bResetRequested = true; }

	// Display-resolution UAV target that receives the DLSS output (render thread). Released when DLSS turns off,
	// so the native path keeps no DLSS allocation.
	// Code Modification - DLSS Performance: The format is a parameter so the output can match the back buffer
	// (r_DLSS_OutputCopy 1) and be copied without a shader pass; the default keeps the original R10G10B10A2 target.
	CTexture* GetOutputTarget(int width, int height, ETEX_Format format = eTF_R10G10B10A2);
	// End of Code Modification - DLSS Performance
	// Code Modification - DLSS Streamline Lifetime: bImmediate=false keeps the old output alive for a few frames after
	// slFreeResources, because SL drops its own reference to the native resource with a delay.
	void      ReleaseResources(bool bImmediate = true);
	// End of Code Modification - DLSS Streamline Lifetime

	// Code Modification - DLSS Reflex and Frame Generation: Reflex/PCL latency markers and DLSS-G (Frame Generation).
	// D3D12 device creation hooks. They only act while sl.dlss_g is loaded (r_DLSS_FG not 0 at boot, game, D3D12):
	// DLSS-G must see the creation of the graphics queue and of the swap chain, which manual hooking only allows
	// through SL proxies. Otherwise they return false/do nothing and the native objects are created as before.
	void OnNativeD3D12DeviceCreated(void* pNativeDevice);                     // before the command queues exist
	bool CreateGraphicsQueue(void* pNativeDevice, const void* pQueueDesc, void** ppQueue);
	bool CreateFrameGenSwapChain(void* pNativeFactory, void* pQueue, void* pSwapChainDesc, void** ppSwapChain, long& result);
	bool IsFrameGenLoaded() const { return m_bFrameGenLoaded; }
	// Code Modification - DLSS Frame Generation Values: 1 means one presented frame per rendered frame, i.e. no Frame
	// Generation. It used to be clamped up to 2x, which turned DLSS-G on (and its pacing) with "r_DLSS_FG 1".
	static bool IsFrameGenValue(int fg) { return fg < 0 || fg >= 2; }
	// End of Code Modification - DLSS Frame Generation Values

	// Frame markers (cheap no-ops while r_DLSS_Reflex is 0 and Frame Generation is off). Frame indices are the engine
	// frame ids: main frame id on the main thread, render frame id (the same frame, one step later) afterwards.
	bool AreMarkersActive() const { return m_bMarkersActive; }
	void OnSimulationStart(uint32 frameIndex); // main thread, start of the frame: Reflex sleep, then the marker
	void OnSimulationEnd(uint32 frameIndex);   // main thread, before the frame is handed to the render thread
	void OnRenderSubmitStart(uint32 frameIndex);
	void OnRenderSubmitEnd(uint32 frameIndex);
	void OnPresent(bool bStart, uint32 frameIndex); // the thread that calls IDXGISwapChain::Present
	// End of Code Modification - DLSS Reflex and Frame Generation

private:
	CStreamlineDLSS() = default;
	void LogSupportDetails();
	// Code Modification - DLSS Menu Contract
	void PublishMenuState();
	// End of Code Modification - DLSS Menu Contract
	// Code Modification - DLSS Reflex and Frame Generation
	void InitLatencyAndFrameGen(const void* pAdapterInfo);
	void UpdateLatencyAndFrameGen(); // render thread, once per frame after the DLSS state of the frame is known
	void SetMarker(uint32 marker, uint32 frameIndex);
	// End of Code Modification - DLSS Reflex and Frame Generation

	EStatus m_status = EStatus::NotRequested;
	bool    m_bD3D12 = false;
	bool    m_bActiveThisFrame = false;
	bool    m_bResetRequested = true;
	int     m_lastMode = -1;
	int     m_lastPreset = -1;
	int     m_lastFrameId = -1;
	int     m_displayWidth = 0;
	int     m_displayHeight = 0;
	int     m_renderWidth = 0;
	int     m_renderHeight = 0;
	int     m_cachedMode = -1;
	int     m_cachedDisplayWidth = 0;
	int     m_cachedDisplayHeight = 0;
	int     m_cachedScalePercent = 0; // Code Modification - DLSS Render Scale
	Vec3    m_lastCameraPos = Vec3(ZERO);
	void*   m_hInterposer = nullptr;
	CTexture* m_pOutputTarget = nullptr;
	// Code Modification - DLSS Streamline Lifetime
	CTexture* m_pRetiredOutput = nullptr;
	int       m_retiredFrames = 0;
	int       m_lastLoggedPresetKey = -1;
	// End of Code Modification - DLSS Streamline Lifetime
	// Code Modification - DLSS Reflex and Frame Generation
	bool          m_bReflexLoaded = false;     // sl.reflex + sl.pcl requested at slInit (DLLs present)
	bool          m_bReflexReady = false;      // supported on this adapter and entry points resolved
	bool          m_bFrameGenLoaded = false;   // sl.dlss_g requested at slInit
	bool          m_bFrameGenReady = false;
	bool          m_bDynamicFrameGen = false;  // Dynamic Multi Frame Generation supported
	bool          m_bFrameGenRunning = false;  // DLSS-G mode is not off for the current frame
	bool          m_bFrameGenHeld = false;     // DLSS-G resources may be allocated (freed when r_DLSS_FG returns to 0)
	bool          m_bFrameGenWarned = false;
	bool          m_bDeviceSet = false;        // slSetD3DDevice already called (early, for the queue hook)
	volatile bool m_bMarkersActive = false;
	int           m_frameGenMax = 0;           // highest multiplier, numFramesToGenerateMax + 1
	int           m_frameGenFreeDelay = 0;     // frames left before slFreeResources(DLSS-G) after switching it off
	int           m_lastReflexKey = -1;
	int           m_lastFrameGenKey = -1;
	int           m_lastFrameGenDisplayWidth = 0;
	int           m_lastFrameGenDisplayHeight = 0;
	int           m_lastEvaluatedFrame = -1000; // render frame id of the last successful DLSS evaluate
	int           m_evaluateStreak = 0;         // consecutive frames with a successful DLSS evaluate (FG warm-up)
	uint32        m_presentedFrames = 0;       // presenting-thread statistics (r_DLSS_Log 1)
	uint32        m_renderedPresents = 0;
	float         m_statsStartTime = 0.0f;
	CryCriticalSection m_frameGenLock;         // slDLSSGSetOptions from the render and the presenting thread
	void*         m_pProxyDevice = nullptr;    // SL ID3D12Device proxy that created the graphics queue
	// End of Code Modification - DLSS Reflex and Frame Generation
	// Code Modification - DLSS HDR Evaluate
	CTexture* m_pHDROutputTarget = nullptr;
	int       m_hdrResolvedFrame = -1000;
	int       m_lastHDRMode = -1;        // r_DLSS_HDR/r_DLSS_RR combination of the last evaluate (history reset on change)
	// End of Code Modification - DLSS HDR Evaluate
	// Code Modification - DLSS Ray Reconstruction
	bool      m_bRRLoaded = false;        // sl.dlss_d requested at slInit (DLLs present)
	bool      m_bRRReady = false;         // supported on this adapter and entry points resolved
	bool      m_bRRFeatureHeld = false;   // the RR feature may hold NGX resources (freed when RR turns off)
	bool      m_bSRFeatureHeld = false;   // the SR feature may hold NGX resources (freed while RR runs)
	int       m_rrGuidesFrame = -1000;
	int       m_lastRRGuideSource = -1;   // 0: G-buffer fallback, 1: ray tracing guides (logged on change)
	// Code Modification - DLSS Present Fallback
	const char* m_lastFailure = nullptr;        // why the last Evaluate returned false (static strings)
	const char* m_lastFallbackReason = nullptr; // last reason logged by LogPresentFallback
	int         m_lastFallbackLogFrame = -100000;
	// End of Code Modification - DLSS Present Fallback
	SRRGuides m_rrGuides;
	// End of Code Modification - DLSS Ray Reconstruction
	// Code Modification - DLSS Editor Viewports: The members above hold the state of the context being rendered. The
	// other contexts are parked in slots and swapped in when they render; the game has one context, so it never swaps
	// and keeps SL viewport 0 (the one DLSS-G uses).
	struct SViewportSlot
	{
		uint32    contextId = 0;
		uint32    viewportId = 0;
		bool      bEditor = false;
		bool      bResetRequested = true;
		int       lastMode = -1;
		int       lastPreset = -1;
		int       lastFrameId = -1;
		int       displayWidth = 0;
		int       displayHeight = 0;
		int       renderWidth = 0;
		int       renderHeight = 0;
		int       cachedMode = -1;
		int       cachedDisplayWidth = 0;
		int       cachedDisplayHeight = 0;
		int       cachedScalePercent = 0;
		int       lastLoggedPresetKey = -1;
		int       retiredFrames = 0;
		int       lastUsedFrame = 0;
		uint32    jitterIndex = 0;
		bool      bHasPrevView = false;
		Vec3      lastCameraPos = Vec3(ZERO);
		Matrix44A prevView = Matrix44A(IDENTITY);
		CTexture* pOutputTarget = nullptr;
		CTexture* pRetiredOutput = nullptr;
	};
	void SelectSlot(uint32 contextId, bool bEditor);
	void SaveSlot(SViewportSlot& slot) const;
	void LoadSlot(const SViewportSlot& slot);
	void RetireSlot(SViewportSlot& slot); // frees the SL feature; outputs are released a few frames later
	void UpdateRetired();

	std::vector<SViewportSlot>                  m_slots;                 // contexts not being rendered right now
	std::vector<std::pair<CTexture*, int>>      m_retiredTextures;       // outputs of closed/idle viewports
	uint32    m_currentContextId = ~0u;
	uint32    m_currentViewportId = 0;
	uint32    m_nextViewportId = 0;
	uint32    m_jitterIndex = 0;
	bool      m_bEditorSlot = false;
	bool      m_bHasPrevView = false;
	int       m_lastUsedFrame = 0;
	Matrix44A m_prevView = Matrix44A(IDENTITY);
	float     m_editorMipBias = 0.0f;
	int       m_editorMipBiasFrame = -1000;
	// End of Code Modification - DLSS Editor Viewports
};
// End of Code Modification - DLSS Streamline
