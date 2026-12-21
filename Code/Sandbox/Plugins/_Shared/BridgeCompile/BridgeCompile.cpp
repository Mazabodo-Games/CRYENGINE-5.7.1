// Copyright 2026 Mazabodo. Custom addition to CRYENGINE 5.7.1, shared with the CRYENGINE community.
// Anyone interested is welcome to use and improve it.

// Code Modification - Bridge Export Tool Shared Compile: See BridgeCompile.h. Moved here from the Sandbox plugin's
// importer so the Resource Compiler converter writes the same files without Sandbox.
#include "StdAfx.h"
#include "BridgeCompile.h"

#include "../../../../CryEngine/Cry3DEngine/MeshCompiler/MeshCompiler.h"
#include <Cry3DEngine/IMaterial.h>
#include <algorithm>
#include <chrono>
#include <CryCore/Platform/CryWindows.h>
#include <map>
#include <set>
#include <tuple>
// Code Modification - Bridge Export Tool Characters: Bone name CRCs and the welding table of skinned meshes.
#include <CryCore/CryCrc32.h>
#include <limits>
#include <unordered_map>
// End of Code Modification - Bridge Export Tool Characters

namespace BridgeCompile
{
namespace
{
struct SStreamView
{
	const uint8* pData = nullptr;
	size_t       bytes = 0;
};

bool GetStream(const BridgeJson::SValue& streams, const char* szName, const uint8* pBlob, size_t blobSize, size_t expectedBytes,
               bool required, SStreamView& view, string& error)
{
	const BridgeJson::SValue& range = streams[szName];
	if (range.type != BridgeJson::SValue::Array || range.items.size() != 2)
	{
		if (required)
			error.Format("Missing stream '%s'.", szName);
		return !required;
	}
	// Range checked in doubles first: a negative, non-finite or huge value from a malformed package must not wrap
	// around when converted to size_t.
	const double offsetValue = range[size_t(0)].AsNumber(-1.0);
	const double bytesValue = range[size_t(1)].AsNumber(-1.0);
	const double blobValue = double(blobSize);
	if (!(offsetValue >= 0.0 && bytesValue >= 0.0 && offsetValue <= blobValue && bytesValue <= blobValue))
	{
		error.Format("Stream '%s' has an invalid range.", szName);
		return false;
	}
	const size_t offset = static_cast<size_t>(offsetValue);
	const size_t bytes = static_cast<size_t>(bytesValue);
	if (bytes > blobSize - offset || bytes != expectedBytes)
	{
		error.Format("Stream '%s' has %zu bytes at %zu; expected %zu inside a %zu byte block.", szName, bytes, offset, expectedBytes, blobSize);
		return false;
	}
	view.pData = pBlob + offset;
	view.bytes = bytes;
	return true;
}

string FormatColor(const BridgeJson::SValue& color, float fallback)
{
	auto channel = [&](size_t index) { return index < color.items.size() ? color[index].AsNumber(fallback) : double(fallback); };
	string text;
	text.Format("%g,%g,%g", channel(0), channel(1), channel(2));
	return text;
}

std::wstring Wide(const string& text)
{
	if (text.empty())
		return std::wstring();
	const int count = MultiByteToWideChar(CP_UTF8, 0, text.c_str(), int(text.size()), nullptr, 0);
	std::wstring wide(count, L'\0');
	MultiByteToWideChar(CP_UTF8, 0, text.c_str(), int(text.size()), &wide[0], count);
	for (wchar_t& c : wide)
		if (c == L'/')
			c = L'\\';
	return wide;
}

string Narrow(const std::wstring& wide)
{
	if (wide.empty())
		return string();
	const int count = WideCharToMultiByte(CP_UTF8, 0, wide.c_str(), int(wide.size()), nullptr, 0, nullptr, nullptr);
	std::vector<char> buffer(count);
	WideCharToMultiByte(CP_UTF8, 0, wide.c_str(), int(wide.size()), buffer.data(), count, nullptr, nullptr);
	string text(buffer.data(), buffer.size());
	text.replace('\\', '/');
	return text;
}

string FileName(const string& path)
{
	const size_t slash = path.find_last_of("/\\");
	return slash == string::npos ? path : path.substr(slash + 1);
}
} // namespace

string SafeName(const string& name)
{
	// Same result as the plugin's earlier Qt version (QString::trimmed, then QRegularExpression, which runs in UTF
	// mode: one '_' per character outside [A-Za-z0-9_-]), so re-sending a model exported before keeps its names.
	std::vector<uint32> codes;
	for (size_t i = 0; i < name.size(); )
	{
		const uint8 lead = uint8(name[i]);
		const int length = lead < 0x80 ? 1 : (lead >> 5) == 0x6 ? 2 : (lead >> 4) == 0xE ? 3 : (lead >> 3) == 0x1E ? 4 : 1;
		uint32 code = length == 1 ? lead : lead & (0x7F >> length);
		bool valid = i + length <= name.size();
		for (int k = 1; valid && k < length; ++k)
		{
			const uint8 next = uint8(name[i + k]);
			valid = (next & 0xC0) == 0x80;
			code = (code << 6) | (next & 0x3F);
		}
		codes.push_back(valid ? code : 0xFFFD);
		i += valid ? length : 1;
	}
	auto isSpace = [](uint32 c)
	{
		return (c >= 0x09 && c <= 0x0D) || c == 0x20 || c == 0x85 || c == 0xA0 || c == 0x1680 || (c >= 0x2000 && c <= 0x200A)
		       || c == 0x2028 || c == 0x2029 || c == 0x202F || c == 0x205F || c == 0x3000;
	};
	size_t first = 0, last = codes.size();
	while (first < last && isSpace(codes[first]))
		++first;
	while (last > first && isSpace(codes[last - 1]))
		--last;
	string safe;
	for (size_t i = first; i < last; ++i)
	{
		const uint32 c = codes[i];
		if ((c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '_' || c == '-')
			safe += char(c);
		else
			safe += '_';
	}
	return safe.empty() ? string("BridgeAsset") : safe;
}

bool ParsePackage(const std::vector<uint8>& bytes, BridgeJson::SValue& header, size_t& blobOffset, string& error)
{
	if (bytes.size() < 4)
	{
		error = "The package is empty.";
		return false;
	}
	const uint32 headerBytes = uint32(bytes[0]) | (uint32(bytes[1]) << 8) | (uint32(bytes[2]) << 16) | (uint32(bytes[3]) << 24);
	if (size_t(headerBytes) + 4 > bytes.size())
	{
		error = "The package header is cut short.";
		return false;
	}
	if (!BridgeJson::Parse(reinterpret_cast<const char*>(bytes.data()) + 4, headerBytes, header, error))
	{
		error = "Bad package header: " + error;
		return false;
	}
	blobOffset = 4 + headerBytes;
	return true;
}

string TargetFolder(const BridgeJson::SValue& options)
{
	string folder = options["target_folder"].AsString("Objects/_temp");
	folder.replace('\\', '/');
	folder.Trim("/");
	return folder.empty() ? string("Objects/_temp") : folder;
}

std::vector<SAssetPlan> PlanAssets(const BridgeJson::SValue& objects, const string& targetFolder)
{
	// A DCC hierarchy arrives as a top object followed by children that name it as "parent" (positions already relative
	// to its pivot). The whole hierarchy becomes one asset: one CGF with one part per object.
	std::vector<SAssetPlan> assets;
	std::map<string, size_t> assetOfGuid;
	for (const BridgeJson::SValue& object : objects.items)
	{
		const string parent = object["parent"].AsString();
		auto owner = parent.empty() ? assetOfGuid.end() : assetOfGuid.find(parent);
		if (owner != assetOfGuid.end())
		{
			assets[owner->second].parts.push_back(&object);
			continue;
		}
		assetOfGuid[object["guid"].AsString(object["name"].AsString().c_str())] = assets.size();
		assets.emplace_back();
		assets.back().parts.push_back(&object);
	}
	for (SAssetPlan& asset : assets)
	{
		asset.name = SafeName((*asset.parts.front())["name"].AsString());
		asset.gameFolder = targetFolder + "/" + asset.name;
		asset.cgfGamePath = asset.gameFolder + "/" + asset.name + ".cgf";
		asset.mtlGamePath = asset.gameFolder + "/" + asset.name;
		// Parts with the same material name share its slot, so a child keeps its own materials without duplicating the
		// parent's.
		std::map<string, int> slotOfName;
		asset.materialRemaps.resize(asset.parts.size());
		std::set<string> usedNames;
		for (size_t p = 0; p < asset.parts.size(); ++p)
		{
			for (const BridgeJson::SValue& material : (*asset.parts[p])["materials"].items)
			{
				string name = material["name"].AsString();
				if (name.empty())
					name.Format("#%d", int(asset.materials.size()));
				auto found = slotOfName.find(name);
				if (found == slotOfName.end())
				{
					found = slotOfName.emplace(name, int(asset.materials.size())).first;
					asset.materials.push_back(&material);
				}
				asset.materialRemaps[p].push_back(found->second);
			}
			const string base = SafeName((*asset.parts[p])["name"].AsString());
			string partName = base;
			for (int n = 2; !usedNames.insert(string(partName).MakeLower()).second; ++n)
				partName.Format("%s_%d", base.c_str(), n);
			asset.partNames.push_back(partName);
		}
	}
	return assets;
}

bool BuildMesh(const BridgeJson::SValue& object, const uint8* pBlob, size_t blobSize, int materialCount,
               const std::vector<int>& materialRemap, CMesh& mesh, SMeshStats& stats, string& error)
{
	const int triangles = object["triangles"].AsInt();
	if (triangles <= 0)
	{
		error = "The object has no triangles.";
		return false;
	}
	// The position stream alone needs 36 bytes per triangle, so a count the block cannot hold is rejected before any
	// size below is computed (sizes are size_t, so they cannot overflow either).
	if (size_t(triangles) > blobSize / 36)
	{
		error.Format("The object claims %d triangles, more than its data holds.", triangles);
		return false;
	}
	const int corners = triangles * 3;
	const size_t cornerCount = size_t(corners);
	const BridgeJson::SValue& streams = object["streams"];
	SStreamView positions, normals, uvs, colors, materialIds;
	if (!GetStream(streams, "positions", pBlob, blobSize, cornerCount * 12, true, positions, error)
	    || !GetStream(streams, "normals", pBlob, blobSize, cornerCount * 12, true, normals, error)
	    || !GetStream(streams, "uvs", pBlob, blobSize, cornerCount * 8, false, uvs, error)
	    || !GetStream(streams, "colors", pBlob, blobSize, cornerCount * 4, false, colors, error)
	    || !GetStream(streams, "material_ids", pBlob, blobSize, size_t(triangles) * 4, false, materialIds, error))
	{
		return false;
	}

	// One subset per material actually used, in material order, so sub-material ids match the DCC slots. Parts of one
	// hierarchy share a merged material; their slots are remapped.
	const int maxMaterial = std::max(1, std::min(materialCount, static_cast<int>(MAX_SUB_MATERIALS)));
	std::vector<int> triangleMaterial(triangles, 0);
	if (materialIds.pData)
	{
		const uint32* pIds = reinterpret_cast<const uint32*>(materialIds.pData);
		for (int i = 0; i < triangles; ++i)
		{
			// Ids are clamped both ways: a corrupt id (e.g. 0xFFFFFFFF) must not index before the tables.
			const uint32 local = pIds[i];
			const int merged = local < materialRemap.size() ? materialRemap[local] : (materialRemap.empty() ? int(std::min<uint32>(local, uint32(maxMaterial - 1))) : materialRemap.back());
			triangleMaterial[i] = clamp_tpl(merged, 0, maxMaterial - 1);
		}
	}
	std::vector<int> subsetOfMaterial(maxMaterial, -1);
	for (int id : triangleMaterial)
		subsetOfMaterial[id] = 0;
	int subsetCount = 0;
	for (int& subset : subsetOfMaterial)
	{
		if (subset == 0)
			subset = subsetCount++;
	}
	mesh.m_subsets.resize(subsetCount);
	for (int material = 0; material < maxMaterial; ++material)
	{
		if (subsetOfMaterial[material] < 0)
			continue;
		SMeshSubset& subset = mesh.m_subsets[subsetOfMaterial[material]];
		subset = SMeshSubset();
		subset.nMatID = material;
		// The render mesh never collides by itself; collision comes from the proxies the Collision option builds (which
		// can be this same mesh), so render and collision stay independent.
		subset.nPhysicalizeType = PHYS_GEOM_TYPE_NONE;
	}

	mesh.SetFaceCount(triangles);
	mesh.SetVertexCount(corners);
	mesh.SetTexCoordsCount(corners);
	if (colors.pData)
		mesh.ReallocStream(CMesh::COLORS_0, corners);

	const Vec3* pPositions = reinterpret_cast<const Vec3*>(positions.pData);
	const Vec3* pNormals = reinterpret_cast<const Vec3*>(normals.pData);
	const Vec2* pUvs = reinterpret_cast<const Vec2*>(uvs.pData);
	for (int corner = 0; corner < corners; ++corner)
	{
		mesh.m_pPositions[corner] = pPositions[corner];
		mesh.m_pNorms[corner] = SMeshNormal(pNormals[corner].GetNormalizedSafe(Vec3(0.0f, 0.0f, 1.0f)));
		// The DCCs keep V pointing up; the engine samples with V pointing down (same flip as the FBX path).
		mesh.m_pTexCoord[corner] = pUvs ? SMeshTexCoord(pUvs[corner].x, 1.0f - pUvs[corner].y) : SMeshTexCoord(0.0f, 0.0f);
		if (colors.pData)
		{
			const uint8* pColor = colors.pData + corner * 4;
			mesh.m_pColor0[corner] = SMeshColor(pColor[0], pColor[1], pColor[2], pColor[3]);
		}
	}
	for (int triangle = 0; triangle < triangles; ++triangle)
	{
		SMeshFace& face = mesh.m_pFaces[triangle];
		face.v[0] = triangle * 3 + 0;
		face.v[1] = triangle * 3 + 1;
		face.v[2] = triangle * 3 + 2;
		face.nSubset = static_cast<uint8>(subsetOfMaterial[triangleMaterial[triangle]]);
	}

	// The mesh compiler welds identical corners and computes MikkTSpace tangents from the DCC normals, which it keeps
	// unchanged, so the normal map matches bakers that use the same tangent space.
	const auto compileStart = std::chrono::steady_clock::now();
	mesh_compiler::CMeshCompiler compiler;
	if (!compiler.Compile(mesh, mesh_compiler::MESH_COMPILE_TANGENTS | mesh_compiler::MESH_COMPILE_OPTIMIZE
	                      | mesh_compiler::MESH_COMPILE_USE_CUSTOM_NORMALS | mesh_compiler::MESH_COMPILE_IGNORE_TANGENT_SPACE_ERRORS))
	{
		error.Format("Mesh compilation failed: %s", compiler.GetLastError());
		return false;
	}
	stats.compileMilliseconds = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - compileStart).count();

	// Bounds and texel density, as the engine's own importer finalises a compiled mesh.
	AABB bounds(AABB::RESET);
	for (size_t i = 0; i < mesh.m_subsets.size(); ++i)
	{
		SMeshSubset& subset = mesh.m_subsets[i];
		AABB subsetBounds(AABB::RESET);
		for (int v = subset.nFirstVertId; v < subset.nFirstVertId + subset.nNumVerts; ++v)
			subsetBounds.Add(mesh.m_pPositions[v]);
		subset.vCenter = subsetBounds.GetCenter();
		subset.fRadius = subsetBounds.GetRadius();
		bounds.Add(subsetBounds);
		float positionArea = 0.0f, textureArea = 0.0f;
		const char* szError = "";
		subset.fTexelDensity = mesh.ComputeSubsetTexMappingAreas(i, positionArea, textureArea, szError) && positionArea > 0.0f
		                       ? textureArea / positionArea : 0.0f;
	}
	mesh.m_bbox = bounds;
	mesh.RecomputeTexMappingDensity();
	stats.vertices = mesh.GetVertexCount();
	stats.triangles = mesh.GetIndexCount() / 3;
	return true;
}

// Code Modification - Bridge Export Tool Character Materials: Same material file as before for props; characters add
// the shader per part and the white map for untextured parts (see BridgeCompile.h).
void FillMaterialXml(XmlNodeRef root, const std::vector<const BridgeJson::SValue*>& materials, bool characterMaterials)
{
	root->setAttr("MtlFlags", 524544);
	root->setAttr("vertModifType", 0);
	XmlNodeRef subMaterials = root->newChild("SubMaterials");
	for (size_t i = 0; i < materials.size() && i < MAX_SUB_MATERIALS; ++i)
	{
		const BridgeJson::SValue& material = *materials[i];
		const bool alphaTest = material["opacity_mode"].AsString() == "alpha_test";
		const bool twoSided = material["two_sided"].AsBool(alphaTest);
		// Code Modification - Bridge Export Tool Character Materials: Only shaders whose texture slots the Texture
		// Toolkit fills are accepted; anything else stays Illum.
		string shader = "Illum";
		if (characterMaterials)
		{
			const string requested = material["shader"].AsString("Illum");
			if (requested == "HumanSkin" || requested == "Hair" || requested == "Eye")
				shader = requested;
		}
		const bool alphaBlend = characterMaterials && material["opacity_mode"].AsString() == "blend";
		// End of Code Modification - Bridge Export Tool Character Materials
		int flags = 524416;
		if (twoSided)
			flags |= MTL_FLAG_2SIDED;
		const double roughness = clamp_tpl(material["roughness"].AsNumber(0.5), 0.0, 1.0);
		const double metallic = clamp_tpl(material["metallic"].AsNumber(0.0), 0.0, 1.0);
		const BridgeJson::SValue& baseColor = material["base_color"];

		string fallbackName;
		fallbackName.Format("Material_%d", int(i));
		XmlNodeRef node = subMaterials->newChild("Material");
		node->setAttr("Name", SafeName(material["name"].AsString(fallbackName.c_str())).c_str());
		node->setAttr("MtlFlags", flags);
		// Code Modification - Bridge Export Tool Character Materials: Per-part shader (always Illum for props).
		node->setAttr("Shader", shader.c_str());
		// End of Code Modification - Bridge Export Tool Character Materials
		node->setAttr("SurfaceType", "mat_default");
		// Metallic surfaces keep their tint in the specular colour (metal/rough to spec/gloss, untextured case).
		const string diffuse = metallic > 0.5 ? string("0.02,0.02,0.02") : FormatColor(baseColor, 1.0f);
		const string specular = metallic > 0.5 ? FormatColor(baseColor, 1.0f) : string("0.04,0.04,0.04");
		node->setAttr("Diffuse", diffuse.c_str());
		node->setAttr("Specular", specular.c_str());
		// Code Modification - Bridge Export Tool Character Materials: Overlay parts (eye occlusion, tear line) blend with
		// the opacity the Texture Toolkit writes into the albedo alpha; a material opacity just below 1 turns blending on.
		node->setAttr("Opacity", alphaBlend ? 0.99f : 1.0f);
		// Hair strands are thin: a lower threshold keeps lashes and brows from breaking up at a distance.
		if (alphaTest)
			node->setAttr("AlphaTest", characterMaterials && shader == "Hair" ? 0.25f : 0.5f);
		// End of Code Modification - Bridge Export Tool Character Materials
		node->setAttr("Shininess", static_cast<float>((1.0 - roughness) * 255.0));
		const BridgeJson::SValue& emissive = material["emissive"];
		if (emissive.items.size() >= 3 && (emissive[size_t(0)].AsNumber() + emissive[size_t(1)].AsNumber() + emissive[size_t(2)].AsNumber()) > 0.0)
		{
			node->setAttr("Emissive", FormatColor(emissive, 0.0f).c_str());
			node->setAttr("Emittance", (FormatColor(emissive, 0.0f) + ",1").c_str());
		}
		node->setAttr("vertModifType", 0);
		// Code Modification - Bridge Export Tool Character Materials: A part with no texture at all (Y Bot style
		// characters) would show the engine's missing-texture default in its empty diffuse slot; the white map lets the
		// material colour show instead. Textured parts keep the slot empty for the Texture Toolkit link.
		XmlNodeRef textures = node->newChild("Textures");
		if (characterMaterials && material["textures"].items.empty())
		{
			XmlNodeRef white = textures->newChild("Texture");
			white->setAttr("Map", "Diffuse");
			white->setAttr("File", "%ENGINE%/EngineAssets/Textures/white.dds");
		}
		// End of Code Modification - Bridge Export Tool Character Materials
		XmlNodeRef publicParams = node->newChild("PublicParams");
		publicParams->setAttr("EmittanceMapGamma", 1);
	}
}
// End of Code Modification - Bridge Export Tool Character Materials

bool BuildCollisionSource(const BridgeJson::SValue& object, const uint8* pBlob, size_t blobSize,
                          std::vector<Vec3>& positions, std::vector<int>& indices)
{
	// Welding by position keeps the surface closed (the render mesh splits vertices by normal and UV). Degenerate
	// triangles are dropped.
	const int triangles = object["triangles"].AsInt();
	SStreamView stream;
	string error;
	if (triangles <= 0 || size_t(triangles) > blobSize / 36
	    || !GetStream(object["streams"], "positions", pBlob, blobSize, size_t(triangles) * 36, true, stream, error))
		return false;
	const Vec3* pCorners = reinterpret_cast<const Vec3*>(stream.pData);
	std::map<std::tuple<float, float, float>, int> welded;
	for (int triangle = 0; triangle < triangles; ++triangle)
	{
		int corner[3];
		for (int k = 0; k < 3; ++k)
		{
			const Vec3& p = pCorners[triangle * 3 + k];
			auto inserted = welded.emplace(std::make_tuple(p.x, p.y, p.z), static_cast<int>(positions.size()));
			if (inserted.second)
				positions.push_back(p);
			corner[k] = inserted.first->second;
		}
		if (corner[0] != corner[1] && corner[1] != corner[2] && corner[0] != corner[2])
			indices.insert(indices.end(), corner, corner + 3);
	}
	return !indices.empty();
}

CollisionGen::SCollisionParams ReadCollisionParams(const BridgeJson::SValue& options)
{
	using CollisionGen::SCollisionParams;
	const BridgeJson::SValue& collision = options["collision"];
	SCollisionParams params = SCollisionParams::Preset(collision["quality"].AsString("medium").c_str());
	// Convex hulls are the default collision (user, 2026-12-16).
	params.mode = CollisionGen::ParseCollisionMode(collision["mode"].AsString("convex").c_str());
	auto number = [&](const char* key, double fallback) { return collision[key].AsNumber(fallback); };
	params.resolution = clamp_tpl(int(number("resolution", params.resolution)), 10, 200);
	params.voxelSize = float(number("voxel_size", params.voxelSize));
	params.targetTriangles = int(number("target_triangles", params.targetTriangles));
	params.keepPercent = float(number("keep_percent", params.keepPercent));
	params.boxFill = float(number("box_fill", params.boxFill));
	params.boxCoverage = float(number("box_coverage", params.boxCoverage));
	params.boxMinPiecePercent = float(number("box_min_piece", params.boxMinPiecePercent));
	params.boxMerge = collision["box_merge"].AsBool(params.boxMerge);
	params.boxRoundShapes = collision["box_round_shapes"].AsBool(params.boxRoundShapes);
	params.maxPieces = int(number("max_boxes", params.maxPieces));
	params.convexMaxHulls = int(number("convex_max_hulls", params.convexMaxHulls));
	params.convexConcavity = float(number("convex_concavity", params.convexConcavity));
	params.convexMinHullPercent = float(number("convex_min_hull", params.convexMinHullPercent));
	return params;
}

int CopyTextures(const std::vector<const BridgeJson::SValue*>& materials, const string& folder, std::vector<string>& warnings)
{
	int copied = 0;
	std::set<string> seen;
	string target = folder;
	target.replace('\\', '/');
	target.TrimRight('/');
	for (const BridgeJson::SValue* pMaterial : materials)
	{
		for (const BridgeJson::SValue& texture : (*pMaterial)["textures"].items)
		{
			const string sourceText = texture["path"].AsString();
			if (sourceText.empty())
				continue;
			const string source = AbsolutePath(sourceText);
			string key = source;
			if (!seen.insert(key.MakeLower()).second)
				continue;
			const int64 size = FileSize(source);
			if (size < 0)
			{
				warnings.push_back("Texture not found: " + sourceText);
				continue;
			}
			const string copy = target + "/" + FileName(source);
			const string converted = target + "/_SourceTextures/" + FileName(source);
			if (AbsolutePath(copy).CompareNoCase(source) == 0)
				continue;
			if (FileSize(copy) == size || FileSize(converted) == size)
				continue;
			EnsureFolder(target);
			if (CopyFileOver(source, copy))
				++copied;
			else
				warnings.push_back("Could not copy texture: " + sourceText);
		}
	}
	return copied;
}

bool FileExists(const string& path)
{
	return GetFileAttributesW(Wide(path).c_str()) != INVALID_FILE_ATTRIBUTES;
}

int64 FileSize(const string& path)
{
	WIN32_FILE_ATTRIBUTE_DATA data;
	if (!GetFileAttributesExW(Wide(path).c_str(), GetFileExInfoStandard, &data) || (data.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY))
		return -1;
	return (int64(data.nFileSizeHigh) << 32) | data.nFileSizeLow;
}

bool EnsureFolder(const string& path)
{
	std::wstring wide = Wide(path);
	while (!wide.empty() && wide.back() == L'\\')
		wide.pop_back();
	if (wide.empty())
		return false;
	const DWORD attributes = GetFileAttributesW(wide.c_str());
	if (attributes != INVALID_FILE_ATTRIBUTES)
		return (attributes & FILE_ATTRIBUTE_DIRECTORY) != 0;
	const size_t slash = wide.find_last_of(L'\\');
	if (slash != std::wstring::npos && slash > 2)
		EnsureFolder(Narrow(wide.substr(0, slash)));
	return CreateDirectoryW(wide.c_str(), nullptr) || GetLastError() == ERROR_ALREADY_EXISTS;
}

bool CopyFileOver(const string& source, const string& target)
{
	const std::wstring wideTarget = Wide(target);
	SetFileAttributesW(wideTarget.c_str(), FILE_ATTRIBUTE_NORMAL);
	return CopyFileW(Wide(source).c_str(), wideTarget.c_str(), FALSE) != FALSE;
}

bool ReadBytes(const string& path, std::vector<uint8>& bytes)
{
	FILE* pFile = _wfopen(Wide(path).c_str(), L"rb");
	if (!pFile)
		return false;
	_fseeki64(pFile, 0, SEEK_END);
	const int64 size = _ftelli64(pFile);
	_fseeki64(pFile, 0, SEEK_SET);
	bytes.resize(size_t(std::max<int64>(size, 0)));
	const bool ok = size >= 0 && fread(bytes.data(), 1, bytes.size(), pFile) == bytes.size();
	fclose(pFile);
	return ok;
}

bool WriteText(const string& path, const string& text)
{
	FILE* pFile = _wfopen(Wide(path).c_str(), L"wb");
	if (!pFile)
		return false;
	const bool ok = fwrite(text.data(), 1, text.size(), pFile) == text.size();
	return fclose(pFile) == 0 && ok;
}

string AbsolutePath(const string& path)
{
	wchar_t buffer[4096];
	const DWORD length = GetFullPathNameW(Wide(path).c_str(), DWORD(CRY_ARRAY_COUNT(buffer)), buffer, nullptr);
	return length && length < CRY_ARRAY_COUNT(buffer) ? Narrow(std::wstring(buffer, length)) : path;
}

const CMesh& ProxyPlaceholderMesh()
{
	static CMesh s_placeholder;
	if (!s_placeholder.GetVertexCount())
	{
		s_placeholder.SetIndexCount(3);
		s_placeholder.SetVertexCount(3);
		for (int i = 0; i < 3; ++i)
		{
			s_placeholder.m_bbox.Add(s_placeholder.m_pPositions[i] = Vec3(0.01f * (i == 1), 0.01f * (i == 2), 0.0f));
			s_placeholder.m_pIndices[i] = i;
			s_placeholder.m_pNorms[i] = SMeshNormal(Vec3(0.0f, 0.0f, 1.0f));
		}
		s_placeholder.m_subsets.resize(1);
		SMeshSubset& subset = s_placeholder.m_subsets[0];
		subset = SMeshSubset();
		subset.nNumIndices = subset.nNumVerts = 3;
		subset.nPhysicalizeType = PHYS_GEOM_TYPE_NONE;
		subset.fRadius = 1.0f;
	}
	return s_placeholder;
}

// Code Modification - Bridge Export Tool Characters: See BridgeCompile.h. The rules here mirror the engine's own
// importers and runtime loaders, so a request that passes them compiles and loads without the loader's late warnings.
namespace
{
string CharacterJsonText(const string& text)
{
	string quoted = "\"";
	for (const char c : text)
	{
		if (c == '"' || c == '\\')
		{
			quoted += '\\';
			quoted += c;
		}
		else if (static_cast<unsigned char>(c) < 0x20)
		{
			string escaped;
			escaped.Format("\\u%04x", int(c));
			quoted += escaped;
		}
		else
		{
			quoted += c;
		}
	}
	return quoted + "\"";
}

string CharacterJsonList(const std::vector<string>& texts)
{
	string list = "[";
	for (size_t i = 0; i < texts.size(); ++i)
		list += (i ? "," : "") + CharacterJsonText(texts[i]);
	return list + "]";
}

//! Re-serialises a small parsed JSON value (the DCC's own "skin" block), so the report carries it unchanged.
string CharacterJsonValue(const BridgeJson::SValue& value, int depth = 0)
{
	if (depth > 16)
		return "null";
	switch (value.type)
	{
	case BridgeJson::SValue::Bool:
		return value.boolean ? "true" : "false";
	case BridgeJson::SValue::Number:
		{
			if (!(value.number == value.number) || value.number > 1e300 || value.number < -1e300)
				return "null";
			string text;
			text.Format("%.17g", value.number);
			return text;
		}
	case BridgeJson::SValue::String:
		return CharacterJsonText(value.text);
	case BridgeJson::SValue::Array:
		{
			string list = "[";
			for (size_t i = 0; i < value.items.size(); ++i)
				list += (i ? "," : "") + CharacterJsonValue(value.items[i], depth + 1);
			return list + "]";
		}
	case BridgeJson::SValue::Object:
		{
			string object = "{";
			bool first = true;
			for (const auto& member : value.members)
			{
				object += (first ? "" : ",") + CharacterJsonText(member.first) + ":" + CharacterJsonValue(member.second, depth + 1);
				first = false;
			}
			return object + "}";
		}
	default:
		return "null";
	}
}

string XmlAttribute(const string& text)
{
	string escaped;
	for (const char c : text)
	{
		switch (c)
		{
		case '&': escaped += "&amp;"; break;
		case '<': escaped += "&lt;"; break;
		case '>': escaped += "&gt;"; break;
		case '"': escaped += "&quot;"; break;
		default: escaped += c;
		}
	}
	return escaped;
}

//! Byte length of a stream as the header states it, or -1 when the entry is missing or malformed; the exact range is
//! checked afterwards by GetStream.
int64 StreamBytes(const BridgeJson::SValue& streams, const char* szName)
{
	const BridgeJson::SValue& range = streams[szName];
	if (range.type != BridgeJson::SValue::Array || range.items.size() != 2)
		return -1;
	const double bytes = range[size_t(1)].AsNumber(-1.0);
	return bytes >= 0.0 && bytes < 9.0e15 ? int64(bytes) : -1;
}

//! Vertex key of the welded skin mesh. Every field is 4 bytes wide, so the struct has no padding and compares bytewise.
struct SSkinVertexKey
{
	uint32 dccVertex;
	uint32 material;
	float  position[3];
	float  normal[3];
	float  uv[2];
	uint32 color;

	bool operator==(const SSkinVertexKey& other) const { return memcmp(this, &other, sizeof(*this)) == 0; }
};

struct SSkinVertexKeyHash
{
	size_t operator()(const SSkinVertexKey& key) const
	{
		// FNV-1a over the raw bytes: cheap and well spread for float data.
		const uint8* p = reinterpret_cast<const uint8*>(&key);
		uint64 hash = 14695981039346656037ULL;
		for (size_t i = 0; i < sizeof(key); ++i)
			hash = (hash ^ p[i]) * 1099511628211ULL;
		return size_t(hash);
	}
};

struct SInfluence
{
	int   bone;
	float weight;
};
} // namespace

bool ParseSkeleton(const BridgeJson::SValue& skeleton, SSkeletonPlan& out, std::vector<string>& errors)
{
	out = SSkeletonPlan();
	const BridgeJson::SValue& bones = skeleton["bones"];
	if (bones.type != BridgeJson::SValue::Array || bones.items.empty())
	{
		errors.push_back("The request has no skeleton bones (skeleton.bones is missing or empty).");
		return false;
	}
	// Far above the engine limit; only keeps a malformed request from allocating without bound. The limit itself is
	// reported by ValidateSkeleton with the real count.
	if (bones.items.size() > 65536)
	{
		errors.push_back(string().Format("The skeleton has %zu bones; the engine allows at most %d.", bones.items.size(), MAX_JOINT_AMOUNT - 1));
		return false;
	}
	out.root = skeleton["root"].AsString();
	out.renamedPrefix = skeleton["renamed_prefix"].AsString();

	const int count = int(bones.items.size());
	std::vector<SBridgeBone> source(count);
	const size_t errorsBefore = errors.size();
	for (int i = 0; i < count; ++i)
	{
		const BridgeJson::SValue& entry = bones[size_t(i)];
		SBridgeBone& bone = source[i];
		bone.name = entry["name"].AsString();
		bone.deform = entry["deform"].AsBool(true);
		const BridgeJson::SValue& parent = entry["parent"];
		if (parent.type == BridgeJson::SValue::Null)
			bone.parent = -1;
		else if (parent.type == BridgeJson::SValue::Number && parent.number == double(parent.AsInt()))
			bone.parent = parent.AsInt();
		else
			bone.parent = -2;
		if (bone.parent < -1 || bone.parent >= count || bone.parent == i)
		{
			errors.push_back(string().Format("Bone %d ('%s') has an invalid parent index.", i, bone.name.c_str()));
			continue;
		}

		const BridgeJson::SValue& values = entry["b2w"];
		bool valid = values.type == BridgeJson::SValue::Array && values.items.size() == 12;
		float m[12] = {};
		for (size_t k = 0; valid && k < 12; ++k)
		{
			const double value = values[k].AsNumber(std::numeric_limits<double>::quiet_NaN());
			valid = value == value && value > -1.0e6 && value < 1.0e6;
			m[k] = float(value);
		}
		if (!valid)
		{
			errors.push_back(string().Format("Bone '%s' has no valid bind matrix (b2w must be 12 finite numbers).", bone.name.c_str()));
			continue;
		}
		// Row-major 3x4: rotation columns are the bone axes in skeleton space, the last column is the position.
		Matrix34 b2w(m[0], m[1], m[2], m[3], m[4], m[5], m[6], m[7], m[8], m[9], m[10], m[11]);
		const Vec3 scale = b2w.GetScale();
		if (scale.x < 1e-6f || scale.y < 1e-6f || scale.z < 1e-6f)
		{
			errors.push_back(string().Format("Bone '%s' has a degenerate bind matrix (an axis of zero length).", bone.name.c_str()));
			continue;
		}
		// Orthonormalizing always yields a right-handed frame, so mirroring must be detected before it.
		bone.mirrored = b2w.Determinant() < 0.0f;
		bone.scaleError = std::max(std::max(fabsf(scale.x - 1.0f), fabsf(scale.y - 1.0f)), fabsf(scale.z - 1.0f));
		b2w.OrthonormalizeFast();
		bone.b2w = b2w;
	}
	if (errors.size() != errorsBefore)
		return false;

	// Depth-first order with siblings sorted by name, the order the engine's own importer writes; the loader reads
	// the hierarchy sequentially, so the root must come first and every parent before its children.
	std::vector<std::vector<int>> children(count);
	std::vector<int> roots;
	for (int i = 0; i < count; ++i)
		(source[i].parent < 0 ? roots : children[source[i].parent]).push_back(i);
	auto byName = [&source](int a, int b)
	{
		const int order = source[a].name.compareNoCase(source[b].name);
		return order != 0 ? order < 0 : a < b;
	};
	std::sort(roots.begin(), roots.end(), byName);
	for (std::vector<int>& list : children)
		std::sort(list.begin(), list.end(), byName);

	out.newIndexOfSource.assign(count, -1);
	std::vector<int> order;
	order.reserve(count);
	std::vector<int> stack(roots.rbegin(), roots.rend());
	while (!stack.empty())
	{
		const int bone = stack.back();
		stack.pop_back();
		if (out.newIndexOfSource[bone] >= 0)
			continue;
		out.newIndexOfSource[bone] = int(order.size());
		order.push_back(bone);
		stack.insert(stack.end(), children[bone].rbegin(), children[bone].rend());
	}
	if (int(order.size()) != count)
	{
		for (int i = 0; i < count; ++i)
		{
			if (out.newIndexOfSource[i] < 0)
			{
				errors.push_back(string().Format("Bone '%s' is not connected to a root (its parent chain forms a loop).", source[i].name.c_str()));
				break;
			}
		}
		return false;
	}
	out.bones.resize(count);
	for (int i = 0; i < count; ++i)
	{
		SBridgeBone bone = source[order[i]];
		bone.parent = bone.parent < 0 ? -1 : out.newIndexOfSource[bone.parent];
		out.bones[i] = bone;
	}
	// The character loader resets a root whose name starts with "Bip01" to identity at the origin (Character Studio
	// Bip01 cannot be placed that way, e.g. a Biped root lying rotated by 90 degrees). Storing it as identity here
	// gives the same skeleton the engine would build and lets the root test pass; skin vertices stay where they are,
	// because their offsets are computed from this same bind matrix.
	if (count > 0 && out.bones[0].parent < 0 && strncmp(out.bones[0].name.c_str(), "Bip01", 5) == 0
	    && !out.bones[0].mirrored && !(Matrix33(out.bones[0].b2w).IsIdentity(0.0001f) && out.bones[0].b2w.GetTranslation().IsZeroFast(0.00001f)))
	{
		out.bones[0].b2w.SetIdentity();
		out.rootResetToIdentity = true;
	}
	return true;
}

bool ValidateSkeleton(const SSkeletonPlan& plan, std::vector<string>& errors, std::vector<string>& warnings)
{
	const size_t errorsBefore = errors.size();
	const int count = int(plan.bones.size());
	if (count < 1 || count >= MAX_JOINT_AMOUNT)
	{
		errors.push_back(string().Format("The skeleton has %d bones; the engine needs 1 to %d.", count, MAX_JOINT_AMOUNT - 1));
		return false;
	}

	string rootNames;
	int rootCount = 0;
	for (const SBridgeBone& bone : plan.bones)
	{
		if (bone.parent < 0)
		{
			rootNames += (rootCount ? ", '" : "'") + bone.name + "'";
			++rootCount;
		}
	}
	if (rootCount != 1)
	{
		errors.push_back(string().Format("The skeleton has %d root bones (%s); the engine needs exactly one. Parent them under a single "
		                                 "root bone, e.g. an identity 'Bip01' at the origin.", rootCount, rootNames.c_str()));
	}

	std::map<uint32, int> boneOfCrc;
	for (int i = 0; i < count; ++i)
	{
		const SBridgeBone& bone = plan.bones[i];
		if (bone.name.empty())
		{
			errors.push_back(string().Format("Bone %d has no name.", i));
			continue;
		}
		if (bone.name.size() >= CryBoneDescData::kBoneNameMaxSize)
			errors.push_back(string().Format("Bone name '%.40s...' is longer than %d characters.", bone.name.c_str(), int(CryBoneDescData::kBoneNameMaxSize) - 1));
		// The character loader matches bones by the CRC32 of the lowercase name, so names that differ only by case (or
		// collide by CRC) are the same bone to it.
		const uint32 crc = CCrc32::ComputeLowercase(bone.name.c_str());
		const auto inserted = boneOfCrc.emplace(crc, i);
		if (!inserted.second)
			errors.push_back("Bones '" + plan.bones[inserted.first->second].name + "' and '" + bone.name + "' have the same name for the engine (names are compared without case).");
		if (bone.mirrored)
			errors.push_back("Bone '" + bone.name + "' has a mirrored (left-handed) bind matrix; the engine needs right-handed bones. Remove the negative scale in the DCC.");
		else if (!bone.b2w.IsOrthonormalRH(0.001f))
			errors.push_back("Bone '" + bone.name + "' has a bind matrix that is not a rotation.");
		if (bone.scaleError > 0.01f)
			warnings.push_back(string().Format("Bone '%s' is scaled (by up to %.0f%%); the scale was removed from its bind pose.", bone.name.c_str(), bone.scaleError * 100.0f));
	}

	if (plan.rootResetToIdentity)
		warnings.push_back("The root '" + plan.bones[0].name + "' was stored at identity at the origin, as the engine does for a Bip01 root; "
		                   "vertices weighted only to it keep their place in the bind pose.");
	if (rootCount == 1 && !plan.bones[0].mirrored)
	{
		// Same test and tolerance as the runtime skeleton loader (0.14 rad, about 8 degrees).
		const Quat rotation(Matrix33(plan.bones[0].b2w));
		if (!Quat::IsEquivalent(Quat(IDENTITY), rotation, 0.14f))
		{
			const float degrees = RAD2DEG(2.0f * acosf(std::min(1.0f, fabsf(rotation.w))));
			errors.push_back(string().Format("The root bone '%s' is rotated by %.1f degrees; the engine needs the root at identity orientation "
			                                 "(within 8 degrees). Add an identity root bone (e.g. 'Bip01' at the origin with no rotation) above it.",
			                                 plan.bones[0].name.c_str(), degrees));
		}
	}

	for (int i = 0; i < count; ++i)
	{
		if (i != 1 && plan.bones[i].name.compareNoCase("Bip01 Pelvis") == 0)
			warnings.push_back("'Bip01 Pelvis' is not the second bone; game code that expects the biped layout may not find it.");
	}
	return errors.size() == errorsBefore;
}

void FillSkinningInfo(const SSkeletonPlan& plan, CSkinningInfo& skin)
{
	const int count = int(plan.bones.size());
	skin.m_arrBonesDesc.resize(count);
	skin.m_arrBoneEntities.resize(count);
	skin.m_arrPhyBoneMeshes.clear();
	for (int i = 0; i < count; ++i)
	{
		const SBridgeBone& bone = plan.bones[i];
		const uint32 controllerId = CCrc32::Compute(bone.name.c_str());

		BONE_ENTITY& entity = skin.m_arrBoneEntities[i];
		memset(&entity, 0, sizeof(entity));
		entity.BoneID = i;
		entity.ParentID = bone.parent;
		entity.ControllerID = controllerId;
		entity.prop[0] = 0;
		// Physics defaults of the stock importers (free joint, no limits), then the tag that marks the joint frame as
		// unset; no bone carries a physics proxy.
		entity.phys.flags = -1;
		for (int k = 0; k < 3; ++k)
		{
			entity.phys.min[k] = -10000000000.0f;
			entity.phys.max[k] = 10000000000.0f;
			entity.phys.spring_angle[k] = 0.0f;
			entity.phys.spring_tension[k] = 1.0f;
			entity.phys.damping[k] = 1.0f;
		}
		entity.phys.framemtx[0][0] = 100.0f;
		entity.phys.nPhysGeom = -1;

		CryBoneDescData& desc = skin.m_arrBonesDesc[i];
		memset(&desc, 0, sizeof(desc));
		cry_strcpy(desc.m_arrBoneName, bone.name.c_str());
		desc.m_nControllerID = controllerId;
		desc.m_DefaultB2W = bone.b2w;
		desc.m_DefaultW2B = bone.b2w.GetInverted();
		desc.m_nOffsetParent = bone.parent < 0 ? 0 : bone.parent - i;
	}
	for (int i = 0; i < count; ++i)
	{
		if (plan.bones[i].parent >= 0)
			++skin.m_arrBoneEntities[plan.bones[i].parent].nChildren;
	}
}

bool BuildSkinnedMesh(const BridgeJson::SValue& object, const uint8* pBlob, size_t blobSize, const SSkeletonPlan& plan,
                      int maxInfluences, CMesh& mesh, SSkinStats& stats, string& error)
{
	stats = SSkinStats();
	maxInfluences = maxInfluences > 4 ? 8 : 4;
	const int triangles = object["triangles"].AsInt();
	if (triangles <= 0)
	{
		error = "The object has no triangles.";
		return false;
	}
	// 36 bytes of positions per triangle: a count the block cannot hold is rejected before sizes are computed.
	if (size_t(triangles) > blobSize / 36)
	{
		error.Format("The object claims %d triangles, more than its data holds.", triangles);
		return false;
	}
	const size_t cornerCount = size_t(triangles) * 3;
	const BridgeJson::SValue& streams = object["streams"];

	// Per DCC vertex streams: the count follows from bone_weights (4 bytes per vertex) and is checked against every
	// other per-vertex stream; 12 bytes per vertex at least, so a count the block cannot hold is rejected.
	const int64 weightBytes = StreamBytes(streams, "bone_weights");
	if (weightBytes <= 0 || weightBytes % 4 != 0)
	{
		error = "The object has no skin weights (stream 'bone_weights' is missing or malformed); is it bound to the skeleton?";
		return false;
	}
	const size_t dccVertices = size_t(weightBytes / 4);
	if (dccVertices > blobSize / 12 || dccVertices > 0x7FFFFFFF)
	{
		error.Format("The object claims %zu skinned vertices, more than its data holds.", dccVertices);
		return false;
	}
	SStreamView positions, normals, uvs, colors, materialIds, cornerVertex, boneIndices, boneWeights, extraIndices, extraWeights;
	if (!GetStream(streams, "positions", pBlob, blobSize, cornerCount * 12, true, positions, error)
	    || !GetStream(streams, "normals", pBlob, blobSize, cornerCount * 12, true, normals, error)
	    || !GetStream(streams, "uvs", pBlob, blobSize, cornerCount * 8, false, uvs, error)
	    || !GetStream(streams, "colors", pBlob, blobSize, cornerCount * 4, false, colors, error)
	    || !GetStream(streams, "material_ids", pBlob, blobSize, size_t(triangles) * 4, false, materialIds, error)
	    || !GetStream(streams, "corner_vertex", pBlob, blobSize, cornerCount * 4, true, cornerVertex, error)
	    || !GetStream(streams, "bone_indices", pBlob, blobSize, dccVertices * 8, true, boneIndices, error)
	    || !GetStream(streams, "bone_weights", pBlob, blobSize, dccVertices * 4, true, boneWeights, error)
	    || !GetStream(streams, "bone_indices_extra", pBlob, blobSize, dccVertices * 8, false, extraIndices, error)
	    || !GetStream(streams, "bone_weights_extra", pBlob, blobSize, dccVertices * 4, false, extraWeights, error))
	{
		return false;
	}
	if (!extraIndices.pData != !extraWeights.pData)
	{
		error = "The object sends only one of 'bone_indices_extra' and 'bone_weights_extra'.";
		return false;
	}
	// The block is 16-byte aligned per stream by the DCC side, but nothing guarantees it for a hand-made package, so
	// values are read with memcpy.
	auto readU32 = [](const uint8* p, size_t index) { uint32 v; memcpy(&v, p + index * 4, 4); return v; };
	auto readU16 = [](const uint8* p, size_t index) { uint16 v; memcpy(&v, p + index * 2, 2); return v; };
	auto readF32 = [](const uint8* p, size_t index) { float v; memcpy(&v, p + index * 4, 4); return v; };

	// Weights per DCC vertex: duplicates merged, strongest first, cut to the influence limit, tiny weights dropped
	// (the uncompiled saver drops weights below 0.01 anyway) and quantized to a sum of exactly 255 with the rounding
	// remainder on the largest weight. A vertex without weights follows the root, as the stock importer does.
	const int boneCount = int(plan.bones.size());
	const int sourceBoneCount = int(plan.newIndexOfSource.size());
	stats.dccVertices = int(dccVertices);
	stats.verticesPerBone.assign(boneCount, 0);
	std::vector<SMeshBoneMapping_uint16> mapping(dccVertices * 2);
	bool anyExtra = false;
	for (size_t v = 0; v < dccVertices; ++v)
	{
		SInfluence influences[8];
		int n = 0;
		for (int slot = 0; slot < 8; ++slot)
		{
			const bool extra = slot >= 4;
			if (extra && !extraWeights.pData)
				break;
			const size_t index = v * 4 + (slot & 3);
			const uint8 weight = (extra ? extraWeights.pData : boneWeights.pData)[index];
			if (weight == 0)
				continue;
			const int sourceBone = readU16(extra ? extraIndices.pData : boneIndices.pData, index);
			if (sourceBone >= sourceBoneCount)
			{
				error.Format("Vertex %zu is weighted to bone index %d, but the skeleton has %d bones.", v, sourceBone, sourceBoneCount);
				return false;
			}
			const int bone = plan.newIndexOfSource[sourceBone];
			int k = 0;
			while (k < n && influences[k].bone != bone)
				++k;
			if (k == n)
				influences[n++] = SInfluence { bone, 0.0f };
			influences[k].weight += float(weight);
		}
		std::sort(influences, influences + n, [](const SInfluence& a, const SInfluence& b)
		{
			return a.weight != b.weight ? a.weight > b.weight : a.bone < b.bone;
		});
		if (n > maxInfluences)
		{
			++stats.truncatedVertices;
			n = maxInfluences;
		}
		float total = 0.0f;
		for (int k = 0; k < n; ++k)
			total += influences[k].weight;
		if (n == 0 || total <= 0.0f)
		{
			++stats.unweightedVertices;
			influences[0] = SInfluence { 0, 1.0f };
			n = 1;
			total = 1.0f;
		}
		int kept = 0;
		for (int k = 0; k < n; ++k)
		{
			if (k == 0 || influences[k].weight / total >= 0.01f)
				influences[kept++] = influences[k];
			else
				++stats.droppedSmallWeights;
		}
		n = kept;
		total = 0.0f;
		for (int k = 0; k < n; ++k)
			total += influences[k].weight;
		int quantized[8] = {};
		int sum = 0;
		for (int k = 0; k < n; ++k)
			sum += quantized[k] = int(influences[k].weight / total * 255.0f + 0.5f);
		quantized[0] += 255 - sum;
		SMeshBoneMapping_uint16& base = mapping[v * 2];
		SMeshBoneMapping_uint16& more = mapping[v * 2 + 1];
		memset(&base, 0, sizeof(base));
		memset(&more, 0, sizeof(more));
		for (int k = 0; k < n; ++k)
		{
			if (quantized[k] <= 0)
				continue;
			SMeshBoneMapping_uint16& target = k < 4 ? base : more;
			target.boneIds[k & 3] = uint16(influences[k].bone);
			target.weights[k & 3] = uint8(quantized[k]);
			anyExtra |= k >= 4;
			++stats.verticesPerBone[influences[k].bone];
		}
	}

	// Materials of this object only (one .mtl per .skin): one subset per material used, ids clamped both ways.
	const int materialCount = std::max(1, std::min(int(object["materials"].items.size()), static_cast<int>(MAX_SUB_MATERIALS)));
	std::vector<int> triangleMaterial(triangles, 0);
	if (materialIds.pData)
	{
		for (int i = 0; i < triangles; ++i)
			triangleMaterial[i] = int(std::min<uint32>(readU32(materialIds.pData, i), uint32(materialCount - 1)));
	}
	std::vector<int> subsetOfMaterial(materialCount, -1);
	for (int id : triangleMaterial)
		subsetOfMaterial[id] = 0;
	int subsetCount = 0;
	for (int& subset : subsetOfMaterial)
	{
		if (subset == 0)
			subset = subsetCount++;
	}

	// Corners welded back into vertices: the engine's skin vertex limit counts these, and TOPOLOGY_IDS (the DCC vertex
	// of each corner) lets the skinning compiler keep one weight set per DCC vertex across normal and UV seams.
	std::unordered_map<SSkinVertexKey, int, SSkinVertexKeyHash> vertexOfKey;
	vertexOfKey.reserve(cornerCount);
	std::vector<SSkinVertexKey> keys;
	keys.reserve(cornerCount);
	std::vector<int> cornerToVertex(cornerCount);
	for (size_t corner = 0; corner < cornerCount; ++corner)
	{
		SSkinVertexKey key;
		memset(&key, 0, sizeof(key));
		key.dccVertex = readU32(cornerVertex.pData, corner);
		if (key.dccVertex >= dccVertices)
		{
			error.Format("Corner %zu names vertex %u, but the object has %zu skinned vertices.", corner, key.dccVertex, dccVertices);
			return false;
		}
		key.material = uint32(triangleMaterial[corner / 3]);
		Vec3 normal;
		for (int k = 0; k < 3; ++k)
		{
			key.position[k] = readF32(positions.pData, corner * 3 + k);
			normal[k] = readF32(normals.pData, corner * 3 + k);
		}
		if (!Vec3(key.position[0], key.position[1], key.position[2]).IsValid())
		{
			error.Format("Corner %zu has an invalid (non-finite) position.", corner);
			return false;
		}
		normal = normal.IsValid() ? normal.GetNormalizedSafe(Vec3(0.0f, 0.0f, 1.0f)) : Vec3(0.0f, 0.0f, 1.0f);
		key.normal[0] = normal.x;
		key.normal[1] = normal.y;
		key.normal[2] = normal.z;
		if (uvs.pData)
		{
			key.uv[0] = readF32(uvs.pData, corner * 2);
			key.uv[1] = readF32(uvs.pData, corner * 2 + 1);
			if (!(key.uv[0] == key.uv[0]) || !(key.uv[1] == key.uv[1]))
				key.uv[0] = key.uv[1] = 0.0f;
		}
		if (colors.pData)
			key.color = readU32(colors.pData, corner);
		const auto inserted = vertexOfKey.emplace(key, int(keys.size()));
		if (inserted.second)
			keys.push_back(key);
		cornerToVertex[corner] = inserted.first->second;
	}
	const int vertices = int(keys.size());
	if (vertices > (1 << 16))
	{
		error.Format("The mesh has %d vertices after welding; one .skin holds at most %d. Split the mesh into several objects.", vertices, 1 << 16);
		return false;
	}

	mesh.m_subsets.resize(subsetCount);
	for (int material = 0; material < materialCount; ++material)
	{
		if (subsetOfMaterial[material] < 0)
			continue;
		SMeshSubset& subset = mesh.m_subsets[subsetOfMaterial[material]];
		subset = SMeshSubset();
		subset.nMatID = material;
		subset.nPhysicalizeType = PHYS_GEOM_TYPE_NONE;
	}
	mesh.SetFaceCount(triangles);
	mesh.SetVertexCount(vertices);
	mesh.SetTexCoordsCount(vertices);
	mesh.ReallocStream(CMesh::TOPOLOGY_IDS, vertices);
	mesh.ReallocStream(CMesh::BONEMAPPING, vertices);
	const bool extraMapping = anyExtra && maxInfluences > 4;
	if (extraMapping)
		mesh.ReallocStream(CMesh::EXTRABONEMAPPING, vertices);
	if (colors.pData)
		mesh.ReallocStream(CMesh::COLORS_0, vertices);
	AABB bounds(AABB::RESET);
	for (int v = 0; v < vertices; ++v)
	{
		const SSkinVertexKey& key = keys[v];
		mesh.m_pTopologyIds[v] = int32(key.dccVertex);
		mesh.m_pPositions[v] = Vec3(key.position[0], key.position[1], key.position[2]);
		bounds.Add(mesh.m_pPositions[v]);
		mesh.m_pNorms[v] = SMeshNormal(Vec3(key.normal[0], key.normal[1], key.normal[2]));
		// The engine samples with V pointing down, the DCCs send V up. The loader of uncompiled meshes flips V itself,
		// so the uncompiled file keeps the DCC value: flip (1 - v) and the stock importer's pre-flip cancel out.
		mesh.m_pTexCoord[v] = SMeshTexCoord(key.uv[0], key.uv[1]);
		if (colors.pData)
		{
			const uint8* pColor = reinterpret_cast<const uint8*>(&key.color);
			mesh.m_pColor0[v] = SMeshColor(pColor[0], pColor[1], pColor[2], pColor[3]);
		}
		mesh.m_pBoneMapping[v] = mapping[size_t(key.dccVertex) * 2];
		if (extraMapping)
			mesh.m_pExtraBoneMapping[v] = mapping[size_t(key.dccVertex) * 2 + 1];
	}
	for (int triangle = 0; triangle < triangles; ++triangle)
	{
		SMeshFace& face = mesh.m_pFaces[triangle];
		for (int k = 0; k < 3; ++k)
			face.v[k] = cornerToVertex[size_t(triangle) * 3 + k];
		face.nSubset = static_cast<uint8>(subsetOfMaterial[triangleMaterial[triangle]]);
	}
	mesh.m_bbox = bounds;
	stats.vertices = vertices;
	stats.triangles = triangles;
	return true;
}

string BoneReportJson(const SSkeletonPlan& plan, const SSkinStats& stats, const BridgeJson::SValue& dccSkin,
                      const string& referencePath, const std::vector<string>* pReferenceBones)
{
	std::vector<string> used, unusedDeform;
	for (size_t i = 0; i < plan.bones.size(); ++i)
	{
		if (i < stats.verticesPerBone.size() && stats.verticesPerBone[i] > 0)
			used.push_back(plan.bones[i].name);
		else if (plan.bones[i].deform)
			unusedDeform.push_back(plan.bones[i].name);
	}
	string report;
	report.Format("{\"skeleton_bones\":%d,\"bones_used_count\":%d,\"dcc_vertices\":%d,\"unweighted_vertices\":%d,\"truncated_vertices\":%d,"
	              "\"dropped_small_weights\":%d", int(plan.bones.size()), int(used.size()), stats.dccVertices, stats.unweightedVertices,
	              stats.truncatedVertices, stats.droppedSmallWeights);
	report += ",\"bones_used\":" + CharacterJsonList(used) + ",\"deform_bones_without_weights\":" + CharacterJsonList(unusedDeform);
	if (!dccSkin.IsNull())
		report += ",\"dcc\":" + CharacterJsonValue(dccSkin);
	if (!referencePath.empty())
	{
		report += ",\"reference_chr\":" + CharacterJsonText(referencePath);
		if (pReferenceBones)
		{
			// Names compared the way the character loader matches them (CRC32 of the lowercase name).
			std::set<uint32> referenceCrcs, skinCrcs;
			for (const string& name : *pReferenceBones)
				referenceCrcs.insert(CCrc32::ComputeLowercase(name.c_str()));
			std::vector<string> missing, missingUsed, unused;
			for (size_t i = 0; i < plan.bones.size(); ++i)
			{
				const uint32 crc = CCrc32::ComputeLowercase(plan.bones[i].name.c_str());
				skinCrcs.insert(crc);
				if (referenceCrcs.count(crc))
					continue;
				missing.push_back(plan.bones[i].name);
				if (i < stats.verticesPerBone.size() && stats.verticesPerBone[i] > 0)
					missingUsed.push_back(plan.bones[i].name);
			}
			std::set<uint32> usedCrcs;
			for (const string& name : used)
				usedCrcs.insert(CCrc32::ComputeLowercase(name.c_str()));
			for (const string& name : *pReferenceBones)
			{
				if (!usedCrcs.count(CCrc32::ComputeLowercase(name.c_str())))
					unused.push_back(name);
			}
			report += string().Format(",\"reference_loaded\":true,\"reference_bones\":%d", int(pReferenceBones->size()));
			report += ",\"missing_from_reference\":" + CharacterJsonList(missing) + ",\"missing_from_reference_weighted\":" + CharacterJsonList(missingUsed)
			          + ",\"reference_bones_unused\":" + CharacterJsonList(unused);
		}
		else
		{
			report += ",\"reference_loaded\":false";
		}
	}
	return report + "}";
}

string CharacterDefinitionXml(const string& chrGamePath, const std::vector<SCdfSkin>& skins)
{
	string text = "<CharacterDefinition>\n <Model File=\"" + XmlAttribute(chrGamePath) + "\"/>\n";
	if (!skins.empty())
	{
		text += " <AttachmentList>\n";
		for (const SCdfSkin& skin : skins)
		{
			text += "  <Attachment Type=\"CA_SKIN\" AName=\"" + XmlAttribute(skin.name) + "\" Binding=\"" + XmlAttribute(skin.skinGamePath) + "\"";
			if (!skin.mtlGamePath.empty())
				text += " Material=\"" + XmlAttribute(skin.mtlGamePath) + "\"";
			text += " Flags=\"0\"/>\n";
		}
		text += " </AttachmentList>\n";
	}
	return text + "</CharacterDefinition>\n";
}
// End of Code Modification - Bridge Export Tool Characters
} // namespace BridgeCompile
// End of Code Modification - Bridge Export Tool Shared Compile
