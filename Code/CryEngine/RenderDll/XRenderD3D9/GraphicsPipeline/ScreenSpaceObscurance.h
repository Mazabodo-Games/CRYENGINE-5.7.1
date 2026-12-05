// Copyright 2015-2021 Crytek GmbH / Crytek Group. All rights reserved.

#pragma once

#include "Common/GraphicsPipelineStage.h"
#include "Common/FullscreenPass.h"
#include "Common/UtilityPasses.h"

// Code Modification - GTDO: Store pass instances for the mip chain and ping-pong targets.
#include <array>

class CScreenSpaceObscuranceStage : public CGraphicsPipelineStage
{
public:
	static const EGraphicsPipelineStage StageID = eStage_ScreenSpaceObscurance;

	// Code Modification - GTDO: Match the upstream method selector values.
	enum EMethod
	{
		eMethod_SSDO      = 0, // Original SSDO sampling and filter
		eMethod_CTAO      = 1, // Circular occluder ray-traced AO (CORTAO port)
		eMethod_GTSSDO    = 2, // Analytic occluder caps of SSDO with the ray mask of CTAO resolving their overlap
		eMethod_Reference = 3, // Brute force screen space ray marching, accumulated over frames (for measurements only)
	};
	// End of Code Modification - GTDO

	CScreenSpaceObscuranceStage(CGraphicsPipeline& graphicsPipeline)
		: CGraphicsPipelineStage(graphicsPipeline)
		, m_passObscurance(&graphicsPipeline)
		, m_passFilter(&graphicsPipeline)
		, m_passAlbedoDownsample0(&graphicsPipeline)
		, m_passAlbedoDownsample1(&graphicsPipeline)
		, m_passAlbedoDownsample2(&graphicsPipeline)
		, m_passAlbedoBlur(&graphicsPipeline)
		// Code Modification - GTDO: Bind the added fullscreen passes to this pipeline.
		, m_passPack(&graphicsPipeline)
		, m_passCtaoSampling(&graphicsPipeline)
		, m_passGTSampling(&graphicsPipeline)
		, m_passDebugView(&graphicsPipeline)
	{
		for (auto& pass : m_passPackMips)
			pass.SetGraphicsPipeline(&graphicsPipeline);
		for (auto& pass : m_passOccluderFilter)
			pass.SetGraphicsPipeline(&graphicsPipeline);
		for (auto& pass : m_passRefSampling)
			pass.SetGraphicsPipeline(&graphicsPipeline);
		for (auto& pass : m_passRefResolve)
			pass.SetGraphicsPipeline(&graphicsPipeline);
		for (auto& pass : m_passTemporal)
			pass.SetGraphicsPipeline(&graphicsPipeline);
		// End of Code Modification - GTDO
	}

	bool    IsColorBleeding() const { return CRendererCVars::CV_r_ssdoColorBleeding != 0; }
	// Code Modification - Probe GI Ambient Occlusion: Let the main-view AO use a separate preset.
	bool    IsObscuring() const;
	EMethod GetMethod() const;
	int     GetProbeAOOverride() const;
	float   GetProbeAOStrength() const;
	// End of Code Modification - Probe GI Ambient Occlusion

	bool IsStageActive(EShaderRenderingFlags flags) const final
	{
		return IsObscuring() && !CRendererCVars::CV_r_DeferredShadingDebugGBuffer;
	}

	// Code Modification - GTDO: Gate the final-output obscurance visualization.
	bool IsDebugViewActive() const { return CRendererCVars::CV_r_ssdo && CRendererCVars::CV_r_ssdoDebug != 0; }

	void Init() final;
	void Update() final;
	void Execute();
	// Code Modification - GTDO: Draw the optional visualization after lighting.
	void ExecuteDebugView(CTexture* pOutputTex);

// Code Modification - GTDO: Manage targets on demand for the occluder-based and reference passes.
private:
	static const int kMaxPackedMips = 8;
	static const int kNumRayCounts = 3;  // 16, 32 and 64 rays

	bool PrepareOccluderResources(int width, int height, int rayCountIndex);
	bool PrepareReferenceResources(int width, int height);
	bool PrepareTemporalResources(int width, int height);

	void ExecuteOccluderMethods(EMethod method, CTexture* pTempTex, float radius);
	void ExecuteReference(const Vec4& screenSize, const Vec4& unprojectParams, const Vec4& projectParams, const Vec4& radiusParams, float farClipPlane, const Matrix44& viewProjMatrix);
// End of Code Modification - GTDO

private:
	CFullscreenPass   m_passObscurance;
	CFullscreenPass   m_passFilter;
	CStretchRectPass  m_passAlbedoDownsample0;
	CStretchRectPass  m_passAlbedoDownsample1;
	CStretchRectPass  m_passAlbedoDownsample2;
	CGaussianBlurPass m_passAlbedoBlur;

	// Code Modification - GTDO: Keep mip, filter and history resources with their pipeline stage.
	CFullscreenPass                                  m_passPack;
	std::array<CFullscreenPass, kMaxPackedMips - 1>  m_passPackMips;
	std::array<CFullscreenPass, 2>                   m_passOccluderFilter;

	CFullscreenPass m_passCtaoSampling;
	CFullscreenPass m_passGTSampling;
	std::array<CFullscreenPass, 2> m_passRefSampling;  // One per accumulation target
	std::array<CFullscreenPass, 2> m_passRefResolve;
	std::array<CFullscreenPass, 2> m_passTemporal;     // One per history target
	CFullscreenPass m_passDebugView;

	_smart_ptr<CTexture> m_pTexPackedData;                // Linear depth + low precision view space normal, with mips
	_smart_ptr<CTexture> m_pTexOccluderLUT[kNumRayCounts]; // Blocked rays for an occluder direction and radius
	_smart_ptr<CTexture> m_pTexRefAccum[2];               // Running average of the reference (ping-pong)

	// Temporal accumulation of CTAO and GT-SSDO
	_smart_ptr<CTexture> m_pTexTemporalCurrent;     // Spatially filtered result of the current frame
	_smart_ptr<CTexture> m_pTexTemporalHistory[2];  // Accumulated result (ping-pong), more precise than the 8 bit output
	_smart_ptr<CTexture> m_pTexTemporalDepth;       // Linear depth of the previous frame, to detect disocclusions
	// Code Modification - Probe GI Ambient Occlusion: Reject bright or dark history after an AO preset change.
	int                  m_previousMethod = -1;
	float                m_previousRadius = -1.0f;
	uint32               m_temporalFrame = 0;       // Drives the sampling pattern
	int                  m_temporalIndex = 0;
	int                  m_temporalLastFrameID = -100;

	// Reference accumulation state
	int      m_refFrameCount = 0;
	int      m_refAccumIndex = 0;
	Matrix44 m_refViewProjMatrix = Matrix44(ZERO);
	Vec4     m_refSettings = Vec4(ZERO);
	// End of Code Modification - GTDO
};
