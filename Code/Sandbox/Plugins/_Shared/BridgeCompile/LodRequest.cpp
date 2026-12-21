// Copyright 2026 Mazabodo. Custom addition to CRYENGINE 5.7.1, shared with the CRYENGINE community.
// Anyone interested is welcome to use and improve it.

// Code Modification - Bridge Export Tool LODs: Request parsing and the rules shared by every caller (see LodAdapter.h).
// No Qt and no engine objects here, so the Resource Compiler can compile this file as well.
#include "StdAfx.h"
#include "LodAdapter.h"

#include <algorithm>

namespace BridgeLod
{
namespace
{
template<typename T> T Clamp(T value, T low, T high) { return value < low ? low : value > high ? high : value; }

bool ReadMethod(const string& key, EMethod& method)
{
	if (key == "reduce") method = EMethod::Reduce;
	else if (key == "voxel") method = EMethod::VoxelRemesh;
	else if (key == "cross_planes") method = EMethod::CrossPlanes;
	else if (key == "plane_cloud") method = EMethod::PlaneCloud;
	else if (key == "impostor") method = EMethod::Impostor;
	else return false;
	return true;
}

//! Bands must be a power of two up to 16: the billboard backend splits a plane into that many strips.
int ClampBands(int bands)
{
	int result = 1;
	while (result * 2 <= bands && result < 16)
		result *= 2;
	return result;
}

//! Texture sizes are powers of two between 256 and 2048 (what the bake and the texture compiler expect).
int ClampTexture(int size)
{
	int result = 256;
	while (result * 2 <= size && result < 2048)
		result *= 2;
	return result;
}
} // namespace

const char* MethodKey(EMethod method)
{
	switch (method)
	{
	case EMethod::VoxelRemesh: return "voxel";
	case EMethod::CrossPlanes: return "cross_planes";
	case EMethod::PlaneCloud:  return "plane_cloud";
	case EMethod::Impostor:    return "impostor";
	default:                   return "reduce";
	}
}

bool IsCardMethod(EMethod method)
{
	return method == EMethod::CrossPlanes || method == EMethod::PlaneCloud || method == EMethod::Impostor;
}

bool IsMethodAvailable(EMethod method, bool offline, string* pReason)
{
	// Every method needs the Sandbox backends (the Resource Compiler has no 3D engine). Offline requests are not
	// refused: they wait in the pending folder until Sandbox opens the project.
	if (pReason)
		*pReason = offline ? "Will be generated when Sandbox opens this project." : "";
	(void)method;
	return true;
}

float EstimateSwitchDistance(float lodDistance, int lod, int lodRatio, float faceAreaTargetSize)
{
	const float ratio = (lodRatio < 0 ? 100 : lodRatio) * 0.01f;
	if (ratio <= 0.0f || faceAreaTargetSize <= 0.0f || lodDistance <= 0.0f)
		return 0.0f;
	return lodDistance * float(lod) / (ratio * faceAreaTargetSize);
}

bool ParseRequest(const BridgeJson::SValue& lods, SRequest& request, string& error, std::vector<string>& warnings)
{
	error.clear();
	if (lods.type != BridgeJson::SValue::Object || !lods["enabled"].AsBool(false))
		return false;
	request.preset = lods["preset"].AsString("custom");
	request.lodRatio = lods.Has("lod_ratio") ? Clamp(lods["lod_ratio"].AsInt(100), -1, 255) : -1;
	request.replaceExisting = lods["replace_existing"].AsBool(false);
	request.levels.clear();
	const BridgeJson::SValue& levels = lods["levels"];
	const int count = Clamp(lods["count"].AsInt(int(levels.items.size())), 0, kMaxLevels);
	if (levels.type != BridgeJson::SValue::Array || levels.items.empty() || count <= 0)
	{
		error = "The LOD request has no levels.";
		return false;
	}
	if (int(levels.items.size()) > count)
		warnings.push_back(string().Format("Only the first %d of %d LOD levels are used.", count, int(levels.items.size())));
	for (int i = 0; i < count && i < int(levels.items.size()); ++i)
	{
		const BridgeJson::SValue& item = levels[size_t(i)];
		SLevel level;
		if (!ReadMethod(item["method"].AsString("reduce"), level.method))
		{
			error.Format("LOD%d: unknown method \"%s\".", i + 1, item["method"].AsString().c_str());
			return false;
		}
		const bool triangles = item["target"].AsString("percent") == "triangles";
		level.target = triangles ? ETarget::Triangles : ETarget::Percent;
		// A voxel level without a percent decimates like the LOD Generator's default chain (half per level).
		const float defaultPercent = level.method == EMethod::VoxelRemesh ? 100.0f * powf(0.5f, float(i + 1)) : 50.0f;
		level.percent = Clamp(float(item["percent"].AsNumber(defaultPercent)), 1.0f, 99.0f);
		level.triangles = Clamp(item["triangles"].AsInt(0), 12, 10000000);
		if (triangles && item["triangles"].AsInt(0) < 12)
			warnings.push_back(string().Format("LOD%d: triangle targets below 12 are raised to 12.", i + 1));
		level.maxError = Clamp(float(item["max_error"].AsNumber(0.02)), 0.001f, 1.0f);
		level.protectBorders = item["protect_borders"].AsBool(true);
		level.transferNormals = item["transfer_normals"].AsBool(level.method == EMethod::Reduce);
		level.voxelResolution = Clamp(item["resolution"].AsInt(96), 32, 256);
		const string surface = item["surface"].AsString("auto");
		level.surfaceMode = surface == "solid" ? 1 : surface == "shell" ? 2 : 0;
		level.planeCount = Clamp(item["planes"].AsInt(level.method == EMethod::PlaneCloud ? 8 : 2), level.method == EMethod::PlaneCloud ? 3 : 1, level.method == EMethod::PlaneCloud ? 18 : 3);
		level.crossPlanes = level.method == EMethod::CrossPlanes ? level.planeCount : 2;
		level.fidelity = Clamp(float(item["fidelity"].AsNumber(0.5)), 0.0f, 1.0f);
		level.bands = ClampBands(item["bands"].AsInt(1));
		level.impostorColumns = Clamp(item["columns"].AsInt(8), 4, 16);
		level.impostorRows = Clamp(item["rows"].AsInt(8), 4, 16);
		const string coverage = item["coverage"].AsString("hemisphere");
		level.coverage = coverage == "horizontal" ? 0 : coverage == "sphere" ? 2 : 1;
		const int defaultTexture = level.method == EMethod::Impostor ? 2048 : level.method == EMethod::PlaneCloud ? 1024 : 512;
		level.textureResolution = ClampTexture(item["texture_resolution"].AsInt(defaultTexture));
		level.materialCount = Clamp(item["material_count"].AsInt(1), 1, 4);
		request.levels.push_back(level);
	}
	for (size_t i = 0; i + 1 < request.levels.size(); ++i)
	{
		if (IsCardMethod(request.levels[i].method))
		{
			error.Format("LOD%d: %s can only be the last LOD.", int(i + 1), MethodKey(request.levels[i].method));
			return false;
		}
	}
	// Triangle targets that do not decrease make the engine show the same detail at a larger distance.
	int previous = INT_MAX;
	for (size_t i = 0; i < request.levels.size(); ++i)
	{
		const SLevel& level = request.levels[i];
		if (level.method != EMethod::Reduce || level.target != ETarget::Triangles)
			continue;
		if (level.triangles >= previous)
			warnings.push_back(string().Format("LOD%d: the triangle target does not decrease from the level before.", int(i + 1)));
		previous = level.triangles;
	}
	for (const SLevel& level : request.levels)
	{
		if ((level.method == EMethod::Impostor && level.coverage == 2) || (IsCardMethod(level.method) && level.bands > 1))
			warnings.push_back("Sphere coverage and more than one band are untested.");
		if (level.method == EMethod::Impostor)
			warnings.push_back("Impostor LODs need a uniform scale on the placed object.");
	}
	return true;
}
} // namespace BridgeLod
// End of Code Modification - Bridge Export Tool LODs
