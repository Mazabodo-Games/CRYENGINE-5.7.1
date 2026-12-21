// Copyright 2026 Mazabodo. Custom addition to CRYENGINE 5.7.1, shared with the CRYENGINE community.
// Anyone interested is welcome to use and improve it.

// Code Modification - Bridge Export Tool Shared Compile: The part of a Bridge Export Tool export that does not need the
// editor: request layout, mesh building, material file, collision source and texture copies. The Sandbox plugin (live
// export through the pipe) and the Resource Compiler converter (export with no Sandbox open) both compile this file, so
// both produce the same .cgf and .mtl from the same request. No Qt and no editor types.
#pragma once

#include "BridgeJson.h"
#include "../CollisionGen/CollisionGen.h"

#include <Cry3DEngine/IIndexedMesh.h>
#include <CrySystem/XML/IXml.h>
// Code Modification - Bridge Export Tool Characters: CSkinningInfo for the character functions below.
#include <Cry3DEngine/CGF/CGFContent.h>
// End of Code Modification - Bridge Export Tool Characters
#include <vector>

namespace BridgeCompile
{
//! Letters, digits, '_' and '-' only; empty names become "BridgeAsset".
string SafeName(const string& name);

//! Splits a .bridgeexport package: uint32 header length, UTF-8 JSON header, then the stream block.
bool ParsePackage(const std::vector<uint8>& bytes, BridgeJson::SValue& header, size_t& blobOffset, string& error);

//! One CGF to write: a DCC hierarchy (top object and the children that name it as parent) with one merged material.
struct SAssetPlan
{
	string                         name;          // SafeName of the top object
	std::vector<const BridgeJson::SValue*> parts; // top object first
	std::vector<string>            partNames;     // unique SafeNames, one per part
	std::vector<const BridgeJson::SValue*> materials; // merged: parts share a slot for the same material name
	std::vector<std::vector<int>>  materialRemaps; // per part: DCC slot -> merged slot
	string                         gameFolder;    // <target folder>/<name>
	string                         cgfGamePath;   // <gameFolder>/<name>.cgf
	string                         mtlGamePath;   // <gameFolder>/<name> (no extension, as material names are written)
};

//! Groups the request's objects into assets and fills their paths under targetFolder (e.g. "Objects/_temp").
std::vector<SAssetPlan> PlanAssets(const BridgeJson::SValue& objects, const string& targetFolder);

//! The target folder from the options, without leading or trailing slashes.
string TargetFolder(const BridgeJson::SValue& options);

struct SMeshStats
{
	double compileMilliseconds = 0.0;
	int    vertices = 0;
	int    triangles = 0;
};

//! Builds and compiles the engine mesh of one part from its per-corner streams.
bool BuildMesh(const BridgeJson::SValue& object, const uint8* pBlob, size_t blobSize, int materialCount,
               const std::vector<int>& materialRemap, CMesh& mesh, SMeshStats& stats, string& error);

//! Fills a "Material" root node with one sub-material per DCC material. Texture slots stay empty: the Texture Toolkit
//! fills them after converting the copied sources, so the conversion rules live in one place only.
// Code Modification - Bridge Export Tool Character Materials: Characters pick a shader per part ("shader" field set by
// the DCC: HumanSkin, Hair, Eye or Illum) and an untextured part gets the engine's white map, so its colour shows
// instead of the engine's missing-texture default. Props pass false and keep the original material exactly.
void FillMaterialXml(XmlNodeRef root, const std::vector<const BridgeJson::SValue*>& materials, bool characterMaterials = false);
// End of Code Modification - Bridge Export Tool Character Materials

//! Welded positions and triangles of one part, for the collision generators.
bool BuildCollisionSource(const BridgeJson::SValue& object, const uint8* pBlob, size_t blobSize,
                          std::vector<Vec3>& positions, std::vector<int>& indices);

//! The options' "collision" block as generator parameters (mode, quality preset and every hand-set field).
CollisionGen::SCollisionParams ReadCollisionParams(const BridgeJson::SValue& options);

//! Copies the textures the materials use into folder (absolute, native or '/' separators). A file that is already
//! there, or was moved to _SourceTextures by an earlier conversion, is not copied again. Returns the count copied.
int CopyTextures(const std::vector<const BridgeJson::SValue*>& materials, const string& folder, std::vector<string>& warnings);

//! UTF-8 path helpers on the Win32 API (the Resource Compiler is not built as C++17, so no std::filesystem).
bool   FileExists(const string& path);
int64  FileSize(const string& path); // -1 when missing
bool   EnsureFolder(const string& path);
bool   CopyFileOver(const string& source, const string& target);
bool   ReadBytes(const string& path, std::vector<uint8>& bytes);
bool   WriteText(const string& path, const string& text);
string AbsolutePath(const string& path); // '/' separators

//! The placeholder mesh a "$physics_proxy" part carries; the loader never draws it.
const CMesh& ProxyPlaceholderMesh();

// Code Modification - Bridge Export Tool Characters: Character requests (cmd "send_character") turned into engine
// structs: skeleton, skinning info, skinned mesh, bone report and character definition. Only CryCommon types are used,
// so the Sandbox plugin can validate a request at once; writing and compiling the .chr/.skin stays in the Resource
// Compiler, which owns the uncompiled-chunk saver and the skinning compiler.
struct SBridgeBone
{
	string   name;
	int      parent = -1; // index in SSkeletonPlan::bones, -1 for a root
	Matrix34 b2w;         // bind pose bone-to-skeleton, metres, orthonormalized
	bool     deform = true;
	bool     mirrored = false; // the DCC matrix had a negative determinant (cannot be fixed by orthonormalizing)
	float    scaleError = 0.0f; // largest |axis length - 1| of the DCC matrix
};

struct SSkeletonPlan
{
	std::vector<SBridgeBone> bones;            // depth-first, roots first, children sorted by name
	std::vector<int>         newIndexOfSource; // DCC bone index -> index in bones
	string                   root;
	string                   renamedPrefix;
	bool                     rootResetToIdentity = false; // a "Bip01..." root sent rotated or off the origin
};

//! Reads the request's "skeleton" and sorts it the way the engine stores bones (depth-first, root first, siblings by
//! name). Errors: malformed entries, bad parent indices, cycles.
bool ParseSkeleton(const BridgeJson::SValue& skeleton, SSkeletonPlan& out, std::vector<string>& errors);

//! The checks the engine's character loader makes, run before anything is written: bone count, one root, root
//! orientation, right-handed orthonormal bind matrices, unique names.
bool ValidateSkeleton(const SSkeletonPlan& plan, std::vector<string>& errors, std::vector<string>& warnings);

//! Bone descriptions and bone entities of the skeleton, as the stock importers fill them before the uncompiled save.
void FillSkinningInfo(const SSkeletonPlan& plan, CSkinningInfo& skin);

struct SSkinStats
{
	int              dccVertices = 0;
	int              vertices = 0;  // welded mesh vertices (the engine's internal skin vertices)
	int              triangles = 0;
	int              unweightedVertices = 0;
	int              truncatedVertices = 0;
	int              droppedSmallWeights = 0;
	std::vector<int> verticesPerBone; // per skeleton bone: DCC vertices it influences
};

//! Builds the uncompiled skinned mesh of one object: welded vertices with TOPOLOGY_IDS from "corner_vertex", subsets
//! per material, BONEMAPPING (+EXTRABONEMAPPING when maxInfluences is 8). The skinning compiler finishes it.
bool BuildSkinnedMesh(const BridgeJson::SValue& object, const uint8* pBlob, size_t blobSize, const SSkeletonPlan& plan,
                      int maxInfluences, CMesh& mesh, SSkinStats& stats, string& error);

//! JSON object of the bone report of one .skin. pReferenceBones: bone names of options.reference_chr when read.
string BoneReportJson(const SSkeletonPlan& plan, const SSkinStats& stats, const BridgeJson::SValue& dccSkin,
                      const string& referencePath, const std::vector<string>* pReferenceBones);

struct SCdfSkin
{
	string name;         // attachment name
	string skinGamePath; // .skin, game path
	string mtlGamePath;  // .mtl, game path (empty for none)
};

//! Character definition text, in the format Sandbox's importer writes.
string CharacterDefinitionXml(const string& chrGamePath, const std::vector<SCdfSkin>& skins);
// End of Code Modification - Bridge Export Tool Characters
} // namespace BridgeCompile
// End of Code Modification - Bridge Export Tool Shared Compile
