// Copyright 2026 Mazabodo. Custom addition to CRYENGINE 5.7.1, shared with the CRYENGINE community.
// Anyone interested is welcome to use and improve it.

#include "StdAfx.h"
#include "WaterVolumePlanarReflectionVisibility.h"

#include <Cry3DEngine/IMaterial.h>
#include <Cry3DEngine/IRenderNode.h>
#include <CryEntitySystem/IEntitySystem.h>
#include <CryPhysics/IPhysics.h>
#include <CryRenderer/IShader.h>

namespace WaterVolumePlanarReflections
{
bool IsShaderItemTransparentForVisibility(const SShaderItem& shaderItem)
{
	IShader* pShader = shaderItem.m_pShader;
	if (!pShader)
		return false;

	if (pShader->GetShaderType() == eST_Glass)
		return true;

	if (pShader->GetFlags() & (EF_REFRACTIVE | EF_FORCEREFRACTIONUPDATE))
		return true;

	if (pShader->GetFlags2() & EF2_HASALPHABLEND)
		return true;

	return shaderItem.m_pShaderResources && shaderItem.m_pShaderResources->IsTransparent();
}

bool IsMaterialTransparentForVisibility(IMaterial* pMaterial, const int materialSlot)
{
	if (!pMaterial)
		return false;

	// Code Modification - Water Volume Planar Reflection Surface Visibility: Screen-space
	// water visibility must follow what the player can see. Transparent/refractive render
	// materials should not behave like opaque physical blockers, otherwise glass panes
	// incorrectly disable planar reflection.
	if (materialSlot >= 0 && materialSlot < pMaterial->GetSubMtlCount())
	{
		if (IMaterial* pSubMaterial = pMaterial->GetSubMtl(materialSlot))
		{
			if ((pSubMaterial->GetFlags() & (MTL_FLAG_REQUIRE_FORWARD_RENDERING | MTL_FLAG_REFRACTIVE | MTL_FLAG_ADDITIVE)) ||
			    IsShaderItemTransparentForVisibility(pSubMaterial->GetShaderItem()))
			{
				return true;
			}
		}

		return IsShaderItemTransparentForVisibility(pMaterial->GetShaderItem(materialSlot));
	}

	return (pMaterial->GetFlags() & (MTL_FLAG_REQUIRE_FORWARD_RENDERING | MTL_FLAG_REFRACTIVE | MTL_FLAG_ADDITIVE)) ||
	       IsShaderItemTransparentForVisibility(pMaterial->GetShaderItem());
}

IMaterial* GetRayHitMaterial(const ray_hit& worldHit)
{
	if (!worldHit.pCollider)
		return nullptr;

	const int foreignType = worldHit.pCollider->GetiForeignData();
	if (foreignType == PHYS_FOREIGN_ID_STATIC)
	{
		if (IRenderNode* pRenderNode = static_cast<IRenderNode*>(worldHit.pCollider->GetForeignData(PHYS_FOREIGN_ID_STATIC)))
		{
			Vec3 hitPosition = worldHit.pt;
			return pRenderNode->GetMaterial(&hitPosition);
		}
	}
	else if (foreignType == PHYS_FOREIGN_ID_ENTITY)
	{
		if (IEntity* pEntity = static_cast<IEntity*>(worldHit.pCollider->GetForeignData(PHYS_FOREIGN_ID_ENTITY)))
		{
			if (IEntityRender* pEntityRender = pEntity->GetRenderInterface())
			{
				if (IRenderNode* pRenderNode = pEntityRender->GetRenderNode())
				{
					Vec3 hitPosition = worldHit.pt;
					if (IMaterial* pMaterial = pRenderNode->GetMaterial(&hitPosition))
						return pMaterial;
				}
			}

			return pEntity->GetMaterial();
		}
	}

	return nullptr;
}

bool IsTransparentPhysicalHit(const ray_hit& worldHit)
{
	if (!worldHit.pCollider)
		return false;

	const int foreignType = worldHit.pCollider->GetiForeignData();
	if (foreignType == PHYS_FOREIGN_ID_BREAKABLE_GLASS || foreignType == PHYS_FOREIGN_ID_BREAKABLE_GLASS_FRAGMENT)
		return true;

	return IsMaterialTransparentForVisibility(GetRayHitMaterial(worldHit), worldHit.idmatOrg);
}

bool IsWaterVolumePhysicalHit(const ray_hit& worldHit)
{
	if (!worldHit.pCollider)
		return false;

	return worldHit.pCollider->GetiForeignData() == PHYS_FOREIGN_ID_WATERVOLUME;
}
}

