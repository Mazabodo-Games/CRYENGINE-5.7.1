// Code Modification - SVOGI Triangle Reflections Scene: Maintain the triangle scene requested by ray-traced reflections
// and Probe GI. Per-mesh and instance hierarchies are published as immutable snapshots for upload by the renderer.
// The independent reflection setting can request this scene with either Basic or Advanced Diffuse GI.

#pragma once

#if defined(FEATURE_SVO_GI)

#include <CryCore/smartptr.h>
#include <Cry3DEngine/I3DEngine.h>
#include <CryThreading/IJobManager.h>
#include <atomic>
#include <map>
#include <memory>
#include <vector>

#include "SvoBvhBuilder.h"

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
};

class CSvoBvhScene : public Cry3DEngineBase
{
public:
	CSvoBvhScene();
	~CSvoBvhScene();

	// Called from the main thread while a consumer requests the scene. CSvoEnv::m_csLockTree also protects
	// the renderer's snapshot reads, so publishing needs no additional lock.
	void Update(const Vec3& vCameraPos, const SRenderingPassInfo* pPassInfo, bool probeGIRequested);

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
	bool GatherSimulatedAttachment(ICharacterInstance& character, IAttachment& attachment, const Matrix34& nodeTM);
	void GatherCharacter(IRenderNode* pNode, size_t maxInstances, const SRenderingPassInfo* pPassInfo);
	std::map<const IAttachment*, SSkinnedBlas> m_skinned;
	// End of Code Modification - SVOGI Deformable Reflections

	struct SGatheredInstance
	{
		TBlasPtr   pBlas;
		Matrix34   objectToWorld;
		IMaterial* pMaterial;
		uint32     instanceId;
		// Code Modification - BVH Auto Merge: Preserve the shared mesh while the pose is waiting for a GPU slot.
		TBlasPtr   pFallbackBlas;
	};

	// Code Modification - SVOGI Triangle Reflections Terrain: Terrain tiles around the camera, built from the heightmap.
	void            GatherTerrain(const Vec3& vCameraPos, float radius);
	TBlasPtr        BuildTerrainTile(int tileX, int tileY, float tileSize, float step);
	std::map<std::pair<int, int>, TBlasPtr> m_terrainTiles;
	float           m_terrainStep = 0.0f;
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
	void            AddMeshInstance(IRenderMesh* pRenderMesh, const Matrix34& objectToWorld, IMaterial* pMaterial, uint32 instanceId, const CVegetation* pVegetation = nullptr, CStatObjFoliage* pFoliage = nullptr);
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
	int                              m_buildBudget = 0;

	// What the published geometry holds: mesh index by hierarchy, in packing order.
	std::vector<TBlasPtr>            m_packed;
	std::map<const SBlas*, uint32>   m_packedIndex;
	uint32                           m_lastAppendFrame = 0;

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
