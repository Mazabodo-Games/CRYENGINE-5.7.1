// Copyright 2006-2021 Crytek GmbH / Crytek Group. All rights reserved.

#pragma once
#include "RendElement.h"

class CDeviceCommandList;
namespace watervolume
{
struct SCompiledWaterVolume;
}

class CREWaterVolume : public CRenderElement
{
public:
	CREWaterVolume();
	virtual ~CREWaterVolume();

	virtual void mfGetPlane(Plane& pl) override;
	virtual void mfCenter(Vec3& vCenter, CRenderObject* pObj, const SRenderingPassInfo& passInfo) override;
	virtual void mfGetBBox(AABB& bb) const override;

	virtual void GetMemoryUsage(ICrySizer* pSizer) const override
	{
		pSizer->AddObject(this, sizeof(*this));
	}

	virtual bool Compile(CRenderObject* pObj, uint64 objFlags, ERenderElementFlags elmFlags, const AABB &localAABB, CRenderView *pRenderView, bool updateInstanceDataOnly) override;
	virtual void DrawToCommandList(CRenderObject* pObj, const struct SGraphicsPipelinePassContext& ctx, CDeviceCommandList* commandList) override;

private:
	void PrepareForUse(watervolume::SCompiledWaterVolume& RESTRICT_REFERENCE compiledObj, bool bInstanceOnly, CDeviceCommandList& RESTRICT_REFERENCE commandList) const;
	void UpdatePerDrawCB(watervolume::SCompiledWaterVolume& RESTRICT_REFERENCE compiledObj, const CRenderObject& renderObj, bool bRenderFogShadowWater, bool bCaustics,CRenderView *pRenderView) const;
	void UpdateVertex(watervolume::SCompiledWaterVolume& RESTRICT_REFERENCE compiledObj, bool bFullscreen);

public:
	struct SParams
	{
		SParams()
			: m_pVertices(0)
			, m_pIndices(0)
			, m_numVertices(0)
			, m_numIndices(0)
			, m_center(0, 0, 0)
			, m_WSBBox(Vec3(-1, -1, -1), Vec3(1, 1, 1))
			, m_fogPlane(Vec3(0, 0, 1), 0)
			, m_fogDensity(0.1f)
			, m_fogColor(0.2f, 0.5f, 0.7f)
			, m_fogColorAffectedBySun(true)
			, m_fogShadowing(0.5f)
			, m_caustics(true)
			, m_causticIntensity(1.0f)
			, m_causticTiling(1.0f)
			, m_causticHeight(0.9f)
			, m_viewerInsideVolume(false)
			, m_viewerCloseToWaterPlane(false)
			, m_viewerCloseToWaterVolume(false)
			// Code Modification - Water Fog Froxels: Defaults for the water medium in the volumetric fog froxels.
			, m_volumeDepth(0.0f)
			, m_capFogAtVolumeDepth(false)
			, m_pOwnerNode(nullptr)
			// End of Code Modification - Water Fog Froxels
		{
		}

		const SVF_P3F_C4B_T2F* m_pVertices;
		const uint16*          m_pIndices;

		size_t                 m_numVertices;
		size_t                 m_numIndices;

		Vec3                   m_center;
		AABB                   m_WSBBox;

		Plane                  m_fogPlane;
		float                  m_fogDensity;
		Vec3                   m_fogColor;
		bool                   m_fogColorAffectedBySun;
		float                  m_fogShadowing;

		bool                   m_caustics;
		float                  m_causticIntensity;
		float                  m_causticTiling;
		float                  m_causticHeight;

		bool                   m_viewerInsideVolume;
		bool                   m_viewerCloseToWaterPlane;
		bool                   m_viewerCloseToWaterVolume;

		// Code Modification - Water Fog Froxels: The volumetric fog stage extrudes the surface triangles down to the
		// authored depth when the fog is capped, and needs a key that stays the same for one water volume across
		// frames (the render elements and these parameters are double buffered) to reset the fog history when the
		// camera moves into or out of it.
		float                  m_volumeDepth;
		bool                   m_capFogAtVolumeDepth;
		const void*            m_pOwnerNode;
		// End of Code Modification - Water Fog Froxels
	};

	struct SOceanParams
	{
		SOceanParams()
			: m_fogColor(0.2f, 0.5f, 0.7f)
			, m_fogColorShallow(0.2f, 0.5f, 0.7f)
			, m_fogDensity(0.2f)
			// Code Modification - Ocean Underwater Fog Darkness: Carries the ocean material
			// slider down to WaterFogVolume.cfx, which renders the underwater pass and
			// therefore cannot reach the surface material's own constants.
			, m_underwaterFogDarkness(0.0f)
			// End of Code Modification - Ocean Underwater Fog Darkness
		{
		}

		Vec3  m_fogColor;
		Vec3  m_fogColorShallow;
		float m_fogDensity;
		float m_underwaterFogDarkness;
	};

private:
	struct SBufferInfo
	{
		stream_handle_t handle;
		size_t          size;

		SBufferInfo() : handle(~0u), size(0) {}
	};

public:
	const SParams*      m_pParams;
	const SOceanParams* m_pOceanParams;
	bool                m_drawWaterSurface;
	bool                m_drawFastPath;
	// Code Modification - Water Fog Shadows: Marks the ocean fog element so it follows the ocean switches.
	// m_pOceanParams cannot be used for this because the low-spec ocean path clears it.
	bool                m_isOcean;
	// End of Code Modification - Water Fog Shadows

private:
	SBufferInfo m_vertexBuffer;
	SBufferInfo m_indexBuffer;
	SBufferInfo m_vertexBufferQuad;

	std::unique_ptr<watervolume::SCompiledWaterVolume> m_pCompiledObject;
};
