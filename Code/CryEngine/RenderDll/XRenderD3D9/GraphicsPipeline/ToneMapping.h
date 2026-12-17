// Copyright 2016-2021 Crytek GmbH / Crytek Group. All rights reserved.

#pragma once

#include "Common/GraphicsPipelineStage.h"
#include "Common/FullscreenPass.h"

class CToneMappingStage : public CGraphicsPipelineStage
{
public:
	static const EGraphicsPipelineStage StageID = eStage_ToneMapping;

	CToneMappingStage(CGraphicsPipeline& graphicsPipeline)
		: CGraphicsPipelineStage(graphicsPipeline)
		, m_passToneMapping(&graphicsPipeline)
		, m_passFixedExposureToneMapping(&graphicsPipeline)
		, m_passToneMappingOutput(&graphicsPipeline) // Code Modification - DLSS HDR Evaluate
		, m_passToneMappingWithHistory(&graphicsPipeline) {} // Code Modification - HDR History From Tone Map

	void Execute();
	// Code Modification - HDR History From Tone Map: Execute() that also writes pHistory (the HDR copy for next frame).
	void ExecuteWithHistory(CTexture* pHistory);
	// End of Code Modification - HDR History From Tone Map
	// Code Modification - DLSS HDR Evaluate: Tone maps the display-size DLSS HDR output (r_DLSS_HDR 1) into pOutput.
	void ExecuteOutputResolution(CTexture* pHDRInput, CTexture* pOutput);
	// End of Code Modification - DLSS HDR Evaluate
	void ExecuteDebug();
	void ExecuteFixedExposure(CTexture* pColorTex, CTexture* pDepthTex);

	void DisplayDebugInfo();

	bool IsDebugInfoEnabled() const { return CRendererCVars::CV_r_HDRDebug == 1 && !RenderView()->IsRecursive(); }
	bool IsDebugDrawEnabled() const { return CRendererCVars::CV_r_HDRDebug > 1 && !RenderView()->IsRecursive(); }

private:
	void ExecutePass(CFullscreenPass& passToneMapping, CTexture* pHDRInput, CTexture* pOutput, CTexture* pHistory = nullptr); // Code Modification - DLSS HDR Evaluate, HDR History From Tone Map

	_smart_ptr<CTexture> m_pColorChartTex;
	CFullscreenPass      m_passToneMapping;
	CFullscreenPass      m_passToneMappingOutput; // Code Modification - DLSS HDR Evaluate: output-size pass of the DLSS HDR path
	CFullscreenPass      m_passFixedExposureToneMapping;
	CFullscreenPass      m_passToneMappingWithHistory; // Code Modification - HDR History From Tone Map
};
