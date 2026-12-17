// Copyright 2016-2021 Crytek GmbH / Crytek Group. All rights reserved.

#pragma once

#include "Common/GraphicsPipelineStage.h"
#include "Common/FullscreenPass.h"
#include "Common/ComputeRenderPass.h"

class CVolumetricCloudsStage : public CGraphicsPipelineStage
{
public:
	static const EGraphicsPipelineStage StageID = eStage_VolumetricClouds;

	static bool IsRenderable();
	static Vec4 GetVolumetricCloudShadowParams(const CCamera&, const Vec2& windOffset, const Vec2& vTiling);

public:
	CVolumetricCloudsStage(CGraphicsPipeline& graphicsPipeline);
	virtual ~CVolumetricCloudsStage();

	bool IsStageActive(EShaderRenderingFlags flags) const final
	{
		return gcpRendD3D->m_bVolumetricCloudsEnabled;
	}

	void Init() final;
	void Update() final;

	void ExecuteShadowGen();
	// Code Modification - SVOGI Dynamic Sky Environment: Fill the cube that reflected rays read where they find nothing.
	void      ExecuteSvoSkyEnvironment(class CSkyStage* pSkyStage, CTexture* pFallbackEnvironment, bool probeGISky);
	// Code Modification - Probe GI Live Sky: A newly allocated cube can still be waiting for its shader.
	CTexture* GetProbeGISkyEnvironmentTexture() const
	{
		return m_svoSkyEnvironmentUpdatedFrame >= 0 ? m_pSvoSkyEnvironmentTexture.get() : nullptr;
	}
	// End of Code Modification - Probe GI Live Sky
	CTexture* GetSvoSkyEnvironmentTexture() const { return m_pSvoSkyEnvironmentTexture.get(); }
	// End of Code Modification - SVOGI Dynamic Sky Environment
	// Code Modification - Live Sky Global Probe: Filters the live sky into a mipped cube for the global probe; null when off
	// or not filtered yet, so the tiled shading keeps the captured cubemap.
	void      ExecuteSvoLiveSkyProbe();
	CTexture* GetSvoLiveSkyProbeTexture() const { return m_svoLiveSkyProbeFilteredCount >= 0 ? m_pSvoLiveSkyProbeTexture.get() : nullptr; }
	// End of Code Modification - Live Sky Global Probe
	// Code Modification - Planar Reflection Cloud Target: Composite recursive clouds into the active environment texture instead of the pipeline HDR target.
	void Execute(CTexture* pColorTargetOverride = nullptr);
	// End of Code Modification - Planar Reflection Cloud Target

private:
	void  ExecuteVolumetricCloudShadowGen();
	void  GenerateCloudShadowGenShaderParam(const Vec3& texSize);

	void  ExecuteComputeDensityAndShadow(const struct VCCloudRenderContext& context);
	void  ExecuteRenderClouds(const struct VCCloudRenderContext& context);
	// Code Modification - RT Reflections Sky Cube Skip Unchanged: The sky cube compares the view 0 constants it reads
	// with the last ones it was written with; null keeps the original call. The buffer receives one
	// SVolumetricCloudsShaderParam, which lives in the .cpp's anonymous namespace and cannot be named here.
	void  GenerateCloudShaderParam(struct VCCloudRenderContext& context, void* pOutViewParams = nullptr);
	// End of Code Modification - RT Reflections Sky Cube Skip Unchanged

	int32 GetBufferIndex(const int32 gpuCount, bool bStereoMultiGPURendering) const;
	int32 GetCurrentFrameIndex() const;
	int32 GetPreviousFrameIndex(const int32 gpuCount, bool bStereoMultiGPURendering) const;

	bool  AreTexturesValid() const;

	void  GenerateCloudBlockerList();
	void  GenerateCloudBlockerSSList();

private:
	static const int32   MaxFrameNum = 4;
	static const uint32  MaxEyeNum = 2;

	_smart_ptr<CTexture> m_pDownscaledMaxTex[MaxEyeNum][2];
	_smart_ptr<CTexture> m_pDownscaledMinTex[MaxEyeNum][2];
	_smart_ptr<CTexture> m_pScaledPrevDepthTex[MaxEyeNum];
	_smart_ptr<CTexture> m_pCloudDepthTex;
	_smart_ptr<CTexture> m_pDownscaledMaxTempTex;
	_smart_ptr<CTexture> m_pDownscaledMinTempTex;
	_smart_ptr<CTexture> m_pDownscaledLeftEyeTex;
	_smart_ptr<CTexture> m_pCloudDensityTex;
	_smart_ptr<CTexture> m_pCloudShadowTex;

	_smart_ptr<CTexture> m_pCloudMiePhaseFuncTex;
	_smart_ptr<CTexture> m_pNoiseTex;

	_smart_ptr<CTexture> m_pVolCloudTex;
	_smart_ptr<CTexture> m_pVolCloudNoiseTex;
	_smart_ptr<CTexture> m_pVolCloudEdgeNoiseTex;

	CComputeRenderPass   m_passGenerateCloudShadow;
	// Code Modification - SVOGI Dynamic Sky Environment: Created on first use and destroyed when switched off, so the
	// disabled path keeps no pass, texture or constant buffer.
	std::unique_ptr<CComputeRenderPass> m_pPassSvoSkyEnvironment;
	_smart_ptr<CTexture> m_pSvoSkyEnvironmentTexture;
	// Code Modification - Live Sky Global Probe: One filter pass per mip; the count of sky dispatches the mips were built from.
	static const int     SvoLiveSkyProbeMips = 7; // the tiled shading reads levels 0 to TILED_SHADING_SPECPROBE_MAXMIP (6)
	std::unique_ptr<CComputeRenderPass> m_pPassSvoLiveSkyProbe[SvoLiveSkyProbeMips];
	CConstantBufferPtr   m_pSvoLiveSkyProbeConstantBuffer[SvoLiveSkyProbeMips];
	_smart_ptr<CTexture> m_pSvoLiveSkyProbeTexture;
	int                  m_svoSkyEnvironmentDispatchCount = 0;
	int                  m_svoLiveSkyProbeFilteredCount = -1;
	// End of Code Modification - Live Sky Global Probe
	CConstantBufferPtr   m_pSvoSkyEnvironmentConstantBuffer;
	int32                m_svoSkyEnvironmentQuality = -1;
	// Code Modification - SVOGI Sky Environment Cadence: Keep the last complete cube between updates.
	int                  m_svoSkyEnvironmentUpdatedFrame = -1;
	float                m_svoSkyEnvironmentBrightness = 0.0f;
	bool                 m_svoSkyEnvironmentClouds = false;
	// End of Code Modification - SVOGI Sky Environment Cadence
	// Code Modification - RT Reflections Sky Cube Skip Unchanged: Every input of the last written cube, compared byte
	// for byte; empty means the cube must be written (new texture, re-enable, shader still compiling).
	std::vector<uint8>   m_svoSkyEnvironmentInputKey;
	// End of Code Modification - RT Reflections Sky Cube Skip Unchanged
	// Code Modification - RT Reflections Sky Cube Sliced: The pair of faces the next sliced dispatch writes (0-2), and how many
	// dispatches in a row wrote faces with the inputs of m_svoSkyEnvironmentInputKey (3 = the whole cube has them).
	int32                m_svoSkyEnvironmentNextSlice = 0;
	int32                m_svoSkyEnvironmentSliceStableCount = 0;
	// End of Code Modification - RT Reflections Sky Cube Sliced
	int32                m_svoSkyEnvironmentDisabledFrames = 0; // frames since it was switched off, see ExecuteSvoSkyEnvironment
	// End of Code Modification - SVOGI Dynamic Sky Environment
	CComputeRenderPass   m_passComputeDensityAndShadow[MaxEyeNum];
	CComputeRenderPass   m_passRenderClouds[MaxEyeNum];
	CFullscreenPass      m_passTemporalReprojectionDepthMax[MaxEyeNum][2];
	CFullscreenPass      m_passTemporalReprojectionDepthMin[MaxEyeNum][2];
	// Code Modification - Volumetric Clouds Merged Reprojection: One draw writes both histories (r_VolumetricCloudsMergeReprojection).
	CFullscreenPass      m_passTemporalReprojectionMerged[MaxEyeNum][2];
	// End of Code Modification - Volumetric Clouds Merged Reprojection
	CFullscreenPass      m_passUpscale[MaxEyeNum][2];

	CConstantBufferPtr   m_pCloudShadowConstantBuffer;
	CConstantBufferPtr   m_pRenderCloudConstantBuffer;
	CConstantBufferPtr   m_pReprojectionConstantBuffer;

	Matrix44             m_viewMatrix[MaxEyeNum][MaxFrameNum];
	Matrix44             m_projMatrix[MaxEyeNum][MaxFrameNum];
	int64                m_nUpdateFrameID[MaxEyeNum];
	int32                m_cleared;
	int32                m_tick;
	// Code Modification - Volumetric Clouds Interleaved Trace: The pixel of each 2x2 quad traced this frame (x + 2 * y), or -1
	// for a full trace; the frame and camera of the last cloud frame decide whether the history can fill the other pixels.
	int32                m_interleavedTraceCode = -1;
	int                  m_interleavedTraceLastFrame = -1;
	Vec3                 m_interleavedTraceCameraPos = Vec3(0.0f);
	Vec3                 m_interleavedTraceCameraDir = Vec3(0.0f);
	// End of Code Modification - Volumetric Clouds Interleaved Trace

	TArray<Vec4>         m_blockerPosArray;
	TArray<Vec4>         m_blockerParamArray;
	TArray<Vec4>         m_blockerSSPosArray;
	TArray<Vec4>         m_blockerSSParamArray;

public:
	_smart_ptr<CTexture> m_pTexVolCloudShadow;
};
