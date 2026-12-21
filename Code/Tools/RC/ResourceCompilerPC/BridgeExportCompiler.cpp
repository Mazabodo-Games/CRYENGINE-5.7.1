// Copyright 2026 Mazabodo. Custom addition to CRYENGINE 5.7.1, shared with the CRYENGINE community.
// Anyone interested is welcome to use and improve it.

// Code Modification - Bridge Export Tool Offline Compile: See BridgeExportCompiler.h. Reads a package the DCC wrote
// (uint32 header length, JSON header, streams), writes each asset's .cgf/.mtl/texture copies under options.assets_root
// and a "<package>.result.json" reply in the same shape the Sandbox plugin sends through the pipe.
#include "StdAfx.h"
#include "BridgeExportCompiler.h"

#include "../../../Sandbox/Plugins/_Shared/BridgeCompile/BridgeCompile.h"
#include "../../../Sandbox/Plugins/_Shared/CollisionGen/CollisionGen.h"
#include "CGF/CGFSaver.h"
#include "CGF/ChunkFile.h"
#include "IConfig.h"
#include "MathHelpers.h"
#include "PhysWorld.h"
#include <Cry3DEngine/CGF/CGFContent.h>
#include <chrono>
// Code Modification - Bridge Export Tool Characters: Uncompiled character save, nested skinning compile and the
// reader of a reference .chr.
#include "../CryEngine/Cry3DEngine/CGF/CGFLoader.h"
#include "../CryEngine/Cry3DEngine/CGF/ReadOnlyChunkFile.h"
#include "CGF/SkinSaver.h"
#include <set>
// End of Code Modification - Bridge Export Tool Characters

namespace
{
double NowMilliseconds()
{
	return std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now().time_since_epoch()).count();
}

string JsonText(const string& text)
{
	string quoted = "\"";
	for (const char c : text)
	{
		switch (c)
		{
		case '"':  quoted += "\\\""; break;
		case '\\': quoted += "\\\\"; break;
		case '\n': quoted += "\\n"; break;
		case '\r': quoted += "\\r"; break;
		case '\t': quoted += "\\t"; break;
		default:
			if (static_cast<unsigned char>(c) < 0x20)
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
	}
	return quoted + "\"";
}

string JsonNumber(double value)
{
	string text;
	text.Format("%.3f", value);
	return text;
}

string JsonList(const std::vector<string>& texts)
{
	string list = "[";
	for (size_t i = 0; i < texts.size(); ++i)
		list += (i ? "," : "") + JsonText(texts[i]);
	return list + "]";
}

string JoinPath(const string& root, const string& relative)
{
	string joined = root;
	joined.replace('\\', '/');
	joined.TrimRight('/');
	return joined + "/" + relative;
}

string TimeStamp()
{
	const time_t now = time(nullptr);
	tm local;
	localtime_s(&local, &now);
	char text[32];
	strftime(text, sizeof(text), "%d-%m-%Y_%H%M%S", &local);
	return text;
}

//! The "collision" entry of one part, the same keys the plugin reports.
string CollisionReport(const string& partName, const CollisionGen::SCollisionReport& built)
{
	string report = "{\"part\":" + JsonText(partName);
	if (!built.voxels.empty())
		report += ",\"voxels\":" + JsonText(built.voxels);
	if (built.coverage >= 0.0f)
	{
		string kinds;
		kinds.Format("{\"box\":%d,\"sphere\":%d,\"capsule\":%d}", built.boxes, built.spheres, built.capsules);
		report += ",\"coverage\":" + JsonNumber(built.coverage) + ",\"primitives\":" + kinds;
	}
	string counts;
	counts.Format(",\"shapes\":%d,\"mesh_triangles\":%d,\"source_triangles\":%d,\"build_ms\":%s}", built.shapes, built.meshTriangles,
	              built.sourceTriangles, JsonNumber(built.buildMilliseconds).c_str());
	return report + counts;
}
} // namespace

bool CBridgeExportCompiler::Process()
{
	// Physics serialisation and the mesh compiler expect the engine's floating point state.
	MathHelpers::AutoFloatingPointExceptions autoFpe(0);
	const double start = NowMilliseconds();
	const string packagePath = m_CC.GetSourcePath();
	const string resultPath = packagePath + ".result.json";

	auto fail = [&](const string& error)
	{
		RCLogError("Bridge Export Tool: %s", error.c_str());
		BridgeCompile::WriteText(resultPath, "{\"ok\":false,\"error\":" + JsonText(error) + "}");
		return false;
	};

	std::vector<uint8> bytes;
	if (!BridgeCompile::ReadBytes(packagePath, bytes))
		return fail("Could not open " + packagePath + ".");
	BridgeJson::SValue header;
	size_t blobOffset = 0;
	string error;
	if (!BridgeCompile::ParsePackage(bytes, header, blobOffset, error))
		return fail(error);
	const uint8* pBlob = bytes.data() + blobOffset;
	const size_t blobSize = bytes.size() - blobOffset;

	// Code Modification - Bridge Export Tool Characters: Route by request type; packages without "cmd" are props, so
	// older packages keep working.
	const string cmd = header["cmd"].AsString("send_props");
	if (cmd == "send_character")
		return ProcessCharacter(header, pBlob, blobSize, packagePath, resultPath, start);
	if (cmd != "send_props")
		return fail("Unknown request type '" + cmd + "' (this Resource Compiler knows send_props and send_character).");
	// End of Code Modification - Bridge Export Tool Characters

	const BridgeJson::SValue& options = header["options"];
	const string assetsRoot = options["assets_root"].AsString();
	if (assetsRoot.empty())
		return fail("The package names no project assets folder (options.assets_root).");
	const bool convertTextures = options["convert_textures"].AsBool(true);
	const bool replaceMaterial = options["always_replace_material"].AsBool(false);
	const CollisionGen::SCollisionParams collisionSettings = BridgeCompile::ReadCollisionParams(options);
	const string collisionMode = options["collision"]["mode"].AsString("convex");

	// The Resource Compiler has no engine running: the collision generators get the physics module's own world, and the
	// proxy triangle limit the engine uses by default (e_PhysProxyTriLimit).
	CPhysWorldLoader physicsLoader;
	IPhysicalWorld* pWorld = physicsLoader.GetWorldPtr();
	if (!pWorld || !pWorld->GetGeomManager())
		return fail("The physics module could not be loaded, so collision cannot be built.");
	IGeomManager* pGeomManager = pWorld->GetGeomManager();
	CollisionGen::SCollisionContext collisionContext;
	collisionContext.pWorld = pWorld;
	collisionContext.triangleLimit = 5000;

	double compileMs = 0.0, meshMs = 0.0, materialMs = 0.0, saveMs = 0.0;
	bool anyError = false;
	std::vector<string> results;
	for (const BridgeCompile::SAssetPlan& plan : BridgeCompile::PlanAssets(header["objects"], BridgeCompile::TargetFolder(options)))
	{
		std::vector<string> warnings;
		const string folder = JoinPath(assetsRoot, plan.gameFolder);
		const string cgfPath = JoinPath(assetsRoot, plan.cgfGamePath);
		const string mtlPath = JoinPath(assetsRoot, plan.mtlGamePath + ".mtl");
		BridgeCompile::EnsureFolder(folder);
		string result = "{\"name\":" + JsonText(plan.name);
		auto failAsset = [&](const string& assetError)
		{
			RCLogError("Bridge Export Tool: %s: %s", plan.name.c_str(), assetError.c_str());
			results.push_back(result + ",\"ok\":false,\"error\":" + JsonText(assetError) + "}");
			anyError = true;
		};

		// Geometry: every part is compiled on its own; one failing part fails the asset.
		double stepStart = NowMilliseconds();
		const int materialCount = int(plan.materials.size());
		std::vector<CMesh> meshes(plan.parts.size());
		int vertices = 0, triangles = 0;
		string meshError;
		for (size_t p = 0; p < plan.parts.size() && meshError.empty(); ++p)
		{
			BridgeCompile::SMeshStats stats;
			if (BridgeCompile::BuildMesh(*plan.parts[p], pBlob, blobSize, std::max(1, materialCount), plan.materialRemaps[p], meshes[p], stats, meshError))
			{
				compileMs += stats.compileMilliseconds;
				vertices += stats.vertices;
				triangles += stats.triangles;
			}
			else if (plan.parts.size() > 1)
			{
				meshError = (*plan.parts[p])["name"].AsString() + ": " + meshError;
			}
		}
		if (!meshError.empty())
		{
			failAsset(meshError);
			continue;
		}
		meshMs += NowMilliseconds() - stepStart;

		// Material: a file the project already has is never overwritten silently (same rule as the plugin).
		stepStart = NowMilliseconds();
		string backup;
		const bool materialExists = BridgeCompile::FileExists(mtlPath);
		if (materialExists && replaceMaterial)
		{
			const string backupFolder = folder + "/_bridge_backup";
			BridgeCompile::EnsureFolder(backupFolder);
			backup = backupFolder + "/" + plan.name + "_backup_" + TimeStamp() + ".mtl";
			BridgeCompile::CopyFileOver(mtlPath, backup);
		}
		if (!materialExists || replaceMaterial)
		{
			// Written through the UTF-8 file helper: the XML library's own saveToFile opens narrow (ANSI) paths, which
			// fail for project folders with accents.
			XmlNodeRef root = m_CC.pRC->CreateXml("Material");
			if (!root)
				return fail("The XML library (CryXML) could not be loaded, so materials cannot be written.");
			BridgeCompile::FillMaterialXml(root, plan.materials);
			const XmlString xml = root->getXML();
			if (!BridgeCompile::WriteText(mtlPath, string(xml.c_str())))
				warnings.push_back("Could not write the material file " + mtlPath + ".");
		}
		else
		{
			warnings.push_back("Engine material already exists; kept as is (use Replace to overwrite it with a backup).");
		}
		const int copiedTextures = convertTextures ? BridgeCompile::CopyTextures(plan.materials, folder, warnings) : 0;
		materialMs += NowMilliseconds() - stepStart;

		// CGF, written the way the engine saves a part-based object from Sandbox: a helper root, one mesh node per DCC
		// object and, under each, "$physics_proxy" nodes holding serialised collision only. The compiled-CGF path of the
		// static object compiler is not used: it rebuilds physics from render subsets and would drop these proxies.
		stepStart = NowMilliseconds();
		CContentCGF content(cgfPath.c_str());
		content.GetExportInfo()->bCompiledCGF = true;
		content.GetExportInfo()->bMergeAllNodes = false;
		content.GetExportInfo()->bHavePhysicsProxy = false;
		cry_fixed_size_strcpy(content.GetExportInfo()->rc_version_string, "Bridge Export Tool");
		CMaterialCGF* pMaterial = new CMaterialCGF;
		// The material sits next to the CGF, so its file name is enough (as Sandbox stores it).
		cry_strcpy(pMaterial->name, plan.name.c_str());
		pMaterial->nPhysicalizeType = PHYS_GEOM_TYPE_DEFAULT;
		pMaterial->bOldMaterial = false;
		pMaterial->nChunkId = 0;
		content.AddMaterial(pMaterial);
		content.SetCommonMaterial(pMaterial);

		auto newNode = [&](const char* szName, CNodeCGF* pParent)
		{
			CNodeCGF* pNode = new CNodeCGF;
			cry_strcpy(pNode->name, szName);
			pNode->localTM.SetIdentity();
			pNode->worldTM.SetIdentity();
			pNode->bIdentityMatrix = true;
			pNode->pParent = pParent;
			pNode->pMaterial = pMaterial;
			pNode->nPhysicalizeFlags = CNodeCGF::ePhysicsalizeFlag_MeshNotNeeded;
			pNode->type = CNodeCGF::NODE_HELPER;
			content.AddNode(pNode);
			return pNode;
		};
		CNodeCGF* pRoot = newNode(plan.name.c_str(), nullptr);
		std::vector<string> collisionReports;
		std::vector<phys_geometry*> registered;
		for (size_t p = 0; p < plan.parts.size(); ++p)
		{
			CNodeCGF* pPart = newNode(plan.partNames[p].c_str(), pRoot);
			pPart->type = CNodeCGF::NODE_MESH;
			pPart->pMesh = new CMesh;
			pPart->pMesh->CopyFrom(meshes[p]);
			pPart->pMesh->m_bbox = meshes[p].m_bbox;

			CollisionGen::SCollisionReport built;
			if (collisionSettings.mode != CollisionGen::ECollisionMode::None)
			{
				std::vector<Vec3> positions;
				std::vector<int> indices;
				if (BridgeCompile::BuildCollisionSource(*plan.parts[p], pBlob, blobSize, positions, indices))
				{
					for (phys_geometry* pPhys : CollisionGen::BuildCollisionGeometry(positions, indices, collisionSettings, built, collisionContext))
					{
						CNodeCGF* pProxy = newNode("$physics_proxy", pPart);
						pProxy->type = CNodeCGF::NODE_MESH;
						pProxy->pMesh = new CMesh;
						pProxy->pMesh->CopyFrom(BridgeCompile::ProxyPlaceholderMesh());
						CMemStream stream(false);
						pGeomManager->SavePhysGeometry(stream, pPhys);
						DynArray<char>& data = pProxy->physicalGeomData[PHYS_GEOM_TYPE_DEFAULT - PHYS_GEOM_TYPE_DEFAULT];
						data.resize(stream.GetUsedSize());
						memcpy(data.begin(), stream.GetBuf(), stream.GetUsedSize());
						content.GetExportInfo()->bHavePhysicsProxy = true;
						registered.push_back(pPhys);
					}
					for (const string& warning : built.warnings)
						warnings.push_back(plan.partNames[p] + ": " + warning);
				}
				else
				{
					warnings.push_back(plan.partNames[p] + ": No collision: the part has no usable triangles.");
				}
			}
			collisionReports.push_back(CollisionReport(plan.partNames[p], built));
		}

		CChunkFile chunkFile;
		CSaverCGF saver(chunkFile);
		saver.SaveContent(&content, false, false, false, sizeof(vtx_idx) == sizeof(uint16));
		// Built in memory and written through the UTF-8 file helper (CChunkFile::Write opens narrow ANSI paths).
		void* pCgfData = nullptr;
		int cgfBytes = 0;
		const bool saved = chunkFile.WriteToMemoryBuffer(&pCgfData, &cgfBytes) && pCgfData
		                   && BridgeCompile::WriteText(cgfPath, string(static_cast<const char*>(pCgfData), size_t(cgfBytes)));
		chunkFile.ReleaseMemoryBuffer();
		for (phys_geometry* pPhys : registered)
			pGeomManager->UnregisterGeometry(pPhys);
		saveMs += NowMilliseconds() - stepStart;
		if (!saved)
		{
			failAsset("Could not write " + cgfPath + ": " + chunkFile.GetLastError());
			continue;
		}
		m_CC.pRC->AddInputOutputFilePair(packagePath, cgfPath);

		string report = "[";
		for (size_t i = 0; i < collisionReports.size(); ++i)
			report += (i ? "," : "") + collisionReports[i];
		report += "]";
		string counts;
		counts.Format(",\"vertices\":%d,\"triangles\":%d,\"parts\":%d,\"textures_copied\":%d", vertices, triangles, int(plan.parts.size()), copiedTextures);
		result += counts + ",\"cgf\":" + JsonText(cgfPath) + ",\"mtl\":" + JsonText(mtlPath) + ",\"cgf_game_path\":" + JsonText(plan.cgfGamePath)
		          + ",\"mtl_game_path\":" + JsonText(plan.mtlGamePath) + ",\"folder\":" + JsonText(folder)
		          + ",\"collision_mode\":" + JsonText(collisionMode) + ",\"collision\":" + report + ",\"placed\":false";
		if (!backup.empty())
			result += ",\"material_backup\":" + JsonText(backup);
		results.push_back(result + ",\"ok\":true,\"warnings\":" + JsonList(warnings) + "}");
	}

	string resultsText = "[";
	for (size_t i = 0; i < results.size(); ++i)
		resultsText += (i ? "," : "") + results[i];
	resultsText += "]";
	const string timings = "{\"mesh_build_ms\":" + JsonNumber(meshMs - compileMs) + ",\"mesh_compile_ms\":" + JsonNumber(compileMs)
	                       + ",\"material_ms\":" + JsonNumber(materialMs) + ",\"cgf_save_ms\":" + JsonNumber(saveMs)
	                       + ",\"compiler_total_ms\":" + JsonNumber(NowMilliseconds() - start) + "}";
	if (!BridgeCompile::WriteText(resultPath, string("{\"ok\":") + (anyError ? "false" : "true") + ",\"results\":" + resultsText + ",\"timings\":" + timings + "}"))
	{
		RCLogError("Bridge Export Tool: could not write %s", resultPath.c_str());
		return false;
	}
	return !anyError;
}

// Code Modification - Bridge Export Tool Characters: Character export (cmd "send_character"). Same two stages as the
// engine's own importers: write an UNCOMPILED .chr/.skin (bones, bind pose, per-vertex links), then compile that file in
// place with the Resource Compiler's character compiler, which builds the compiled bones, internal skin vertices, bone
// boxes and render mesh. Everything is validated, and every skin mesh is built, before the first file is written.
namespace
{
struct SCharacterLoaderListener : public ILoaderCGFListener
{
	std::vector<string> messages;
	virtual void Warning(const char* szFormat) override { messages.push_back(szFormat); }
	virtual void Error(const char* szFormat) override   { messages.push_back(szFormat); }
};

//! Bone names of a .chr, read from memory so UTF-8 paths work (the loader's own file open takes narrow paths).
bool ReadChrBoneNames(const string& path, std::vector<string>& names, string& error)
{
	std::vector<uint8> bytes;
	if (!BridgeCompile::ReadBytes(path, bytes) || bytes.empty())
	{
		error = "Could not open " + path + ".";
		return false;
	}
	CReadOnlyChunkFile chunkFile(true, true);
	CContentCGF content(path.c_str());
	CLoaderCGF loader;
	SCharacterLoaderListener listener;
	if (!loader.LoadCGFFromMem(&content, bytes.data(), bytes.size(), chunkFile, &listener))
	{
		error = string("Could not read ") + path + ": " + loader.GetLastError();
		return false;
	}
	for (const CryBoneDescData& bone : content.GetSkinningInfo()->m_arrBonesDesc)
		names.push_back(bone.m_arrBoneName);
	if (names.empty())
	{
		error = path + " has no skeleton.";
		return false;
	}
	return true;
}

//! The material chunk of a .chr/.skin: named like the .mtl next to it (the loader resolves it beside the file), one
//! sub-material per DCC material so face material ids keep their slots. Sub-materials are registered with the content
//! as well, so its smart pointers own them.
CMaterialCGF* AddCharacterMaterial(CContentCGF& content, const string& name, const std::vector<const BridgeJson::SValue*>& materials)
{
	CMaterialCGF* pMaterial = new CMaterialCGF;
	cry_strcpy(pMaterial->name, name.c_str());
	pMaterial->nPhysicalizeType = PHYS_GEOM_TYPE_NONE;
	pMaterial->bOldMaterial = false;
	pMaterial->nChunkId = 0;
	content.AddMaterial(pMaterial);
	for (size_t i = 0; i < materials.size() && i < MAX_SUB_MATERIALS; ++i)
	{
		CMaterialCGF* pSub = new CMaterialCGF;
		string fallback;
		fallback.Format("Material_%d", int(i));
		cry_strcpy(pSub->name, BridgeCompile::SafeName((*materials[i])["name"].AsString(fallback.c_str())).c_str());
		// Skinned render meshes are not physicalized; character physics comes from bone proxies.
		pSub->nPhysicalizeType = PHYS_GEOM_TYPE_NONE;
		pSub->bOldMaterial = false;
		pSub->nChunkId = 0;
		content.AddMaterial(pSub);
		pMaterial->subMaterials.push_back(pSub);
	}
	content.SetCommonMaterial(pMaterial);
	return pMaterial;
}

//! Stage one: the uncompiled chunk file, in the order the stock importer writes it. Built in memory and written
//! through the UTF-8 file helper.
bool SaveUncompiledCharacter(CContentCGF& content, bool skeletonOnly, const string& path, string& error)
{
	CChunkFile chunkFile;
	CSaverCGF saver(chunkFile);
	saver.SetContent(&content);
	saver.SaveExportFlags(false);
	saver.SaveMaterials(false);
	saver.SaveUncompiledNodes();
	saver.SaveUncompiledMorphTargets();
	// A skeleton has no mesh node to carry the material, so it is written on its own.
	if (skeletonOnly && content.GetCommonMaterial())
		saver.SaveMaterial(content.GetCommonMaterial(), false);
	if (!CSkinSaver::SaveUncompiledSkinningInfo(saver, *content.GetSkinningInfo(), false, 100.0f))
	{
		error = "Could not write the skeleton chunks.";
		return false;
	}
	void* pData = nullptr;
	int size = 0;
	const bool saved = chunkFile.WriteToMemoryBuffer(&pData, &size) && pData
	                   && BridgeCompile::WriteText(path, string(static_cast<const char*>(pData), size_t(size)));
	chunkFile.ReleaseMemoryBuffer();
	if (!saved)
		error = "Could not write " + path + ": " + chunkFile.GetLastError();
	return saved;
}

bool HasNonAscii(const string& text)
{
	for (const char c : text)
	{
		if (static_cast<unsigned char>(c) >= 0x80)
			return true;
	}
	return false;
}
} // namespace

bool CBridgeExportCompiler::ProcessCharacter(const BridgeJson::SValue& header, const uint8* pBlob, size_t blobSize, const string& packagePath,
                                             const string& resultPath, double startMilliseconds)
{
	std::vector<string> errors, warnings, results;
	double parseMs = 0.0, meshMs = 0.0, materialMs = 0.0, saveMs = 0.0, nestedMs = 0.0;
	auto finish = [&](bool ok)
	{
		for (const string& error : errors)
			RCLogError("Bridge Export Tool: %s", error.c_str());
		string resultsText = "[";
		for (size_t i = 0; i < results.size(); ++i)
			resultsText += (i ? "," : "") + results[i];
		resultsText += "]";
		const string timings = "{\"skeleton_ms\":" + JsonNumber(parseMs) + ",\"mesh_build_ms\":" + JsonNumber(meshMs) + ",\"material_ms\":" + JsonNumber(materialMs)
		                       + ",\"uncompiled_save_ms\":" + JsonNumber(saveMs) + ",\"character_compile_ms\":" + JsonNumber(nestedMs)
		                       + ",\"compiler_total_ms\":" + JsonNumber(NowMilliseconds() - startMilliseconds) + "}";
		const string text = string("{\"ok\":") + (ok ? "true" : "false") + ",\"results\":" + resultsText + ",\"errors\":" + JsonList(errors)
		                    + ",\"warnings\":" + JsonList(warnings) + ",\"timings\":" + timings + "}";
		if (!BridgeCompile::WriteText(resultPath, text))
		{
			RCLogError("Bridge Export Tool: could not write %s", resultPath.c_str());
			return false;
		}
		return ok;
	};

	const BridgeJson::SValue& options = header["options"];
	const string assetsRoot = options["assets_root"].AsString();
	if (assetsRoot.empty())
	{
		errors.push_back("The package names no project assets folder (options.assets_root).");
		return finish(false);
	}
	bool wantChr = false, wantSkin = false, wantCdf = false;
	const BridgeJson::SValue& outputs = options["outputs"];
	for (const BridgeJson::SValue& output : outputs.items)
	{
		const string kind = string(output.AsString()).MakeLower();
		if (kind == "chr")
			wantChr = true;
		else if (kind == "skin")
			wantSkin = true;
		else if (kind == "cdf")
			wantCdf = true;
		else
			errors.push_back("Unknown output '" + output.AsString() + "' (expected chr, skin or cdf).");
	}
	if (outputs.items.empty())
		wantChr = wantSkin = wantCdf = true;
	const int requestedInfluences = options["max_influences"].AsInt(4);
	const int maxInfluences = requestedInfluences > 4 ? 8 : 4;
	if (requestedInfluences != 4 && requestedInfluences != 8)
		warnings.push_back(string().Format("max_influences %d is not supported; %d is used.", requestedInfluences, maxInfluences));

	// Skeleton first: a hard error stops the export before anything is written.
	double stepStart = NowMilliseconds();
	BridgeCompile::SSkeletonPlan plan;
	if (!BridgeCompile::ParseSkeleton(header["skeleton"], plan, errors) || !BridgeCompile::ValidateSkeleton(plan, errors, warnings) || !errors.empty())
	{
		parseMs = NowMilliseconds() - stepStart;
		return finish(false);
	}
	parseMs = NowMilliseconds() - stepStart;

	const std::vector<BridgeJson::SValue>& objects = header["objects"].items;
	// The DCC names the character; without a name the first mesh (or the root bone) does.
	string requestedName = options["character_name"].AsString();
	if (requestedName.empty())
		requestedName = !objects.empty() ? objects[0]["name"].AsString() : plan.bones[0].name;
	const string characterName = BridgeCompile::SafeName(requestedName);
	if ((wantSkin || wantCdf) && objects.empty())
	{
		errors.push_back("The request has no skinned objects, so no .skin or .cdf can be written.");
		return finish(false);
	}

	// Every skin mesh is built before any file is written, so a bad object leaves the project untouched.
	struct SSkinPlan
	{
		const BridgeJson::SValue*              pObject = nullptr;
		string                                 name;
		std::vector<const BridgeJson::SValue*> materials;
		CMesh                                  mesh;
		BridgeCompile::SSkinStats              stats;
	};
	std::vector<SSkinPlan> skins(objects.size());
	std::set<string> usedNames;
	stepStart = NowMilliseconds();
	for (size_t i = 0; i < objects.size(); ++i)
	{
		SSkinPlan& skin = skins[i];
		skin.pObject = &objects[i];
		const string base = BridgeCompile::SafeName(objects[i]["name"].AsString());
		skin.name = base;
		for (int n = 2; !usedNames.insert(string(skin.name).MakeLower()).second; ++n)
			skin.name.Format("%s_%d", base.c_str(), n);
		for (const BridgeJson::SValue& material : objects[i]["materials"].items)
			skin.materials.push_back(&material);
		string error;
		if (wantSkin && !BridgeCompile::BuildSkinnedMesh(objects[i], pBlob, blobSize, plan, maxInfluences, skin.mesh, skin.stats, error))
			errors.push_back(skin.name + ": " + error);
	}
	meshMs = NowMilliseconds() - stepStart;
	if (!errors.empty())
		return finish(false);

	const string gameFolder = BridgeCompile::TargetFolder(options) + "/" + characterName;
	const string folder = JoinPath(assetsRoot, gameFolder);
	if (!BridgeCompile::EnsureFolder(folder))
	{
		errors.push_back("Could not create the folder " + folder + ".");
		return finish(false);
	}
	const bool convertTextures = options["convert_textures"].AsBool(true);
	const bool replaceMaterial = options["always_replace_material"].AsBool(false);

	// Materials: one .mtl per .skin, named like it; a .chr written alone still gets the first skin's .mtl, which its
	// material chunk names. An existing .mtl is kept unless Replace is on (same rule as props, with a backup).
	struct SMaterialOutcome
	{
		string path, backup;
		bool   written = false;
		int    texturesCopied = 0;
		std::vector<string> warnings;
	};
	std::vector<SMaterialOutcome> materialOutcomes(skins.size());
	stepStart = NowMilliseconds();
	for (size_t i = 0; i < skins.size(); ++i)
	{
		if (!wantSkin && !(wantChr && i == 0))
			continue;
		SMaterialOutcome& outcome = materialOutcomes[i];
		outcome.path = JoinPath(assetsRoot, gameFolder + "/" + skins[i].name + ".mtl");
		const bool exists = BridgeCompile::FileExists(outcome.path);
		// Code Modification - Bridge Export Tool Character Materials: A .mtl that names no texture file is one this tool
		// wrote before its textures were ever converted (an export whose texture job never ran). Keeping it would keep
		// the parts on the engine's default texture and the old Illum shaders, so it is rewritten; a material that
		// already names textures (linked or edited by hand) is still kept unless Replace is on.
		bool untouchedMaterial = false;
		if (exists && !replaceMaterial)
		{
			std::vector<uint8> existing;
			untouchedMaterial = BridgeCompile::ReadBytes(outcome.path, existing)
			                    && string(reinterpret_cast<const char*>(existing.data()), existing.size()).find("File=") == string::npos;
		}
		// End of Code Modification - Bridge Export Tool Character Materials
		if (exists && replaceMaterial)
		{
			const string backupFolder = folder + "/_bridge_backup";
			BridgeCompile::EnsureFolder(backupFolder);
			outcome.backup = backupFolder + "/" + skins[i].name + "_backup_" + TimeStamp() + ".mtl";
			BridgeCompile::CopyFileOver(outcome.path, outcome.backup);
		}
		// Code Modification - Bridge Export Tool Character Materials: Untouched materials are rewritten (see above).
		if (!exists || replaceMaterial || untouchedMaterial)
		// End of Code Modification - Bridge Export Tool Character Materials
		{
			XmlNodeRef root = m_CC.pRC->CreateXml("Material");
			if (!root)
			{
				errors.push_back("The XML library (CryXML) could not be loaded, so materials cannot be written.");
				return finish(false);
			}
			// Code Modification - Bridge Export Tool Character Materials: Shader per part and white map for untextured parts.
			BridgeCompile::FillMaterialXml(root, skins[i].materials, true);
			// End of Code Modification - Bridge Export Tool Character Materials
			const XmlString xml = root->getXML();
			outcome.written = BridgeCompile::WriteText(outcome.path, string(xml.c_str()));
			if (!outcome.written)
				outcome.warnings.push_back("Could not write the material file " + outcome.path + ".");
		}
		else
		{
			outcome.warnings.push_back("Engine material already exists; kept as is (use Replace to overwrite it with a backup).");
		}
		if (convertTextures)
			outcome.texturesCopied = BridgeCompile::CopyTextures(skins[i].materials, folder, outcome.warnings);
	}
	materialMs = NowMilliseconds() - stepStart;

	// Stage two for one file: the character compiler rebuilds it in place. "/refresh" is needed because source and
	// output are the same file (the up-to-date check would skip it otherwise).
	auto compileNested = [&](const string& path, const char* szExtension, string& error)
	{
		std::vector<string> args = { "/refresh", string("/overwriteextension=") + szExtension };
		if (maxInfluences > 4)
			args.push_back("/maxWeightsPerVertex=8");
		string nativePath = path;
		nativePath.replace('/', '\\');
		const double nestedStart = NowMilliseconds();
		const bool compiled = m_CC.pRC->CompileSingleFileNested(nativePath, args);
		nestedMs += NowMilliseconds() - nestedStart;
		if (!compiled)
		{
			error = "The character compiler failed on " + path + " (see the Resource Compiler log).";
			// The nested compile opens files with narrow (ANSI) paths.
			if (HasNonAscii(path))
				error += " The path has non-ASCII characters, which the character compiler cannot open.";
		}
		return compiled;
	};
	auto setExportInfo = [](CContentCGF& content, bool customNormals, bool eightWeights)
	{
		CExportInfoCGF* pInfo = content.GetExportInfo();
		pInfo->bCompiledCGF = false;
		pInfo->bMergeAllNodes = false;
		pInfo->bWantF32Vertices = true;
		pInfo->bHavePhysicsProxy = true;
		pInfo->bUseCustomNormals = customNormals;
		pInfo->b8WeightsPerVertex = eightWeights;
		cry_fixed_size_strcpy(pInfo->rc_version_string, "Bridge Export");
	};

	string skeletonNames = "[";
	int deformBones = 0;
	for (size_t i = 0; i < plan.bones.size(); ++i)
	{
		skeletonNames += (i ? "," : "") + JsonText(plan.bones[i].name);
		deformBones += plan.bones[i].deform ? 1 : 0;
	}
	skeletonNames += "]";
	const int boneCount = int(plan.bones.size());
	bool anyError = false;

	const string chrGamePath = gameFolder + "/" + characterName + ".chr";
	const string chrPath = JoinPath(assetsRoot, chrGamePath);
	if (wantChr)
	{
		string error;
		std::vector<string> chrWarnings;
		stepStart = NowMilliseconds();
		CContentCGF content(chrPath.c_str());
		setExportInfo(content, false, false);
		static const std::vector<const BridgeJson::SValue*> s_noMaterials;
		AddCharacterMaterial(content, skins.empty() ? characterName : skins[0].name, skins.empty() ? s_noMaterials : skins[0].materials);
		BridgeCompile::FillSkinningInfo(plan, *content.GetSkinningInfo());
		bool ok = SaveUncompiledCharacter(content, true, chrPath, error);
		saveMs += NowMilliseconds() - stepStart;
		ok = ok && compileNested(chrPath, "chr", error);
		string result = "{\"kind\":\"chr\",\"name\":" + JsonText(characterName) + ",\"files\":" + JsonList(ok ? std::vector<string> { chrPath } : std::vector<string>())
		                + ",\"ok\":" + (ok ? "true" : "false") + ",\"error\":" + JsonText(error) + ",\"warnings\":" + JsonList(chrWarnings);
		string counts;
		counts.Format(",\"vertices\":0,\"triangles\":0,\"bones\":%d,\"bone_report\":{\"bones\":%d,\"deform_bones\":%d,\"names\":", boneCount, boneCount, deformBones);
		result += counts + skeletonNames + ",\"renamed_prefix\":" + JsonText(plan.renamedPrefix) + "},\"game_path\":" + JsonText(chrGamePath) + "}";
		results.push_back(result);
		if (ok)
			m_CC.pRC->AddInputOutputFilePair(packagePath, chrPath);
		else
			anyError = true;
	}

	// The reference skeleton is read after the .chr step, so a request that writes both can compare against it.
	const string referenceText = options["reference_chr"].AsString();
	string referencePath;
	std::vector<string> referenceBones;
	bool referenceLoaded = false;
	if (!referenceText.empty())
	{
		referencePath = BridgeCompile::FileExists(referenceText) && (referenceText.find(':') != string::npos || referenceText[0] == '/' || referenceText[0] == '\\')
		                ? referenceText : JoinPath(assetsRoot, referenceText);
		string error;
		referenceLoaded = ReadChrBoneNames(referencePath, referenceBones, error);
		if (!referenceLoaded)
			warnings.push_back("Reference skeleton not read, so the bone report has no comparison: " + error);
	}

	std::vector<BridgeCompile::SCdfSkin> cdfSkins;
	for (size_t i = 0; i < skins.size() && (wantSkin || wantCdf); ++i)
	{
		SSkinPlan& skin = skins[i];
		const string skinGamePath = gameFolder + "/" + skin.name + ".skin";
		const string mtlGamePath = gameFolder + "/" + skin.name;
		cdfSkins.push_back(BridgeCompile::SCdfSkin { skin.name, skinGamePath, mtlGamePath + ".mtl" });
		if (!wantSkin)
			continue;
		const string skinPath = JoinPath(assetsRoot, skinGamePath);
		SMaterialOutcome& material = materialOutcomes[i];
		string error;
		stepStart = NowMilliseconds();
		CContentCGF content(skinPath.c_str());
		setExportInfo(content, true, maxInfluences > 4);
		CMaterialCGF* pMaterial = AddCharacterMaterial(content, skin.name, skin.materials);
		BridgeCompile::FillSkinningInfo(plan, *content.GetSkinningInfo());
		// One mesh node at the skeleton origin: the mesh is already in skeleton space, and a .skin holds one mesh only.
		CNodeCGF* pNode = new CNodeCGF;
		cry_strcpy(pNode->name, skin.name.c_str());
		pNode->type = CNodeCGF::NODE_MESH;
		pNode->localTM.SetIdentity();
		pNode->worldTM.SetIdentity();
		pNode->bIdentityMatrix = true;
		pNode->pParent = nullptr;
		pNode->pMaterial = pMaterial;
		pNode->pMesh = new CMesh;
		pNode->pMesh->CopyFrom(skin.mesh);
		pNode->pMesh->m_bbox = skin.mesh.m_bbox;
		content.AddNode(pNode);
		bool ok = SaveUncompiledCharacter(content, false, skinPath, error);
		saveMs += NowMilliseconds() - stepStart;
		ok = ok && compileNested(skinPath, "skin", error);

		std::vector<string> files;
		if (ok)
			files.push_back(skinPath);
		if (material.written)
			files.push_back(material.path);
		string result = "{\"kind\":\"skin\",\"name\":" + JsonText(skin.name) + ",\"files\":" + JsonList(files) + ",\"ok\":" + (ok ? "true" : "false")
		                + ",\"error\":" + JsonText(error) + ",\"warnings\":" + JsonList(material.warnings);
		string counts;
		counts.Format(",\"vertices\":%d,\"triangles\":%d,\"bones\":%d,\"textures_copied\":%d", skin.stats.vertices, skin.stats.triangles, boneCount, material.texturesCopied);
		result += counts + ",\"bone_report\":"
		          + BridgeCompile::BoneReportJson(plan, skin.stats, (*skin.pObject)["skin"], referencePath, referenceLoaded ? &referenceBones : nullptr)
		          + ",\"game_path\":" + JsonText(skinGamePath) + ",\"mtl\":" + JsonText(material.path) + ",\"mtl_game_path\":" + JsonText(mtlGamePath)
		          + ",\"folder\":" + JsonText(folder);
		if (!material.backup.empty())
			result += ",\"material_backup\":" + JsonText(material.backup);
		results.push_back(result + "}");
		if (ok)
			m_CC.pRC->AddInputOutputFilePair(packagePath, skinPath);
		else
			anyError = true;
	}

	if (wantCdf)
	{
		const string cdfPath = JoinPath(assetsRoot, gameFolder + "/" + characterName + ".cdf");
		std::vector<string> cdfWarnings;
		if (!wantChr && !BridgeCompile::FileExists(chrPath))
			cdfWarnings.push_back("The character definition names " + chrGamePath + ", which does not exist yet.");
		const bool ok = BridgeCompile::WriteText(cdfPath, BridgeCompile::CharacterDefinitionXml(chrGamePath, cdfSkins));
		results.push_back("{\"kind\":\"cdf\",\"name\":" + JsonText(characterName) + ",\"files\":" + JsonList(ok ? std::vector<string> { cdfPath } : std::vector<string>())
		                  + ",\"ok\":" + (ok ? "true" : "false") + ",\"error\":" + JsonText(ok ? string() : "Could not write " + cdfPath + ".")
		                  + ",\"warnings\":" + JsonList(cdfWarnings) + string().Format(",\"vertices\":0,\"triangles\":0,\"bones\":%d", boneCount)
		                  + ",\"game_path\":" + JsonText(gameFolder + "/" + characterName + ".cdf") + "}");
		if (ok)
			m_CC.pRC->AddInputOutputFilePair(packagePath, cdfPath);
		else
			anyError = true;
	}
	return finish(!anyError);
}
// End of Code Modification - Bridge Export Tool Characters
// End of Code Modification - Bridge Export Tool Offline Compile
