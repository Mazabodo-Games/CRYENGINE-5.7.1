// Copyright 2026 Mazabodo. Custom addition to CRYENGINE 5.7.1, shared with the CRYENGINE community.
// Anyone interested is welcome to use and improve it.

// Code Modification - RT Reflections NRD Denoiser: New file.
// Wraps the NVIDIA Real-time Denoisers (NRD) library, used through its NRI based integration layer, for the BVH
// reflection denoiser mode 3 (ReLAX, specular only). The header is renderer neutral so D3D_SVO.cpp can own an instance
// on every backend; the NRD code itself is compiled only for the Direct3D 11 and 12 renderers when the SDK is present
// (CRY_NRD, see XRenderD3D9/CMakeLists.txt).
//
// Lifetime: nothing is loaded, created or allocated until the first Denoise() call, and Release() frees every NRD
// object and texture. NRD.dll and NRI.dll are delay-loaded, so a renderer without them starts normally and mode 3
// reports itself as unavailable.
#pragma once

class CTexture;

class CReflectionDenoiserNRD
{
public:
	// All textures share the trace resolution. Inputs are read as shader resources; the output must allow UAV access.
	struct SInputs
	{
		CTexture* pMotion = nullptr;          // RG: screen-space motion in UV units, previous - current
		CTexture* pNormalRoughness = nullptr; // NRD normal/roughness packing (R10G10B10A2 octahedral layout, linear roughness)
		CTexture* pViewZ = nullptr;           // R: view-space Z of the receiver; beyond the denoising range = ignored
		CTexture* pRadianceHitDist = nullptr; // RGB: reflected radiance, A: world-space hit distance (0 = unknown)
		CTexture* pConfidence = nullptr;      // Code Modification - RT Reflection NRD Moving Hit History: optional R8 history confidence (0 = drop the history)
		CTexture* pOutput = nullptr;          // RGB: denoised radiance, A: denoised hit distance

		// Engine matrices are row-vector, row-major; NRD expects column-vector, column-major. Both describe the same
		// bytes, so they are copied as is. The projection must be the unjittered one.
		Matrix44A worldToView;
		Matrix44A viewToClip;
		Vec2      cameraJitter = Vec2(0.0f, 0.0f); // in trace pixels, [-0.5; 0.5]
		float     denoisingRange = 1000.0f;
		bool      bResetHistory = false;
		bool      bProbabilisticHoles = false;   // some receivers were skipped and carry a zero hit distance
		// Code Modification - RT Reflection NRD Tuning: ReLAX trade-offs; the defaults are the library's own values.
		int       historyFrames = 30;
		int       spatialPasses = 5;
		float     prepassBlurRadius = 50.0f;
		bool      bAntiFirefly = true;
		// End of Code Modification - RT Reflection NRD Tuning
		// Code Modification - RT Reflection NRD Character Ghosting: Library defaults.
		int       fastHistoryFrames = 6;
		float     antilagReset = 0.5f;
		float     antilagSigma = 4.5f;
		// End of Code Modification - RT Reflection NRD Character Ghosting
	};

	CReflectionDenoiserNRD() = default;
	~CReflectionDenoiserNRD();

	// False when the renderer was built without the SDK or for an API NRD does not drive here.
	static bool IsCompiledIn();

	// True if NRD.dll/NRI.dll could be loaded. The first call tries once and logs the outcome.
	static bool AreModulesAvailable();

	// Records the denoiser dispatches on the core command list (D3D12) or the immediate context (D3D11).
	// Creates or resizes the NRD instance on demand. Returns false if nothing was written to the output.
	bool Denoise(const SInputs& inputs);

	// Waits for the GPU and frees the NRD instance, its history textures and the NRI device wrapper.
	void Release();

	bool IsCreated() const { return m_pImpl != nullptr; }

private:
	CReflectionDenoiserNRD(const CReflectionDenoiserNRD&) = delete;
	CReflectionDenoiserNRD& operator=(const CReflectionDenoiserNRD&) = delete;

	struct SImpl;
	SImpl* m_pImpl = nullptr;
};
// End of Code Modification - RT Reflections NRD Denoiser
