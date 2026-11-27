#pragma once

struct SShaderItem;
struct IMaterial;
struct ray_hit;

namespace WaterVolumePlanarReflections
{
bool IsShaderItemTransparentForVisibility(const SShaderItem& shaderItem);
bool IsMaterialTransparentForVisibility(IMaterial* pMaterial, const int materialSlot);
IMaterial* GetRayHitMaterial(const ray_hit& worldHit);
bool IsTransparentPhysicalHit(const ray_hit& worldHit);
bool IsWaterVolumePhysicalHit(const ray_hit& worldHit);
}

