// Copyright 2026 Mazabodo. Custom addition to CRYENGINE 5.7.1, shared with the CRYENGINE community.
// Anyone interested is welcome to use and improve it.

// Code Modification - Bridge Export Tool LODs: The single entry point the Bridge Export Tool uses to build LOD files
// (<name>_lod1..5.cgf) for an exported model. Callers see only these plain types: the LOD Generator backends are
// included by LodAdapter.cpp alone, so a later shared LOD core replaces that one file and nothing else.
// ParseRequest, IsMethodAvailable and EstimateSwitchDistance (LodRequest.cpp) use no IStatObj and no Qt, so the
// Resource Compiler can compile them; Generate (LodAdapter.cpp) needs a running Sandbox.
#pragma once

#include "BridgeJson.h"

#include <functional>
#include <vector>

namespace BridgeLod
{
//! The engine loads <name>_lod1 .. <name>_lod5 (MAX_STATOBJ_LODS_NUM is 6, LOD0 included).
constexpr int kMaxLevels = 5;

enum class EMethod { Reduce, VoxelRemesh, CrossPlanes, PlaneCloud, Impostor };
enum class ETarget { Percent, Triangles };

struct SLevel
{
	EMethod method = EMethod::Reduce;
	ETarget target = ETarget::Percent;
	float   percent = 50.0f;      // share of the LOD0 triangles, 1-99
	int     triangles = 0;        // absolute target when target == Triangles
	float   maxError = 0.02f;     // meshoptimizer relative error limit
	bool    protectBorders = true;
	bool    transferNormals = true;
	int     voxelResolution = 96; // voxels along the longest side
	int     surfaceMode = 0;      // 0 Auto, 1 Solid, 2 Shell
	int     planeCount = 8;       // plane cloud: outward directions
	int     crossPlanes = 2;      // cross planes: 1-3
	int     bands = 1;            // 1, 2, 4, 8, 16
	float   fidelity = 0.5f;      // plane cloud: 0 through the centre, 1 on the surface
	int     impostorColumns = 8;
	int     impostorRows = 8;
	int     coverage = 1;         // 0 Horizontal, 1 Hemisphere, 2 Sphere
	int     textureResolution = 1024;
	int     materialCount = 1;
};

struct SRequest
{
	string              sourceCgf;      // absolute path of LOD0
	string              preset;         // "prop", "vegetation" or "custom"; informative only
	std::vector<SLevel> levels;         // levels[0] is LOD1
	int                 lodRatio = -1;  // per-instance LodRatio for the object placed by the same send; -1 leaves it
	bool                replaceExisting = false; // replace <name>_lodN.cgf files the bridge did not write
};

struct SLevelResult
{
	int    lod = 0;
	string method;
	string cgf;              // absolute path written
	string mtl;              // baked material (empty for mesh levels, which keep the LOD0 material)
	int    triangles = 0;
	float  estDistance = 0.0f; // metres at which the engine switches to this LOD, at the request's LodRatio
	float  milliseconds = 0.0f;
	string error;
	bool   skipped = false;  // a file the bridge did not write was kept
};

struct SResult
{
	bool                      ok = false;
	std::vector<SLevelResult> levels;
	std::vector<string>       warnings;
	string                    error;
	string                    manifest;
	int                       sourceTriangles = 0;
	std::vector<string>       removed; // stale files of an earlier, longer chain
};

const char* MethodKey(EMethod method);
//! Card methods replace the model with textured planes; a mesh LOD after one is meaningless, so they are last only.
bool        IsCardMethod(EMethod method);
//! Whether the method can be generated in this context. offline: the DCC exported without Sandbox, so the job is
//! written to the pending folder and runs when Sandbox opens the project (every method can wait for that).
bool        IsMethodAvailable(EMethod method, bool offline, string* pReason);
//! Distance (m) at which LOD n is selected, mirroring CBrush::GetLodDistances: lodDistance (IStatObj::GetLodDistance,
//! the square root of the geometric-mean face area) * n / (LodRatio / 100 * e_LodFaceAreaTargetSize).
float       EstimateSwitchDistance(float lodDistance, int lod, int lodRatio, float faceAreaTargetSize);
//! Reads options["lods"] (see the Bridge Export Tool protocol). Values are clamped; card methods that are not last
//! fail the request. An absent block or "enabled": false returns false with an empty error (nothing to do).
bool        ParseRequest(const BridgeJson::SValue& lods, SRequest& request, string& error, std::vector<string>& warnings);

//! Builds and writes the LOD files of request.sourceCgf, then reloads the cached model so placed objects use them.
//! Sandbox only, editor thread only; blocks while it runs. progress(fraction) may return false to cancel.
bool        Generate(const SRequest& request, SResult& result, const std::function<bool(float)>& progress);
} // namespace BridgeLod
// End of Code Modification - Bridge Export Tool LODs
