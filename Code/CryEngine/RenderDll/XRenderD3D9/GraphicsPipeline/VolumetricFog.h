// Copyright 2016-2021 Crytek GmbH / Crytek Group. All rights reserved.

#pragma once

#include "Common/GraphicsPipelineStage.h"
#include "Common/ComputeRenderPass.h"
#include "Common/FullscreenPass.h"
#include "Common/SceneRenderPass.h"
#include "Common/UtilityPasses.h"

class CVolumetricFogStage : public CGraphicsPipelineStage
{
public:
	static const EGraphicsPipelineStage StageID = eStage_VolumetricFog;

	struct SForwardParams
	{
		Vec4 vfSamplingParams;
		Vec4 vfDistributionParams;
		Vec4 vfScatteringParams;
		Vec4 vfScatteringBlendParams;
		Vec4 vfScatteringColor;
		Vec4 vfScatteringSecondaryColor;
		Vec4 vfHeightDensityParams;
		Vec4 vfHeightDensityRampParams;
		Vec4 vfDistanceParams;
		Vec4 vfGlobalEnvProbeParams0;
		Vec4 vfGlobalEnvProbeParams1;
	};

public:
	static const int32 ShadowCascadeNum = 3;

	static bool  IsEnabledInFrame();

	static inline int32 GetVolumeTextureDepthSize(int32 size)
	{
		int32 d = size;
		d = (d < 4) ? 4 : d;
		d = (d > 255) ? 255 : d; // this limitation due to the limitation of CTexture::CreateTextureArray.
		int32 f = d % 4;
		d = (f > 0) ? d - f : d; // depth should be the multiples of 4.
		return d;
	}

	static inline int32 GetVolumeTextureSize(int32 size, int32 scale)
	{
		scale = max(scale, 2);
		return (size / scale) + ((size % scale) > 0 ? 1 : 0);
	}

	// Code Modification - Volumetric Fog Grid Pixel Cap: Shared by the fog and clip volume stages so the clip volume stencil volume always matches the fog grid.
	// With the cap off this returns exactly the original per-axis sizes. With it on, the render size is
	// scaled uniformly (aspect kept) to fit 1920x1080 before the froxel size division, so the grid above 1080p
	// stays the 1080p grid and each froxel covers more screen pixels. Returns true when the cap reduced the grid.
	static inline bool GetVolumeTextureSizeXY(int32 renderWidth, int32 renderHeight, int32 scale, int32 gridPixelCap, int32& outWidth, int32& outHeight)
	{
		static const int32 CapWidth  = 1920;
		static const int32 CapHeight = 1080;

		int32 width  = renderWidth;
		int32 height = renderHeight;
		bool  bCapped = false;

		if (gridPixelCap > 0 && (renderWidth > CapWidth || renderHeight > CapHeight) && renderWidth > 0 && renderHeight > 0)
		{
			const float factor = min(static_cast<float>(CapWidth) / static_cast<float>(renderWidth), static_cast<float>(CapHeight) / static_cast<float>(renderHeight));
			width   = max(1, static_cast<int32>(static_cast<float>(renderWidth) * factor + 0.5f));
			height  = max(1, static_cast<int32>(static_cast<float>(renderHeight) * factor + 0.5f));
			bCapped = true;
		}

		outWidth  = GetVolumeTextureSize(width, scale);
		outHeight = GetVolumeTextureSize(height, scale);

		// Only report a cap when the grid really became smaller, so callers keep the original path otherwise.
		return bCapped && (outWidth != GetVolumeTextureSize(renderWidth, scale) || outHeight != GetVolumeTextureSize(renderHeight, scale));
	}
	// End of Code Modification - Volumetric Fog Grid Pixel Cap

	static inline float GetDepthTexcoordFromLinearDepthScaled(float linearDepthScaled, float raymarchStart, float invRaymarchDistance, float depthSlicesNum)
	{
		linearDepthScaled = max(0.0f, linearDepthScaled - raymarchStart);
		float d = powf((linearDepthScaled * invRaymarchDistance), (1.0f / 2.0f));
		d = (0.5f - d) / depthSlicesNum + d;
		return d;
	}

public:
	CVolumetricFogStage(CGraphicsPipeline& graphicsPipeline);
	virtual ~CVolumetricFogStage();

	bool IsStageActive(EShaderRenderingFlags flags) const final
	{
		return gRenDev->m_bVolumetricFogEnabled && RenderView()->IsGlobalFogEnabled();
	}

	void Init() final;
	void Resize(int renderWidth, int renderHeight) final;
	void OnCVarsChanged(const CCVarUpdateRecorder& cvarUpdater) final;
	void Update() final;
	bool UpdatePerPassResourceSet() final;
	bool UpdateRenderPasses() final;

	void Execute();
	// Code Modification - Pipeline-Local Volumetric Fog Output: Recursive planar pipelines must not overwrite the root camera's global fog volume.
	void SetUsePipelineLocalOutput(bool enable) { m_usePipelineLocalOutput = enable; }
	// End of Code Modification - Pipeline-Local Volumetric Fog Output
	// Code Modification - Ocean Planar Reflection Depth Bridge: Mode 2 drives fog injection from a regular-projection reflected depth field.
	void SetOceanPlanarDepthOverride(CTexture* pDepthTarget) { m_pOceanPlanarDepthOverride = pDepthTarget; }
	// End of Code Modification - Ocean Planar Reflection Depth Bridge

	bool CreatePipelineState(const SGraphicsPipelineStateDescription& desc, CDeviceGraphicsPSOPtr& outPSO) const;

	void FillForwardParams(SForwardParams& volFogParams, bool enable = true) const;

	template<class RenderPassType>
	void        BindVolumetricFogResources(RenderPassType& pass, int32 startTexSlot, int32 trilinearClampSamplerSlot);
	const Vec4& GetGlobalEnvProbeShaderParam0() const { return m_globalEnvProbeParam0; }
	const Vec4& GetGlobalEnvProbeShaderParam1() const { return m_globalEnvProbeParam1; }
	CTexture*   GetVolumetricFogTex() const;
	CTexture*   GetGlobalEnvProbeTex0() const;
	CTexture*   GetGlobalEnvProbeTex1() const;
	void        ResetFrame();

	// Code Modification - Water Fog Froxels: Value 2 of r_WaterVolumeFogShadows / r_OceanFogShadows puts the water
	// medium into the froxel grid. The selection is made once per frame, before the water stage fills its constants and
	// before the render elements compile, so the legacy water fog draw, the surface absorption and the froxels always
	// agree on which medium the froxels own. Media not selected keep the value 1 path.
	static const uint32 MaxWaterFogFroxelVolumes = 64;
	void        PrepareWaterFogFroxels();
	bool        IsWaterFogFroxelActive() const { return m_bWaterFogFroxelActive; }
	bool        IsOceanFroxelSelected() const;
	bool        IsWaterFogFroxelSelected(const void* pWaterParams, int frameId) const;
	// End of Code Modification - Water Fog Froxels

private:
	static const int32 MaxFrameNum = 4;

private:
	void      Rescale(int resolutionScale, int depthScale);
	void      ResizeResource(int volumeWidth, int volumeHeight, int volumeDepth);
	bool      PreparePerPassResources(bool bOnInit);

	void      ExecuteInjectParticipatingMedia(const SScopedComputeCommandList& commandList);
	void      ExecuteVolumetricFog(const SScopedComputeCommandList& commandList);

	uint32    GetTemporalBufferId() const;
	CTexture* GetInscatterTex() const;
	CTexture* GetPrevInscatterTex() const;
	CTexture* GetDensityTex() const;
	CTexture* GetPrevDensityTex() const;
	// Code Modification - Pipeline-Local Volumetric Fog Output: Select the isolated output owned by a recursive pipeline when requested.
	CTexture* GetVolumetricFogOutputTexture() const;
	// End of Code Modification - Pipeline-Local Volumetric Fog Output

	void      GenerateLightList();
	void      GenerateFogVolumeList();
	// Code Modification - Water Fog Froxels: Gather, resources and state of the water medium in the froxels.
	bool      IsWaterFogFroxelEligible(bool bOcean) const;
	void      GenerateWaterVolumeFogList();
	bool      EnsureWaterFogResources();
	void      ClearWaterFogFroxelState();
	// End of Code Modification - Water Fog Froxels

	bool      ReplaceShadowMapWithStaticShadowMap(CShadowUtils::SShadowCascades& shadowCascades, uint32 shadowCascadeSlot) const;

	bool      IsTexturesValid() const;
	void      UpdateFrame();
	void      ExecuteDownscaleShadowmap();
	void      ExecuteBuildLightListGrid(const SScopedComputeCommandList& commandList);
	void      ExecuteDownscaledDepth(const SScopedComputeCommandList& commandList);
	void      ExecuteInjectFogDensity(const SScopedComputeCommandList& commandList);
	void      ExecuteInjectInscatteringLight(const SScopedComputeCommandList& commandList);
	void      ExecuteBlurDensityVolume(const SScopedComputeCommandList& commandList);
	void      ExecuteBlurInscatterVolume(const SScopedComputeCommandList& commandList);
	void      ExecuteTemporalReprojection(const SScopedComputeCommandList& commandList);
	void      ExecuteRaymarchVolumetricFog(const SScopedComputeCommandList& commandList);

private:
	_smart_ptr<CTexture>     m_pVolFogBufDensityColor;
	_smart_ptr<CTexture>     m_pVolFogBufDensity;
	_smart_ptr<CTexture>     m_pVolFogBufEmissive;
	_smart_ptr<CTexture>     m_pInscatteringVolume;
	// Code Modification - Pipeline-Local Volumetric Fog Output: Preserve the main camera volume while ocean reflections generate their own fog.
	_smart_ptr<CTexture>     m_pPipelineLocalVolumetricFog;
	bool                     m_usePipelineLocalOutput = false;
	// End of Code Modification - Pipeline-Local Volumetric Fog Output
	_smart_ptr<CTexture>     m_pFogInscatteringVolume[2];
	_smart_ptr<CTexture>     m_pFogDensityVolume[2];
	_smart_ptr<CTexture>     m_pMaxDepth;
	_smart_ptr<CTexture>     m_pMaxDepthTemp;
	_smart_ptr<CTexture>     m_pNoiseTexture;
	_smart_ptr<CTexture>     m_pDownscaledShadow[ShadowCascadeNum];
	_smart_ptr<CTexture>     m_pDownscaledShadowTemp;
	_smart_ptr<CTexture>     m_pCloudShadowTex;
	_smart_ptr<CTexture>     m_globalEnvProveTex0;
	_smart_ptr<CTexture>     m_globalEnvProveTex1;

	CGpuBuffer               m_lightCullInfoBuf;
	CGpuBuffer               m_LightShadeInfoBuf;
	CGpuBuffer               m_lightGridBuf;
	CGpuBuffer               m_lightCountBuf;
	CGpuBuffer               m_fogVolumeCullInfoBuf;
	CGpuBuffer               m_fogVolumeInjectInfoBuf;
	// Code Modification - Water Fog Froxels: Created on the first frame value 2 is eligible, never for values 0 and 1.
	// Media: rgb = fog color * density, a = density. Lighting: x = density * Fog Shadowing, y = density * light switch.
	struct SWaterFogScratch;
	_smart_ptr<CTexture>     m_pWaterFogMedia;
	_smart_ptr<CTexture>     m_pWaterFogLighting;
	CGpuBuffer               m_waterFogVolumeCullInfoBuf;
	CGpuBuffer               m_waterFogVolumeInjectInfoBuf;
	CGpuBuffer               m_waterFogTriangleBuf;
	CGpuBuffer               m_waterFogGridCellRangeBuf;
	CGpuBuffer               m_waterFogGridTriangleIndexBuf;
	std::unique_ptr<SWaterFogScratch> m_pWaterFogScratch;
	// End of Code Modification - Water Fog Froxels

	CFullscreenPass          m_passDownscaleShadowmap[ShadowCascadeNum];
	CFullscreenPass          m_passDownscaleShadowmap2[ShadowCascadeNum];
	CComputeRenderPass       m_passBuildLightListGrid;
	CComputeRenderPass       m_passDownscaleDepthHorizontal;
	CComputeRenderPass       m_passDownscaleDepthVertical;
	CComputeRenderPass       m_passInjectFogDensity;
	CSceneRenderPass         m_passInjectParticleDensity;
	CComputeRenderPass       m_passInjectInscattering;
	CComputeRenderPass       m_passBlurDensityHorizontal[2];
	CComputeRenderPass       m_passBlurDensityVertical[2];
	CComputeRenderPass       m_passBlurInscatteringHorizontal[2];
	CComputeRenderPass       m_passBlurInscatteringVertical[2];
	CComputeRenderPass       m_passTemporalReprojection[2];
	CComputeRenderPass       m_passRaymarch[2];
	// Code Modification - Ocean Planar Reflection Depth Bridge: Downsample the optional raw depth into this pipeline's existing fog depth chain.
	CTexture*                m_pOceanPlanarDepthOverride = nullptr;
	CDepthDownsamplePass     m_oceanPlanarDepthDownsamplePass;
	// End of Code Modification - Ocean Planar Reflection Depth Bridge

	Vec4                     m_globalEnvProbeParam0;
	Vec4                     m_globalEnvProbeParam1;

	CDeviceResourceLayoutPtr m_pSceneRenderResourceLayout;
	CDeviceResourceSetDesc   m_sceneRenderPassResources;
	CDeviceResourceSetPtr    m_pSceneRenderPassResourceSet;
	CConstantBufferPtr       m_pSceneRenderPassCB;

	Matrix44A                m_viewProj[MaxFrameNum];
	int32                    m_cleared;
	uint32                   m_numTileLights = 0;
	uint32                   m_numFogVolumes = 0;
	int64                    m_frameID = -1;
	int32                    m_tick = 0;

	bool                     m_seperateDensity = false;
	// Code Modification - Water Fog Froxels: Per-frame selection of the water medium in the froxels.
	const void*              m_waterFogSelectedParams[MaxWaterFogFroxelVolumes] = {};
	uint32                   m_numWaterFogSelectedParams = 0;
	uint32                   m_numWaterFogVolumes = 0;
	int                      m_waterFogPreparedFrame = -1;
	uint64                   m_waterFogCameraMediumKey = 0;
	uint32                   m_waterFogLimitWarningMask = 0;
	uint32                   m_waterFogPassBindingMask = 0;
	bool                     m_bWaterFogFroxelActive = false;
	bool                     m_bOceanFroxelSelected = false;
	// End of Code Modification - Water Fog Froxels
	// Code Modification - Volumetric Fog Grid Pixel Cap: The max-depth vertical pass must use the real height ratio once the grid no longer follows the screen size.
	bool                     m_gridPixelCapApplied = false;
	// End of Code Modification - Volumetric Fog Grid Pixel Cap
};
