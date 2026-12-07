// Code Modification - LOD Generator UV Atlas: Define the editor-only xatlas unwrap result used by material consolidation.
#pragma once

#include <CryCore/smartptr.h>
#include <CryString/CryString.h>

struct IStatObj;

struct SXAtlasSettings
{
	SXAtlasSettings()
		: resolution(1024)
		, padding(5)
		, materialCount(1)
	{
	}

	int resolution;
	int padding;
	int materialCount;
};

struct SXAtlasResult
{
	SXAtlasResult()
		: atlasWidth(0)
		, atlasHeight(0)
		, chartCount(0)
		, utilization(0.0f)
	{
	}

	_smart_ptr<IStatObj> pStatObj;
	int atlasWidth;
	int atlasHeight;
	int chartCount;
	float utilization;
	string errorMessage;
};

class CXAtlasBackend
{
public:
	bool Generate(IStatObj* pSource, const SXAtlasSettings& settings, SXAtlasResult& result) const;
};
// End of Code Modification - LOD Generator UV Atlas
