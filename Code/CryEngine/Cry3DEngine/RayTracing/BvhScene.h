// Copyright 2026 Mazabodo. Custom addition to CRYENGINE 5.7.1, shared with the CRYENGINE community.
// Anyone interested is welcome to use and improve it.

// Code Modification - SVOGI Triangle Reflections Scene: Maintain the triangle scene requested by ray-traced reflections
// and Probe GI. Per-mesh and instance hierarchies are published as immutable snapshots for upload by the renderer.
// The independent reflection setting can request this scene with either Basic or Advanced Diffuse GI.

#pragma once

#if defined(FEATURE_SVO_GI)

#include <CryCore/smartptr.h>
#include <Cry3DEngine/I3DEngine.h>
#include <CryThreading/IJobManager.h>
#include <atomic>
#include <deque> // Code Modification - BVH Parallel Skinning
#include <map>
#include <memory>
#include <unordered_set> // Code Modification - RT Player Body
#include <unordered_map> // Code Modification - RT Player Body Bindings
#include <vector>

#include "BvhBuilder.h"

struct IRenderMesh;
struct IRenderNode;
struct IMaterial;
struct ICharacterInstance;
struct IAttachment;
class CVegetation;
class CStatObjFoliage;
class CMergedMeshRenderNode;

// 128 bytes, byte for byte the SSvoBvhInstance of CommonSVOBvh.cfi.
struct SSvoBvhInstanceGpu
{
	float  worldToObject[3][4];
	float  objectToWorld[3][4];
	uint32 nodeOffset;
	uint32 triOffset;
	uint32 instanceId;
	uint32 flags;
	uint32 materialOffset;
	// Index into SSvoBvhGeometry::meshes. The software traversal ignores it; the hardware backend uses it to pick the
	// bottom level structure of the instance.
	uint32 meshIndex;
	// Code Modification - BVH Traversal Bounds: Reuse padding so the DXR instance stride stays unchanged.
	uint32 numNodes;
	uint32 numTriangles;
	// End of Code Modification - BVH Traversal Bounds
};
static_assert(sizeof(SSvoBvhInstanceGpu) == 128, "SSvoBvhInstanceGpu must match SSvoBvhInstance in CommonSVOBvh.cfi");

// Code Modification - BVH Hair Texture Coordinates: Keep the renderer's upload stride in sync.
using SSvoBvhMaterialGpu = I3DEngine::SSvoBvhMaterial;

// One triangle corner: position plus four raw bytes (subset, UV base and skinned tangent frame on corners 0, 1 and 2).
struct SSvoBvhVertexGpu
{
	float  x, y, z;
	uint32 w;
};
static_assert(sizeof(SSvoBvhVertexGpu) == 16, "SSvoBvhVertexGpu is read as float4 by the shader");

// One triangle corner: packed texture coordinate and packed normal, see SvoBvhPacking.h.
struct SSvoBvhAttributeGpu
{
	uint32 uv;
	uint32 normal;
};
static_assert(sizeof(SSvoBvhAttributeGpu) == 8, "SSvoBvhAttributeGpu is read as uint2 by the shader");

enum ESvoBvhInstanceFlags : uint32
{
	// At least one subset of the instance is alpha tested or never drawn, so candidates must be checked per hit.
	eSvoBvhInstance_AlphaTest = 2,
	// Code Modification - RTAO Instance Masks: Instance categories, so ray queries can leave some of them out (DXR instance masks).
	eSvoBvhInstance_Terrain    = 4,
	eSvoBvhInstance_Vegetation = 8,
	eSvoBvhInstance_Dynamic    = 16,
	// End of Code Modification - RTAO Instance Masks
	// Code Modification - RT Sun Shadows Merged Vegetation: Auto-merged vegetation (merged meshes) carries this bit on top of
	// eSvoBvhInstance_Vegetation. Its poses are refitted in the ray tracing scene only every few frames, so its ray traced sun
	// shadows lag behind the swaying raster mesh and look wrong; the sun shadow rays leave it out and keep the map shadow.
	eSvoBvhInstance_MergedVegetation = 32,
	// End of Code Modification - RT Sun Shadows Merged Vegetation
	// Code Modification - RT Player Body: A mesh that only shadow rays (sun shadows, AO, GI) or only reflection rays may hit,
	// set by r_RT_Reflections_PlayerBody 1 and 2 from the engine shadow and recursion flags. The category bits above stay set
	// for the software shaders; the hardware scene maps these two to their own instance mask bits.
	eSvoBvhInstance_ShadowOnly     = 64,
	eSvoBvhInstance_ReflectionOnly = 128,
	// End of Code Modification - RT Player Body
};

class CSvoBvhScene : public Cry3DEngineBase
{
public:
	CSvoBvhScene();
	~CSvoBvhScene();

	// Called from the main thread while a consumer requests the scene.
	// Code Modification - RT Scene Ownership: CSvoManager::GetRTSceneLock protects the renderer's snapshot reads.
	void Update(const Vec3& vCameraPos, const SRenderingPassInfo* pPassInfo, bool probeGIRequested);
	// Code Modification - BVH Deferred Finish: Second half of Update (pose jobs, geometry, instances), called once the frame has
	// submitted its render jobs. Does nothing when no update is pending.
	void FinishUpdate();
	// End of Code Modification - BVH Deferred Finish

	// Drops everything (level unload, mode switched off). Waits for the build jobs still running.
	void Reset();

	_smart_ptr<I3DEngine::SSvoBvhGeometry>  GetGeometry() const  { return m_pGeometry; }
	_smart_ptr<I3DEngine::SSvoBvhInstances> GetInstances() const { return m_pInstances; }

private:
	// One mesh's hierarchy in object space. The GPU data is immutable once built and shared, by reference count, with
	// every geometry snapshot that contains the mesh, so publishing a snapshot never copies triangles.
	struct SBlas
	{
		_smart_ptr<I3DEngine::SSvoBvhMeshData> pData;
		AABB                                   localBox = AABB(AABB::RESET);
		uint32                                 numTriangles = 0;
		uint32                                 numSubsets = 1;
		uint32                                 lastUsedFrame = 0;
	};
	typedef std::shared_ptr<SBlas> TBlasPtr;

	struct SMeshKey
	{
		IRenderMesh* pMesh = nullptr;
		int          numVertices = 0;
		int          numIndices = 0;

		bool operator<(const SMeshKey& other) const
		{
			if (pMesh != other.pMesh) return pMesh < other.pMesh;
			if (numVertices != other.numVertices) return numVertices < other.numVertices;
			return numIndices < other.numIndices;
		}
	};

	// Everything the builder needs, copied out of the render mesh on the main thread so the worker never touches a
	// mesh that streaming may unload meanwhile.
	struct SBuildJob
	{
		SMeshKey            key;
		std::vector<Vec3>   positions;
		std::vector<Vec2>   uvs;
		std::vector<uint32> packedNormals;
		std::vector<uint32> indices;     // three per triangle
		std::vector<uint16> subsetIds;   // one per triangle
		// Code Modification - RT Reflections Blend Layer: Vertex colour alpha, one per vertex, which scales the Illum blend
		// layer mask. Empty when the mesh has no colour stream (alpha 1, as the raster pass sees white).
		std::vector<uint8>  vertexAlpha;
		// End of Code Modification - RT Reflections Blend Layer
		// Code Modification - RT Reflections Vertex Colors: Vertex colour RGB as one grey level per vertex, which Illum
		// %VERTCOLORS multiplies into the albedo (painted occlusion on rocks). Empty when every vertex is white.
		std::vector<uint8>  vertexGrey;
		// End of Code Modification - RT Reflections Vertex Colors
		uint32              numSubsets = 1;
		TBlasPtr            pResult;
	};
	typedef std::shared_ptr<SBuildJob> TBuildJobPtr;

	// Code Modification - SVOGI Deformable Reflections: Retain bind vertices and the stable BLAS corner order.
	struct SSkinVertex
	{
		uint16 joints[4];
		uint8 weights[4];
	};

	struct SSkinnedBlas
	{
		struct SWind
		{
			float frequency = 0.0f;
			float wave0 = 0.0f;
			float wave2 = 0.0f;
			float phase = 1.0f;
		};

		TBlasPtr pBlas;
		_smart_ptr<IRenderMesh> pSource;
		uint64 poseSignature = 0;
		// Code Modification - BVH Cloth Fallback: Simulation and skinning use distinct pose data.
		bool simulatedCloth = false;
		std::vector<Vec3> bindPositions;
		std::vector<Vec3> bindNormals;
		std::vector<Vec4> bindTangents;
		std::vector<Vec3> posedPositions;
		std::vector<uint32> posedNormals;
		std::vector<uint16> posedTangentAngles;
		std::vector<uint8> hairVertexAlpha;
		std::vector<Vec3> posedWindNormals;
		std::vector<SWind> hairWindBySubset;
		std::vector<SSkinVertex> skinVertices;
		std::vector<uint32> cornerVertexIds;
		std::vector<SvoBvh::SBox> primitiveBounds;
		std::vector<SvoBvh::SBox> nodeBounds;
	};

	static bool CreateSkinnedBlas(IRenderMesh* pMesh, IMaterial& material, SSkinnedBlas& result,
	                              const SMeshBoneMapping_uint8* pVegetationWeights = nullptr);
	static bool UpdateHairWind(SSkinnedBlas& mesh, IMaterial& material);
	static bool UpdateSkinnedBlas(SSkinnedBlas& mesh, const std::vector<DualQuat>& skinPalette,
	                              const Vec3& meshOffset, bool linearSkinning, float windTime);
	static bool RefitPosedBlas(SSkinnedBlas& mesh, float windTime = 0.0f);
	// Code Modification - BVH Cloth Fallback: Report whether a simulated instance was available.
	// Code Modification - RT Player Body: rayCategory is the eSvoBvhInstance_ShadowOnly / ReflectionOnly bit of the instance,
	// nodeRayClasses the rays the character node may be hit by (see NodeRayClasses).
	bool GatherSimulatedAttachment(ICharacterInstance& character, IAttachment& attachment, const Matrix34& nodeTM, uint32 rayCategory = 0);
	void GatherCharacter(IRenderNode* pNode, size_t maxInstances, const SRenderingPassInfo* pPassInfo, uint32 nodeRayClasses);
	// End of Code Modification - RT Player Body
	std::map<const IAttachment*, SSkinnedBlas> m_skinned;
	// Code Modification - BVH Parallel Skinning: Stages of a pose and the poses in flight during one gather; a deque keeps
	// their addresses stable.
	struct SPoseSnapshot
	{
		_smart_ptr<I3DEngine::SSvoBvhMeshData> pData;
		std::vector<SvoBvh::SWideNodeGpu>      nodes;
		uint8*                                 pTriangles = nullptr;
		uint8*                                 pAttributes = nullptr;
	};
	struct SPoseJob
	{
		SSkinnedBlas*         pMesh = nullptr;
		std::vector<DualQuat> palette;
		SPoseSnapshot         snapshot;
		Vec3                  meshOffset = Vec3(ZERO);
		float                 windTime = 0.0f;
		bool                  linearSkinning = false;
		std::atomic<bool>     failed { false };
		// Code Modification - BVH Chained Pose Jobs: Jobs of the current phase of this mesh still running; the last one to
		// finish starts the next phase (vertices and snapshot, then triangles, then the hierarchy).
		std::atomic<int>      pendingJobs { 0 };
		// End of Code Modification - BVH Chained Pose Jobs
	};
	static void PreparePose(SSkinnedBlas& mesh);
	static bool PoseVertices(SSkinnedBlas& mesh, const std::vector<DualQuat>& skinPalette, const Vec3& meshOffset,
	                         bool linearSkinning, size_t begin, size_t end);
	static void BeginPoseSnapshot(SSkinnedBlas& mesh, SPoseSnapshot& snapshot);
	static bool WritePosedTriangles(SSkinnedBlas& mesh, SPoseSnapshot& snapshot, float windTime, uint32 beginSlot, uint32 endSlot);
	static bool EndPoseSnapshot(SSkinnedBlas& mesh, SPoseSnapshot& snapshot);
	// Code Modification - BVH Chained Pose Jobs
	static void FinishPosePhase(SPoseJob* pPose, JobManager::SJobState* pJobState, int phase);
	bool        m_chainedPoseJobs = false; // the phases of this gather's poses start each other
	// End of Code Modification - BVH Chained Pose Jobs
	void        LaunchPoseJobs(SSkinnedBlas& mesh, const std::vector<DualQuat>& skinPalette, const Vec3& meshOffset,
	                           bool linearSkinning, float windTime);
	std::deque<SPoseJob>  m_poseJobs;
	JobManager::SJobState m_poseJobState;
	void                  FinishPoseJobs();
	// End of Code Modification - BVH Parallel Skinning
	// End of Code Modification - SVOGI Deformable Reflections

	struct SGatheredInstance
	{
		TBlasPtr   pBlas;
		Matrix34   objectToWorld;
		IMaterial* pMaterial;
		uint32     instanceId;
		// Code Modification - BVH Auto Merge: Preserve the shared mesh while the pose is waiting for a GPU slot.
		TBlasPtr   pFallbackBlas;
		uint32     category = 0; // Code Modification - RTAO Instance Masks: ESvoBvhInstanceFlags category bit, 0 for static meshes
		bool       fromCharacter = false; // Code Modification - BVH Gather Cache: added by a character (or, BVH Moving Entities, an entity mesh) node, gathered every frame
		// Code Modification - BVH Vegetation Sway Refresh: The plant and its shared rest mesh, so its wind pose can be
		// refreshed while the gather cache reuses the instance.
		const CVegetation* pSwayVegetation = nullptr;
		TBlasPtr           pSwaySource;
		// End of Code Modification - BVH Vegetation Sway Refresh
	};

	// Code Modification - SVOGI Triangle Reflections Terrain: Terrain tiles around the camera, built from the heightmap.
	void            GatherTerrain(const Vec3& vCameraPos, float radius);
	TBlasPtr        BuildTerrainTile(int tileX, int tileY, float tileSize, float step);
	std::map<std::pair<int, int>, TBlasPtr> m_terrainTiles;
	float           m_terrainStep = 0.0f;
	// Code Modification - BVH Terrain Step Switch: Tiles of a new step are built here while the old ones stay traced.
	typedef std::map<std::pair<int, int>, TBlasPtr> TTerrainTiles;
	bool            CollectTerrainTiles(TTerrainTiles& tiles, float step, const Vec3& vCameraPos, float radius, int& buildBudget, bool bGather);
	TTerrainTiles   m_pendingTerrainTiles;
	float           m_pendingTerrainStep = 0.0f;
	bool            m_terrainSetSwapped = false; // the new tiles are packed in the frame they replace the old ones
	// End of Code Modification - BVH Terrain Step Switch
	Vec4            m_terrainBaseTexGen = Vec4(0.0f, 0.0f, 0.0f, 0.0f);
	// End of Code Modification - SVOGI Triangle Reflections Terrain
	void            DrainFinishedBuilds();
	void            GatherInstances(const Vec3& vCameraPos, float radius, const SRenderingPassInfo* pPassInfo);
	// Code Modification - BVH Auto-Merged Vegetation: Share source geometry across sector instances.
	struct SMergedPoseCandidate
	{
		const CMergedMeshRenderNode* pNode;
		CStatObj* pObject;
		size_t instance;
		uint32 group;
		uint32 sample;
		float distanceSquared;
	};
	void            GatherMergedVegetation(const CMergedMeshRenderNode& node, const Vec3& cameraPosition, float radiusSquared,
	                                       size_t maxInstances, std::vector<SMergedPoseCandidate>& candidates);
	// Code Modification - BVH Auto Merge Diagnostics: Distinguish a missing simulation from a pose that did not change.
	enum class EMergedPoseUpdate { NotUpdated, NoSimulation, Unchanged, Refitted };
	// Code Modification - BVH Auto Merge Physics: Preserve independent poses for instances of the same plant.
	TBlasPtr        RefitMergedVegetation(const CMergedMeshRenderNode& node, uint32 group, uint32 sample, const Matrix34& transform,
	                                     CStatObj& object, IMaterial& material, const TBlasPtr& source, bool updatePose, std::vector<DualQuat>& palette,
	                                     EMergedPoseUpdate* pPoseUpdate);
	std::map<std::tuple<const CMergedMeshRenderNode*, uint32, uint32>, SSkinnedBlas> m_mergedVegetation;
	// End of Code Modification - BVH Auto Merge Physics
	void            AddRenderNode(IRenderNode* pNode, const Vec3& vCameraPos, float radiusSq);
	// Code Modification - RT Player Body: rayCategory is added to the instance category (eSvoBvhInstance_ShadowOnly / ReflectionOnly).
	void            AddMeshInstance(IRenderMesh* pRenderMesh, const Matrix34& objectToWorld, IMaterial* pMaterial, uint32 instanceId, const CVegetation* pVegetation = nullptr, CStatObjFoliage* pFoliage = nullptr, uint32 rayCategory = 0);
	// End of Code Modification - RT Player Body
	// Code Modification - RT Player Body: Which rays may hit a node or an attachment, from the same engine flags the raster
	// passes use (recursion flags for reflections, shadow caster flags for shadows). Bit 1 = reflection rays, bit 2 = shadow rays.
	uint32          NodeRayClasses(const IRenderNode* pNode) const;
	uint32          AttachmentRayClasses(const IAttachment& attachment, uint32 nodeRayClasses) const;
	bool            IsLocalPlayerNode(const IRenderNode* pNode) const;
	void            UpdateLocalPlayer();
	void            CollectAttachmentNodes(ICharacterInstance& character, int depth);
	int                                    m_playerBodyMode = 0;     // r_RT_Reflections_PlayerBody of the current gather
	uint32                                 m_localPlayerId = 0;      // EntityId of the local player, mode 2 only
	std::unordered_set<const IRenderNode*> m_localPlayerAttachmentNodes; // bone attachment render nodes of the local player, mode 2 only
	// Code Modification - RT Player Body Bindings: A bone attachment binding (a weapon in a hand) is a render node of its own
	// whose recursion flag the game may leave set while the body it hangs on is reflected; the map lets the binding follow
	// the reflection class of its parent character.
	uint32          NodeRayClasses(const IRenderNode* pNode, int depth) const;
	bool            ParentBodyReflected(const IRenderNode* pNode, int depth) const;
	void            CollectBindingParents();
	std::unordered_map<const IRenderNode*, IRenderNode*> m_bindingParents; // binding render node -> parent character node, modes 1 and 2
	// End of Code Modification - RT Player Body Bindings
	// End of Code Modification - RT Player Body
	// Code Modification - BVH Vegetation: Refit individual wind poses against the shared undeformed hierarchy.
	struct SVegetationBlas
	{
		TBlasPtr source;
		TBlasPtr posed;
		Vec3 bend = Vec3(ZERO);
	};
	TBlasPtr        RefitVegetation(const CVegetation& vegetation, uint32 instanceId, const Matrix34& objectToWorld, IMaterial& material, const TBlasPtr& source);
	std::map<std::pair<const CVegetation*, uint32>, SVegetationBlas> m_vegetation;
	TBlasPtr        RefitPhysicalFoliage(CStatObjFoliage& foliage, IRenderMesh* pMesh, const Matrix34& objectToWorld, IMaterial& material);
	std::map<const CStatObjFoliage*, SSkinnedBlas> m_physicalFoliage;
	uint32          m_vegetationTrianglesRemaining = 0;
	uint32          m_newPosesRemaining = 0; // Code Modification - BVH Pose Hold: New per-plant copies left this frame.
	uint32          m_immediateTrianglesRemaining = 0; // Code Modification - BVH Immediate Small Builds
	bool            m_bPublishNow = false;             // Code Modification - BVH Immediate Small Builds
	// End of Code Modification - BVH Vegetation
	TBlasPtr        FindOrRequestBlas(IRenderMesh* pRenderMesh);
	static bool     GatherMesh(IRenderMesh* pRenderMesh, SBuildJob& job, SSkinnedBlas* pSkin = nullptr);
	static TBlasPtr BuildBlas(const SBuildJob& job, std::vector<uint32>* pCornerVertexIds = nullptr);
	void            UpdatePackedGeometry();
	void            UpdateInstances();
	uint32          AddMaterialTable(IMaterial* pMaterial, uint32 numSubsets, std::vector<SSvoBvhMaterialGpu>& materials, std::vector<int>& textureIds, std::vector<Vec3>& fallbackTints, std::vector<I3DEngine::SSvoBvhHitMaterialMaps>& hitMaps, bool& bOutAlphaTest);

	std::map<SMeshKey, TBlasPtr>     m_blasCache;      // a null entry marks a mesh that cannot be built
	std::map<SMeshKey, uint32>       m_retryFrame;     // meshes whose data was not loaded yet
	std::map<SMeshKey, TBuildJobPtr> m_buildsInFlight;
	std::vector<TBuildJobPtr>        m_finishedBuilds; // pushed by the workers
	CryCriticalSection               m_finishedLock;
	std::atomic<int>                 m_numJobsRunning;
	// The job system writes the running state of every job into one of these; starting a job without it crashes.
	JobManager::SJobState            m_buildJobState;

	std::vector<SGatheredInstance>   m_gathered;
	// Code Modification - RTAO BVH Nearest First: the render nodes in reach, in the order they are gathered, and whether the
	// last gather reached the instance cap (then the next one takes the nearest first).
	std::vector<std::pair<IRenderNode*, EERType>> m_gatherCandidates;
	bool                             m_bNearestFirst = false;
	// Code Modification - BVH Gather Cache: Non-character instances of the last full gather, reused between full gathers. The
	// materials are held so a node removed in between cannot free one still referenced by the list.
	// The static block stays in m_gathered after the characters from one frame to the next and is moved, never copied, so
	// reusing it costs no reference counting.
	std::vector<SGatheredInstance>   m_staticHold;
	std::vector<_smart_ptr<IMaterial>> m_staticMaterials;
	size_t                           m_characterCount = 0;
	size_t                           m_staticCount = 0;
	bool                             m_staticSegmentValid = false;
	size_t                           m_pendingInstancesEnd = 0; // Code Modification - BVH Deferred Finish
	bool                             m_finishPending = false;    // Code Modification - BVH Deferred Finish
	bool                             m_gatherCacheThisFrame = false; // this frame's gather may be reused
	bool                             m_gatherCacheFull = false;      // this frame's gather was a full one
	void                             FinishGatherCache(size_t staticEnd);
	// Code Modification - BVH Instance Cache: GPU records of the static block, valid for one packing layout.
	std::vector<SSvoBvhInstanceGpu>  m_cachedInstances;
	std::vector<SvoBvh::SBuildPrimitive> m_cachedBoxes;
	std::vector<SSvoBvhMaterialGpu>  m_cachedMaterials;
	std::vector<int>                 m_cachedTextureIds;
	std::vector<I3DEngine::SSvoBvhHitMaterialMaps> m_cachedHitMaps;
	std::vector<Vec3>                m_cachedFallbackTints;
	std::map<std::pair<IMaterial*, uint32>, std::pair<uint32, bool>> m_cachedMaterialTables;
	uint64                           m_instanceCacheGeometry = 0;
	size_t                           m_instanceCacheCount = 0;
	bool                             m_instanceCacheValid = false;
	int                              m_materialMapMode = -1; // Code Modification - RT Reflections Average Material Maps: settings the cached records were built with
	// End of Code Modification - BVH Instance Cache
	Vec3                             m_staticGatherCamera = Vec3(ZERO);
	float                            m_staticGatherRadius = 0.0f;
	uint32                           m_staticGatherFrame = 0;
	int                              m_staticGatherKey = -1;
	// Code Modification - BVH Vegetation Sway Refresh: Wind poses follow this cadence instead of the full gathers.
	uint32                           m_lastSwayFrame = 0;
	TBlasPtr        PoseVegetation(const CVegetation& vegetation, uint32 instanceId, const Matrix34& objectToWorld, IMaterial& material, const TBlasPtr& source);
	void            RefreshVegetationSway(size_t first, size_t count);
	// End of Code Modification - BVH Vegetation Sway Refresh
	// End of Code Modification - BVH Gather Cache
	// End of Code Modification - RTAO BVH Nearest First
	int                              m_buildBudget = 0;

	// What the published geometry holds: mesh index by hierarchy, in packing order.
	std::vector<TBlasPtr>            m_packed;
	std::map<const SBlas*, uint32>   m_packedIndex;
	uint32                           m_lastAppendFrame = 0;
	uint32                           m_lastLayoutFrame = 0; // Code Modification - BVH Budget Priority: When the packed set was last rebuilt.

	_smart_ptr<I3DEngine::SSvoBvhGeometry>  m_pGeometry;
	_smart_ptr<I3DEngine::SSvoBvhInstances> m_pInstances;
	uint32                                  m_geometryGeneration = 0;
	uint32                                  m_layoutGeneration = 0;
	uint32                                  m_instanceGeneration = 0;
	uint64                                  m_instanceHash = 0;
	// Code Modification - BVH TLAS Refit: Keep leaf order while the same instances deform or move.
	std::vector<uint32>                      m_tlasInstanceIds;
	std::vector<uint32>                      m_tlasOrder;
	std::vector<SvoBvh::SWideNodeGpu>          m_tlasNodes;
	std::vector<SvoBvh::SBox>                 m_tlasPrimitiveBounds;
	std::vector<SvoBvh::SBox>                 m_tlasNodeBounds;
	uint32                                  m_lastTlasBuild = 0;
	// End of Code Modification - BVH TLAS Refit
	uint32                                  m_frameId = 0;
	Vec4                                    m_probeCoverage = Vec4(0, 0, 0, 0);
};

#endif
// End of Code Modification - SVOGI Triangle Reflections Scene
