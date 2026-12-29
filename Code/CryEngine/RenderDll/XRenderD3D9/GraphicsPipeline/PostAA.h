// Copyright 2015-2021 Crytek GmbH / Crytek Group. All rights reserved.

#pragma once

#include "Common/GraphicsPipelineStage.h"
#include "Common/FullscreenPass.h"

class CPostAAStage : public CGraphicsPipelineStage
{
public:
	static const EGraphicsPipelineStage StageID = eStage_PostAA;

	CPostAAStage(CGraphicsPipeline& graphicsPipeline)
		: CGraphicsPipelineStage(graphicsPipeline)
		, m_passSMAAEdgeDetection(&graphicsPipeline)
		, m_passSMAABlendWeights(&graphicsPipeline)
		, m_passSMAANeighborhoodBlending(&graphicsPipeline)
		, m_passTemporalAA(&graphicsPipeline)
		, m_passComposition(&graphicsPipeline)
		, m_passCopySRGB(&graphicsPipeline)
		// DLSS Streamline: Motion vector pass for DLSS.
		, m_passDLSSMotionVectors(&graphicsPipeline)
		// DLSS Editor Viewports
		, m_passDLSSDepthUpscale(&graphicsPipeline)
		, m_passDLSSRRGuides(&graphicsPipeline) // DLSS Ray Reconstruction
		, m_passDLSSSharpen(&graphicsPipeline) // DLSS Detail Recovery
#ifndef _RELEASE
		, m_passAntialiasingDebug(&graphicsPipeline)
#endif
	{
		m_pPrevBackBuffers[CCamera::eEye_Left][0] = m_pPrevBackBuffers[CCamera::eEye_Right][0] = nullptr;
		m_pPrevBackBuffers[CCamera::eEye_Left][1] = m_pPrevBackBuffers[CCamera::eEye_Right][1] = nullptr;
	}

	// Width and height should be the actual dimensions of the texture to be antialiased,
	// which might be different than the provided renderview's output resolution (e.g. VR).
	void CalculateJitterOffsets(int targetWidth, int targetHeight, CRenderView* pTargetRenderView);
	void CalculateJitterOffsets(CRenderView* pRenderView)
	{
		const int32_t w = pRenderView->GetRenderResolution()[0];
		const int32_t h = pRenderView->GetRenderResolution()[1];
		CRY_ASSERT(w > 0 && h > 0);
		if (w > 0 && h > 0)
			CalculateJitterOffsets(w, h, pRenderView);
	}

	void Resize(int renderWidth, int renderHeight) override;
	void Update() override;
	void Init() override;
	void Execute();

	// DLSS Streamline: Dense motion vectors written by Execute() while DLSS is active (render
	// resolution, R16G16F, previous UV - current UV). Null when DLSS is off, so the native path allocates nothing.
	CTexture* GetDLSSMotionVectors() const { return m_bDLSSFrame ? m_pTexDLSSMotionVectors.get() : nullptr; }
	// True when DLSS replaced SMAA/TAA for the frame that was just executed.
	bool      IsDLSSFrame() const          { return m_bDLSSFrame; }
	// DLSS HDR Evaluate: Produces the DLSS motion vectors before tone mapping, for the HDR evaluate.
	// Returns false when this pipeline does not render the DLSS main view. Execute() then reuses them for the frame.
	bool      PrepareDLSSMotionVectors();
	// DLSS Ray Reconstruction: Decodes the G-buffer into the RR guides (render size). Only called while
	// Ray Reconstruction runs; the targets are released by ReleaseDLSSRRGuides when it stops.
	bool      PrepareDLSSRRGuides(CTexture*& pDiffuseAlbedo, CTexture*& pSpecularAlbedo, CTexture*& pNormalRoughness);
	void      ReleaseDLSSRRGuides();
	// DLSS Editor Viewports: render-size scene depth -> display-size overlay depth (editor only).
	void      ExecuteDLSSDepthUpscale(CTexture* pSrcDepth, CTexture* pDstDepth);
	// DLSS Detail Recovery: Copies the DLSS output to the back buffer with the TAA sharpening filter
	// (r_DLSS_Sharpness > 0 only; otherwise the plain resolve copy runs as before).
	void      ExecuteDLSSSharpen(CTexture* pSrc, CTexture* pDst, float sharpness);

private:
	void      ApplySMAA(CTexture*& pCurrRT, CTexture*& pDestRT);
	void      ApplySRGB(CTexture*& pCurrRT, CTexture*& pDestRT);
	void      ApplyTemporalAA(CTexture*& pCurrRT, CTexture*& pMgpuRT, uint32 aaMode);
	void      DoFinalComposition(CTexture*& pCurrRT, CTexture* pDestRT, uint32 aaMode);

	CTexture* GetAARenderTarget(const CRenderView* pRenderView, bool bCurrentFrame) const;

	// DLSS Streamline
	bool      ShouldUseDLSS() const;
	void      ExecuteDLSSMotionVectors();

#ifndef _RELEASE
	void      ExecuteDebug(CTexture* pZoomRT, CTexture* pDestRT);
#endif

private:
	_smart_ptr<CTexture> m_pTexAreaSMAA;
	_smart_ptr<CTexture> m_pTexSearchSMAA;
	CTexture*            m_pPrevBackBuffers[CCamera::eEye_eCount][2];
	int                  m_lastFrameID;

	CFullscreenPass      m_passSMAAEdgeDetection;
	CFullscreenPass      m_passSMAABlendWeights;
	CFullscreenPass      m_passSMAANeighborhoodBlending;
	CFullscreenPass      m_passTemporalAA;
	CFullscreenPass      m_passComposition;
	CStretchRectPass     m_passCopySRGB;

	// DLSS Streamline
	CFullscreenPass      m_passDLSSMotionVectors;
	_smart_ptr<CTexture> m_pTexDLSSMotionVectors;
	bool                 m_bDLSSFrame = false;
	int                  m_dlssMotionVectorsFrame = -1; // DLSS HDR Evaluate: frame id of the last MV pass
	// DLSS Ray Reconstruction
	CFullscreenPass      m_passDLSSRRGuides;
	_smart_ptr<CTexture> m_pTexRRDiffuseAlbedo;
	_smart_ptr<CTexture> m_pTexRRSpecularAlbedo;
	_smart_ptr<CTexture> m_pTexRRNormalRoughness;
	// DLSS Editor Viewports
	CFullscreenPass      m_passDLSSDepthUpscale;
	CFullscreenPass      m_passDLSSSharpen; // DLSS Detail Recovery

	bool                 oldStereoEnabledState{ false };
	int                  oldAAState{ 0 };

#ifndef _RELEASE
	CFullscreenPass      m_passAntialiasingDebug;
#endif
};
