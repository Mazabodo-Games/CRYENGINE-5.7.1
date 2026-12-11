// Copyright 2019-2021 Crytek GmbH / Crytek Group. All rights reserved.

#pragma once

#include "Common/GraphicsPipelineStage.h"
#include <CrySystem/IStreamEngine.h>

// Code Modification - SVOGI Dynamic Sky Environment: The inputs of the procedural sky, so a compute pass can evaluate it
// in any direction without rendering the scene through six cameras.
struct SSvoSkyEnvironmentData
{
	CTexture* pMieTexture = nullptr;
	CTexture* pRayleighTexture = nullptr;
	CTexture* pMoonTexture = nullptr;
	Vec4 partialMie;
	Vec4 partialRayleigh;
	Vec4 sunDirection;
	Vec4 phaseFunction;
	Vec4 nightColorBase;
	Vec4 nightColorDelta;
	Vec4 nightZenithShift;
	Vec4 moonDirectionSize;
	Vec4 moonTexGenRight;
	Vec4 moonTexGenUp;
	Vec4 moonColor;
	Vec4 moonInnerCorona;
	Vec4 moonOuterCorona;
	Vec4 starParams; // x = intensity, y = animation time
	// Code Modification - RT Reflections Sky Cube Skip Unchanged: The Mie and Rayleigh tables keep their texture IDs
	// when time of day refills them; this stamp tells the cube that their content changed.
	int32 skyDomeTextureTimeStamp = -1;
	// End of Code Modification - RT Reflections Sky Cube Skip Unchanged
};
// End of Code Modification - SVOGI Dynamic Sky Environment

class CSkyStage : public CGraphicsPipelineStage, IStreamCallback
{
public:
	static const EGraphicsPipelineStage StageID = eStage_Sky;

	CSkyStage(CGraphicsPipeline& graphicsPipeline);

	bool IsStageActive(EShaderRenderingFlags flags) const final
	{
		if (!(flags & SHDF_ALLOW_SKY))
			return false;

		return gcpRendD3D->m_p3DEngineCommon[gRenDev->GetRenderThreadID()].m_SkyInfo.m_bIsVisible;
	}

	void Init() final;
	void Update() final;

	void Execute(CTexture* pColorTex, CTexture* pDepthTex);
	void ExecuteMinimum(CTexture* pColorTex, CTexture* pDepthTex);

	void StreamAsyncOnComplete(IReadStream* pStream, unsigned nError) override final;

	// Code Modification - SVOGI Dynamic Sky Environment: False when the level has no procedural sky dome.
	bool GetSvoSkyEnvironmentData(SSvoSkyEnvironmentData& data);
	// End of Code Modification - SVOGI Dynamic Sky Environment

private:
	void CreateSkyDomeTextures(int32 width, int32 height);
	void LoadStarsDataAsync();
	void SetSkyParameters();
	void SetHDRSkyParameters();

private:
	int                     m_skyDomeTextureLastTimeStamp;
	CTexture*               m_pSkyDomeTextureMie;
	CTexture*               m_pSkyDomeTextureRayleigh;
	uint32                  m_numStars;
	_smart_ptr<IRenderMesh> m_pStarMesh;

	CFullscreenPass         m_skyPass;
	Vec4                    m_paramMoonTexGenRight;
	Vec4                    m_paramMoonTexGenUp;
	Vec4                    m_paramMoonDirSize;
	CRenderPrimitive        m_starsPrimitive;
	CPrimitiveRenderPass    m_starsPass;

	bool                    m_isStarsDataLoaded = false;
};