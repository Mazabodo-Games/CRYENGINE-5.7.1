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
