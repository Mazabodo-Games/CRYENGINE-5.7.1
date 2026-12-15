// Copyright 2026 Mazabodo. Custom addition to CRYENGINE 5.7.1, shared with the CRYENGINE community.
// Anyone interested is welcome to use and improve it.

// Code Modification - Ocean Wetness: Whole file is new.
// Surfaces touched by the ocean stay wet for a while, like a decal applied to the GBuffer. The level the water
// reached is tracked where it really happened: a world-space map around the camera remembers, per column, the highest
// surface of the animated ocean (open-ocean chop, shoreline waves, breakers and the simulated box), and each nearby
// character keeps its own level relative to its feet, so a character teleported away carries its wet legs along.
// Water raises a level at once and the level sinks slowly afterwards: surfaces wet instantly and dry from the top.
// r_OceanWetness 0 skips the stage entirely: no textures, no dispatch, no GBuffer copy.
#pragma once

#include "Common/GraphicsPipelineStage.h"
#include "Common/UtilityPasses.h"
#include "Common/FullscreenPass.h"
#include "Common/ComputeRenderPass.h"
#include "../../Common/TypedConstantBuffer.h"

class COceanWetnessStage : public CGraphicsPipelineStage
{
public:
	static const EGraphicsPipelineStage StageID = eStage_OceanWetness;

	//! Water surface of the ocean drawn this frame, published by the ocean render element when it is compiled.
	struct SOceanSource
	{
		Vec4                 oceanParams0;    // y = wind speed, w = FFT tiling (waves amount)
		Vec4                 oceanParams1;    // x = FFT waves size, w = water level
		Vec4                 shoreFieldParams;
		Vec4                 shoreWaveParams[5]; // Code Modification - Ocean Shore Swash: [4] = swash and wave sets.
		Vec4                 localSimParams0;
		Vec4                 localSimParams1;
		_smart_ptr<CTexture> pShoreField;
		_smart_ptr<CTexture> pLocalSim;
		bool                 bFFT = false;
		bool                 bBreaker = false;
	};

	COceanWetnessStage(CGraphicsPipeline& graphicsPipeline);
	virtual ~COceanWetnessStage();

	bool IsStageActive(EShaderRenderingFlags flags) const final
	{
		return CRendererCVars::CV_r_OceanWetness > 0;
	}

	void Init() final;
	void Update() final;
	void OnCVarsChanged(const CCVarUpdateRecorder& cvarUpdater) final;

	//! Called from the render thread while the ocean is compiled, before the pipeline runs.
	void SetOceanSource(const SOceanSource& source);

	void Execute();

private:
	struct SConstants
	{
		Vec4 grid;       // x = texels per side, y = cell size (m), z = elapsed time (s), w = 1 to clear the whole map
		Vec4 window;     // xy = current window minimum cell, zw = previous window minimum cell
		Vec4 timing;     // x = shoreline wave time (s), y = map drying speed (m/s), z = character drying speed (m/s), w = 1 with an ocean
		Vec4 splash;     // x = margin above the surface (m), y = extra margin of whitewater (m), z = run-ahead distance (m), w = character count
		Vec4 oceanParams0;
		Vec4 oceanParams1;
		Vec4 shoreField;
		Vec4 shoreWave[5]; // Code Modification - Ocean Shore Swash: Must follow wetShoreWave in OceanWetnessUpdate.cfx.
		Vec4 localSim0;
		Vec4 localSim1;
		Vec4 camera;     // xy = camera position, z = animation time (s), w = 1 when the FFT displacement is bound
		Vec4 actors[4 * SOceanWetnessActor::MaxActors]; // [4i] = bounds min, w = slot; [4i + 1] = bounds max, w = start; [4i + 2..3] = previous bounds, [4i + 2].w = 1 for a character
	};

	void Destroy();
	bool PrepareResources();
	bool RunCompute(CComputeRenderPass& pass);

private:
	_smart_ptr<CTexture>                  m_pWetMap;
	_smart_ptr<CTexture>                  m_pActorState;
	CShader*                              m_pUpdateShader = nullptr;
	CShader*                              m_pWetnessShader = nullptr;
	std::unique_ptr<CComputeRenderPass>   m_pPassMap;
	std::unique_ptr<CComputeRenderPass>   m_pPassActors;
	CStretchRectPass                      m_passCopyGBufferNormal;
	CStretchRectPass                      m_passCopyGBufferSpecular;
	CStretchRectPass                      m_passCopyGBufferDiffuse;
	CFullscreenPass                       m_passWetness;
	CTypedConstantBuffer<SConstants, 256> m_constants;
	std::vector<SOceanWetnessActor>       m_actors;

	SOceanSource                          m_source;
	int                                   m_sourceFrameId = -1;
	float                                 m_lastSourceTime = -1.0f;
	float                                 m_lastUpdateTime = -1.0f;
	Vec2i                                 m_windowMin = Vec2i(0, 0);
	bool                                  m_bMapValid = false;
	bool                                  m_bResourcesReady = false;
};
// End of Code Modification - Ocean Wetness
