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
	// Code Modification - Planar Reflection Cloud Target: Composite recursive clouds into the active environment texture instead of the pipeline HDR target.
	void Execute(CTexture* pColorTargetOverride = nullptr);
	// End of Code Modification - Planar Reflection Cloud Target

private:
	void  ExecuteVolumetricCloudShadowGen();
	void  GenerateCloudShadowGenShaderParam(const Vec3& texSize);

	void  ExecuteComputeDensityAndShadow(const struct VCCloudRenderContext& context);
	void  ExecuteRenderClouds(const struct VCCloudRenderContext& context);
	void  GenerateCloudShaderParam(struct VCCloudRenderContext& context);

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
	CConstantBufferPtr   m_pSvoSkyEnvironmentConstantBuffer;
	int32                m_svoSkyEnvironmentQuality = -1;
	// Code Modification - SVOGI Sky Environment Cadence: Keep the last complete cube between updates.
	int                  m_svoSkyEnvironmentUpdatedFrame = -1;
	float                m_svoSkyEnvironmentBrightness = 0.0f;
	bool                 m_svoSkyEnvironmentClouds = false;
	// End of Code Modification - SVOGI Sky Environment Cadence
	int32                m_svoSkyEnvironmentDisabledFrames = 0; // frames since it was switched off, see ExecuteSvoSkyEnvironment
	// End of Code Modification - SVOGI Dynamic Sky Environment
	CComputeRenderPass   m_passComputeDensityAndShadow[MaxEyeNum];
	CComputeRenderPass   m_passRenderClouds[MaxEyeNum];
	CFullscreenPass      m_passTemporalReprojectionDepthMax[MaxEyeNum][2];
	CFullscreenPass      m_passTemporalReprojectionDepthMin[MaxEyeNum][2];
	CFullscreenPass      m_passUpscale[MaxEyeNum][2];

	CConstantBufferPtr   m_pCloudShadowConstantBuffer;
	CConstantBufferPtr   m_pRenderCloudConstantBuffer;
	CConstantBufferPtr   m_pReprojectionConstantBuffer;

	Matrix44             m_viewMatrix[MaxEyeNum][MaxFrameNum];
	Matrix44             m_projMatrix[MaxEyeNum][MaxFrameNum];
	int64                m_nUpdateFrameID[MaxEyeNum];
	int32                m_cleared;
	int32                m_tick;

	TArray<Vec4>         m_blockerPosArray;
	TArray<Vec4>         m_blockerParamArray;
	TArray<Vec4>         m_blockerSSPosArray;
	TArray<Vec4>         m_blockerSSParamArray;

public:
	_smart_ptr<CTexture> m_pTexVolCloudShadow;
};
