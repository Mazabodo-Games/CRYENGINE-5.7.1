// Copyright 2026 Mazabodo. Custom addition to CRYENGINE 5.7.1, shared with the CRYENGINE community.
// Anyone interested is welcome to use and improve it.

// Code Modification - Shared Collision Generators: Collision builders shared by the Bridge Export Tool and the LOD
// Generator plugins, compiled into each plugin from source so an improvement here reaches both. No Qt and no plugin types.
#pragma once

#include <CryMath/Cry_Math.h>
#include <CryString/CryString.h>
#include <vector>

struct IStatObj;
struct IPhysicalWorld;
struct phys_geometry;

namespace CollisionGen
{
enum class ECollisionMode
{
	None,        // render only
	RenderMesh,  // the model itself, simplified only when over e_PhysProxyTriLimit
	Voxel,       // closed mesh rebuilt from the solid voxel grid, then simplified
	Boxes,       // boxes, spheres and capsules fitted to the voxel grid
	Convex,      // convex pieces split where the model is hollow or concave
	BoundingBox  // one box around the part
};

//! Parses "none", "render_mesh", "voxel", "boxes", "convex", "bounding_box"; anything else gives RenderMesh.
ECollisionMode ParseCollisionMode(const char* szMode);

//! Every value the generators use. Preset() fills them from "low", "medium" or "high" (unknown names give medium);
//! the DCC tools and the LOD Generator UI then override single fields.
struct SCollisionParams
{
	ECollisionMode mode = ECollisionMode::Convex; // default collision (user, 2026-12-16)
	int   resolution = 50;              // voxels along the longest side (Voxel, Boxes, Convex)
	float voxelSize = 0.0f;             // metres per voxel; above 0 it wins over resolution
	int   targetTriangles = 1200;       // Voxel: triangles of the simplified mesh (also capped by e_PhysProxyTriLimit)
	float keepPercent = 0.0f;           // Voxel: above 0, keep this percent of the voxel mesh (the lower target wins)
	float boxFill = 0.88f;              // Boxes: a box grows over a layer only when this share of it is solid
	float boxCoverage = 0.92f;          // Boxes: stop once this share of the model volume is covered
	float boxMinPiecePercent = 0.2f;    // Boxes: a new piece must add at least this percent of the model volume
	bool  boxMerge = true;              // Boxes: merge boxes whose common bounds are still as solid as boxFill
	bool  boxRoundShapes = true;        // Boxes: also try spheres and capsules
	int   maxPieces = 32;               // Boxes: most pieces per part
	int   convexMaxHulls = 32;          // Convex: most hulls per part
	float convexConcavity = 0.15f;      // Convex: keep splitting while more than this share of a hull is empty
	float convexMinHullPercent = 0.5f;  // Convex: never split off a hull under this percent of the model volume

	static SCollisionParams Preset(const char* szQuality);
};

struct SCollisionReport
{
	int                 sourceTriangles = 0;
	int                 meshTriangles = 0;  // triangles of all trimesh proxies built
	int                 shapes = 0;
	int                 boxes = 0, spheres = 0, capsules = 0;
	float               coverage = -1.0f;   // Boxes only: share of the model volume covered
	string              voxels;             // grid size, "XxYxZ", for voxel based modes
	double              buildMilliseconds = 0.0;
	std::vector<string> warnings;
};

//! Builds the collision of one part from its welded triangles (positions in part space). Every returned geometry is
//! registered with the physics geometry manager; pass each to AddCollisionPart (or release it) when done.
std::vector<phys_geometry*> BuildCollisionGeometry(const std::vector<Vec3>& positions, const std::vector<int>& indices,
                                                   const SCollisionParams& params, SCollisionReport& report);

//! Physics for a caller without gEnv (the Resource Compiler): its own physical world, and the triangle limit to use
//! instead of the e_PhysProxyTriLimit CVar (0 keeps the CVar, or 5000 when there is no console).
struct SCollisionContext
{
	IPhysicalWorld* pWorld = nullptr;
	int             triangleLimit = 0;
};

//! Same as above with an explicit physical world (added for the Resource Compiler; the signature above is unchanged).
std::vector<phys_geometry*> BuildCollisionGeometry(const std::vector<Vec3>& positions, const std::vector<int>& indices,
                                                   const SCollisionParams& params, SCollisionReport& report,
                                                   const SCollisionContext& context);

//! Adds one "$physics_proxy" sub-object carrying pPhys to pRoot; the loader uses it as the collision of the part in
//! parentSlot (-1 for the root) and never draws it.
void AddCollisionPart(IStatObj* pRoot, phys_geometry* pPhys, int parentSlot);

//! Most triangles a collision mesh may keep: e_PhysProxyTriLimit, clamped to the 16 bit index limit.
int CollisionTriangleBudget();
} // namespace CollisionGen
// End of Code Modification - Shared Collision Generators
