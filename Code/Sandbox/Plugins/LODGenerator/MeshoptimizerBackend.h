// Copyright 2026 Mazabodo. Custom addition to CRYENGINE 5.7.1, shared with the CRYENGINE community.
// Anyone interested is welcome to use and improve it.

// Code Modification - LOD Generator: Define the permissive attribute-aware simplification backend used for generated preview meshes.
#pragma once

#include <CryCore/smartptr.h>
#include <CryString/CryString.h>

struct IStatObj;

struct SMeshoptimizerSettings
{
	SMeshoptimizerSettings()
		: targetRatio(0.5f)
		, maximumError(1.0f)
		, normalWeight(1.0f)
		, uvWeight(0.5f)
		, protectBorders(true)
		, permissive(false)
		, regularize(false)
		, pruneComponents(false)
	{
	}

	float targetRatio;
	float maximumError;
	float normalWeight;
	float uvWeight;
	bool protectBorders;
	bool permissive;
	bool regularize;
	bool pruneComponents;
};

struct SMeshoptimizerResult
{
	SMeshoptimizerResult()
		: resultError(0.0f)
		, sourceTriangles(0)
		, outputTriangles(0)
	{
	}

	_smart_ptr<IStatObj> pStatObj;
	float resultError;
	int sourceTriangles;
	int outputTriangles;
	string errorMessage;
};

class CMeshoptimizerBackend
{
public:
	bool Generate(IStatObj* pSource, const SMeshoptimizerSettings& settings, SMeshoptimizerResult& result) const;
};
// End of Code Modification - LOD Generator
