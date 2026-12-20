// Copyright 2026 Mazabodo. Custom addition to CRYENGINE 5.7.1, shared with the CRYENGINE community.
// Anyone interested is welcome to use and improve it.

// Code Modification - LOD Generator Material Bake: Define the CPU atlas baker that consolidates a generated LOD to one material.
#pragma once

#include <CryCore/smartptr.h>
#include <CryString/CryString.h>

struct IStatObj;

struct SMaterialBakeSettings
{
	SMaterialBakeSettings()
		: lod(1)
		, resolution(1024)
		, padding(8)
		, materialCount(1)
	{
	}

	int lod;
	int resolution;
	int padding;
	int materialCount;
	// Code Modification - LOD Generator Billboard LOD: Above zero, each texel takes the first LOD0 surface hit by
	// a ray cast against its plane normal from this far in front (orthographic view projection), and texels
	// whose ray misses LOD0 become transparent. Zero keeps the closest-surface projection of mesh LODs.
	float projectionDistance = 0.0f;
	// Extra Illum shader flags ("%IMPOSTOR") and public parameters ("Name=value;Name=value") written into the
	// baked material, for plane LODs whose vertex shader needs per-asset data.
	string extraStringGenMask;
	string publicParams;
	// End of Code Modification - LOD Generator Billboard LOD
	string sourceBaseName;
	string sourceDirectory;
	string textureOutputDirectory;
};

struct SMaterialBakeResult
{
	_smart_ptr<IStatObj> pStatObj;
	string diffuseTexturePath;
	string normalTexturePath;
	string specularTexturePath;
	string materialPath;
	string errorMessage;
};

class CMaterialBakeBackend
{
public:
	bool Generate(IStatObj* pReference, IStatObj* pTarget, const SMaterialBakeSettings& settings, SMaterialBakeResult& result) const;
};
// End of Code Modification - LOD Generator Material Bake
