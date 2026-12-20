// Copyright 2026 Mazabodo. Custom addition to CRYENGINE 5.7.1, shared with the CRYENGINE community.
// Anyone interested is welcome to use and improve it.

// Code Modification - LOD Generator Voxel Remesh: Define the editor-only topology reconstruction backend used before LOD decimation.
#pragma once

#include <CryCore/smartptr.h>
#include <CryString/CryString.h>

struct IStatObj;

enum class EVoxelSurfaceMode
{
	Auto,
	Solid,
	Shell
};

struct SVoxelRemeshSettings
{
	SVoxelRemeshSettings()
		: resolution(96)
		, mergeDistanceVoxels(1)
		, shellThicknessVoxels(1)
		, smoothingPasses(1)
		, surfaceMode(EVoxelSurfaceMode::Auto)
	{
	}

	int resolution;
	int mergeDistanceVoxels;
	int shellThicknessVoxels;
	int smoothingPasses;
	EVoxelSurfaceMode surfaceMode;
};

struct SVoxelRemeshResult
{
	SVoxelRemeshResult()
		: sourceTriangles(0)
		, outputTriangles(0)
		, voxelSize(0.0f)
	{
	}

	_smart_ptr<IStatObj> pStatObj;
	int sourceTriangles;
	int outputTriangles;
	float voxelSize;
	string errorMessage;
};

class CVoxelRemeshBackend
{
public:
	bool Generate(IStatObj* pSource, const SVoxelRemeshSettings& settings, SVoxelRemeshResult& result) const;
};
// End of Code Modification - LOD Generator Voxel Remesh
