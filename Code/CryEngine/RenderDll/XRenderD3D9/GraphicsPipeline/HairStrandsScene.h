// Copyright 2026 Mazabodo. Custom addition to CRYENGINE 5.7.1, shared with the CRYENGINE community.
// Anyone interested is welcome to use and improve it.

// Code Modification - Strand Hair Scene: Whole file is new.
// Hair drawn as individual strands. This part lives on the main thread: it loads .cryhair assets, keeps the spawned
// hair instances, follows the entity each one is attached to and drives the test motions; the render thread takes a
// snapshot of it every frame (CHairStrandsStage).
//
// .cryhair, version 1 (little endian):
//   header   char magic[4] = "CRHR"; uint32 version; uint32 strandCount; uint32 pointCount;
//            float scalpCentre[3] (object space, the hair's shading normal points away from it); uint32 flags (0)
//   strands  strandCount x { uint32 firstPoint; uint32 pointCount; uint32 guideStrand (0xFFFFFFFF = guide); uint32 group }
//   points   pointCount  x { float position[3] (m, object space); float radius (m); float color[3] (linear); float reserved }
// Strands run root to tip. Guide strands are simulated; every other strand follows the guide it names, by the
// displacement of the guide at the same position along it. Groups are kept for later use.
#pragma once

namespace HairStrands
{
//! One strand point as the GPU reads it: object-space position and radius.
struct SGpuPoint
{
	Vec3  position;
	float radius;
};

//! Shading data of one strand point: linear color and the position along the strand (0 root, 1 tip).
struct SGpuPointShade
{
	Vec3  color;
	float along;
};

//! A simulated (guide) strand as the GPU reads it.
struct SGpuGuide
{
	uint32 firstPoint;
	uint32 pointCount;    //!< Simulated points, at most kMaxGuidePoints
	uint32 firstSimPoint; //!< Its first point in the simulation buffers
	uint32 unused;
};

//! The guide a point follows and the position along that guide, in guide points.
struct SGpuPointGuide
{
	uint32 guide;
	float  coordinate;
};

// Code Modification - Strand Hair Flowing Physics: Followers blend three guides, so neighbouring clumps do not move
// as separate rigid blocks (r_HairStrands_Simulation 2).
//! The three guides a strand follows, nearest root first: guide index in the low 24 bits, weight 0-255 in the high 8.
struct SGuideBlend
{
	uint32 guides[3];
};
// End of Code Modification - Strand Hair Flowing Physics

struct SStrand
{
	uint32 firstPoint;
	uint32 pointCount;
	uint32 guideStrand;
	uint32 group;
};

struct SAsset
{
	string                      path;
	Vec3                        scalpCentre = Vec3(ZERO);
	float                       headRadius = 0.0f; //!< Mean distance of the roots from scalpCentre (m)
	AABB                        bounds = AABB(AABB::RESET);
	std::vector<SStrand>        strands;
	std::vector<SGpuPoint>      points;
	std::vector<SGpuPointShade> shades;
	//! Start point of every segment; the top bit marks the last segment of a strand, which also owns its tip. The
	//! strands are in a shuffled order, so the segments of the first strands are an even sample of the whole hair.
	std::vector<uint32>         segments;
	//! Segments of the first n + 1 strands in that order: drawing segments [0, segmentEnds[n]) draws n + 1 strands.
	std::vector<uint32>         segmentEnds;
	std::vector<SGpuGuide>      guides;          //!< Simulated strands
	uint32                      guidePointCount = 0;
	std::vector<SGpuPointGuide> pointGuides;     //!< Per point: the guide it follows
	std::vector<SGuideBlend>    guideBlends;     //!< Per strand: its three nearest guides // Code Modification - Strand Hair Flowing Physics
};

// Code Modification - Strand Hair Skin Binding: Hair on a skinned body (fur on a shoulder) follows the skin, not one joint.
//! Skin binding of one strand point: the joints and weights of the body vertex nearest the root of its strand, so the
//! whole strand moves with the skin under its root.
struct SGpuSkinBinding
{
	uint32 joints01; //!< Skeleton joint ids, 16 bits each
	uint32 joints23;
	uint32 weights;  //!< 4 x 8 bits, summing to 255
	uint32 unused;
};
// End of Code Modification - Strand Hair Skin Binding

//! A collision capsule of the body the hair rests on, in world space (a sphere when both ends are equal).
struct SCapsule
{
	Vec3  a;
	Vec3  b;
	float radius;
};

static const uint32 kLastSegmentBit = 0x80000000u;
static const int    kMaxInstances = 8;
static const int    kMaxCapsules = 8;
//! Longest simulated strand; longer guides are simulated over their first points only.
static const uint32 kMaxGuidePoints = 64;

//! What the render thread needs of one hair instance this frame.
struct SInstanceSnapshot
{
	std::shared_ptr<const SAsset> pAsset;
	Matrix34                      worldTM;
	uint32                        id;
	EntityId                      entityId = 0;       // Code Modification - Strand Hair Flowing Physics: Character it is attached to; its grooms share one grid
	float                         frameTime = 0.0f;   // s, main-thread frame that produced this pose
	Vec3                          wind = Vec3(ZERO);  // m/s at the hair
	bool                          bTeleported = false; // The pose jumped: the simulation restarts from the rest shape
	int                           capsuleCount = 0;
	SCapsule                      capsules[kMaxCapsules];
	// Code Modification - Strand Hair Skin Binding: Skin-bound hair: per-point bindings and this frame's skinning
	// palette (skeleton joint pose relative to its default pose, character space). worldTM is then the character's.
	std::shared_ptr<const std::vector<SGpuSkinBinding>> pSkinBindings;
	std::vector<DualQuat>                               skinPalette;
	// End of Code Modification - Strand Hair Skin Binding
	// Code Modification - Strand Hair Physics Tuning: Scales of the simulation's shape stiffness, air drag and grid
	// friction, set per instance with r_HairStrands_Physics (an instance property, as the hair has no entity of its own).
	Vec3                                                physicsScale = Vec3(1.0f);
	// End of Code Modification - Strand Hair Physics Tuning
};

bool LoadAsset(const char* szPath, SAsset& asset, string& error);

void RegisterCommands();
//! Main thread, once per frame: follows attached entities, applies the test motion, collects the collision capsules
//! and the wind, draws the debug lines.
void UpdateMainThread();
// Code Modification - Strand Hair Frame Sync
//! Main thread, after UpdateMainThread: the instances as this frame placed them.
void BuildSnapshot(std::vector<SInstanceSnapshot>& instances);
//! Render thread, with the render commands of the same frame: the instances to draw.
void SetRenderSnapshot(const std::vector<SInstanceSnapshot>& instances);
// End of Code Modification - Strand Hair Frame Sync
//! Render thread: copies the instances of the frame it renders. Returns false when nothing is spawned.
bool GetRenderSnapshot(std::vector<SInstanceSnapshot>& instances);
}
// End of Code Modification - Strand Hair Scene
