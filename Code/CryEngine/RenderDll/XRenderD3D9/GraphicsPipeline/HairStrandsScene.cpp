// Copyright 2026 Mazabodo. Custom addition to CRYENGINE 5.7.1, shared with the CRYENGINE community.
// Anyone interested is welcome to use and improve it.

// Code Modification - Strand Hair Scene: Whole file is new, see HairStrandsScene.h for the purpose.
#include "StdAfx.h"
#include "HairStrandsScene.h"

#include <CryEntitySystem/IEntitySystem.h>
#include <CryAnimation/ICryAnimation.h>
#include <CrySystem/ITimer.h>
// Code Modification - Strand Hair Skin Binding: Bind-pose vertices and weights of the character's skins.
#include <CryAnimation/IAttachment.h>
#include <CryRenderer/IRenderMesh.h>
#include <map> // Code Modification - Strand Hair Character Definition
#include <set> // Code Modification - Strand Hair Character Definition
// End of Code Modification - Strand Hair Skin Binding

namespace HairStrands
{
namespace
{
const uint32 kHairStrandsFileVersion = 1;
// Limits that keep a damaged file from asking for gigabytes; the densest planned tier is ~150k strands x 32 points.
const uint32 kHairStrandsMaxStrands = 1u << 20;
const uint32 kHairStrandsMaxPoints = 1u << 24;

struct SFileHeader
{
	char   magic[4];
	uint32 version;
	uint32 strandCount;
	uint32 pointCount;
	float  scalpCentre[3];
	uint32 flags;
};

struct SFilePoint
{
	float position[3];
	float radius;
	float color[3];
	float reserved;
};

struct SInstance
{
	std::shared_ptr<const SAsset> pAsset;
	Matrix34                      previousTM = Matrix34(IDENTITY);
	bool                          bTeleported = true; // The first frame starts from the rest shape
	Vec3                          wind = Vec3(ZERO);  // Level wind at the hair (m/s), read on the main thread
	int                           capsuleCount = 0;
	SCapsule                      capsules[kMaxCapsules];
	Matrix34                      spawnTM;     // Where it was spawned, or the entity pose when the test motion started
	string                        entityName;  // Empty: the hair stays where it was spawned
	string                        jointName;   // Empty: the hair follows the entity; else this joint of its character
	EntityId                      entityId = 0;
	Matrix34                      worldTM;
	uint32                        id = 0;
	// Code Modification - Strand Hair Skin Binding: jointName "skin" binds every strand to the skin under its root.
	std::shared_ptr<const std::vector<SGpuSkinBinding>> pSkinBindings;
	std::vector<DualQuat>                               skinPalette;
	// End of Code Modification - Strand Hair Skin Binding
	// Code Modification - Strand Hair Skull Fit: Skull centre from the head mesh of the character, found once.
	Vec3                          skullFromJoint = Vec3(0.0f, 0.02f, 0.08f);
	bool                          bSkullFitted = false;
	// End of Code Modification - Strand Hair Skull Fit
	Vec3                          physicsScale = Vec3(1.0f); // Code Modification - Strand Hair Physics Tuning
	// Code Modification - Strand Hair Head Skinning: Hair on a joint of a character is bound to the skin under its roots
	// by default, so scalp, neck and jaw hair bend with the skin; "bone <joint>" keeps the rigid joint attachment.
	bool                          bBoneOnly = false;
	bool                          bHeadSkinTried = false; // Binding is tried once, when the head skin can be read
	// End of Code Modification - Strand Hair Head Skinning
	// Code Modification - Strand Hair Character Definition: Declared by the entity's .cdf, and which reading of that file.
	bool                          bFromCharacterDefinition = false;
	string                        definitionPath;
	uint32                        definitionVersion = 0;
	// End of Code Modification - Strand Hair Character Definition
};

struct SScene
{
	CryCriticalSection     lock;
	std::vector<SInstance> instances;
	uint32                 nextId = 1;
	int                    motion = 0;
	float                  motionStart = 0.0f;
	float                  frameTime = 0.0f;
	Vec3                   gust = Vec3(ZERO);
};

SScene& GetScene()
{
	static SScene scene;
	return scene;
}

bool ReadExact(ICryPak* pPak, FILE* pFile, void* pData, size_t bytes)
{
	return bytes == 0 || pPak->FReadRaw(pData, 1, bytes, pFile) == bytes;
}

// Test motions, as an offset from the pose the motion started at (x right, y forward, z up, like the entity).
// The hair simulation reads the motion of the root, so each one is a typical hard case for it: acceleration and a
// sudden stop, a fast turn, the weightless top of a jump.
Matrix34 GetTestMotionOffset(int motion, float time)
{
	switch (motion)
	{
	case 1:
		{
			// Sideways, so it stays in view: 0.5 s accelerating to walking speed, 0.5 s walking, sudden stop, 2 s
			// standing, then the same back to the start. About 1 m each way.
			const float speed = 1.4f;
			const float accelerating = 0.5f, walking = 0.5f, standing = 2.0f;
			const float leg = 0.5f * speed * accelerating + speed * walking;
			const float t = fmodf(time, 2.0f * (accelerating + walking + standing));
			const float tLeg = fmodf(t, accelerating + walking + standing);
			float distance;
			if (tLeg < accelerating)
				distance = 0.5f * speed / accelerating * tLeg * tLeg;
			else if (tLeg < accelerating + walking)
				distance = 0.5f * speed * accelerating + speed * (tLeg - accelerating);
			else
				distance = leg;
			const bool bReturning = t >= accelerating + walking + standing;
			return Matrix34::CreateTranslationMat(Vec3(bReturning ? leg - distance : distance, 0.0f, 0.0f));
		}
	case 2:
		{
			// Quick turns to about 70 degrees each side with short holds, like looking around.
			const float s = sinf(time * gf_PI2 / 2.5f);
			const float yaw = DEG2RAD(70.0f) * crymath::clamp(s * 2.0f, -1.0f, 1.0f);
			return Matrix34(Matrix33::CreateRotationZ(yaw));
		}
	case 3:
		{
			// Jump of ~0.6 m every 2 s.
			const float t = fmodf(time, 2.0f);
			const float height = max(0.0f, 3.5f * t - 0.5f * 9.81f * t * t);
			return Matrix34::CreateTranslationMat(Vec3(0.0f, 0.0f, height));
		}
	default:
		// 4 (wind gusts) only moves the strands, through the simulation; the head stays where it is.
		return Matrix34(IDENTITY);
	}
}

// Wind gusts of test motion 4: a steady 2 m/s breeze across the head with gusts up to 9 m/s every 3 s.
Vec3 GetTestGust(int motion, float time, const Matrix34& headTM)
{
	if (motion != 4)
		return Vec3(ZERO);
	const float pulse = max(0.0f, sinf(time * gf_PI2 / 3.0f));
	const float speed = 2.0f + 7.0f * pulse * pulse;
	return headTM.TransformVector(Vec3(1.0f, -0.4f, 0.0f)).GetNormalizedSafe(Vec3(1.0f, 0.0f, 0.0f)) * speed;
}

// Where the hair sits on a character's head, relative to the head joint at the character's default pose: the hair
// assets have their origin at the centre of the skull, which on the human skeleton is above and in front of the joint.
// The hair then follows the joint's motion from that default pose.
// Code Modification - Strand Hair Skull Fit: The offset is fitted to the head mesh (FitSkullCentre); this estimate is
// only used when the character has no skin weighted to the joint.
bool GetJointAttachment(IEntity* pEntity, const char* szJoint, const Vec3& skullFromJoint, Matrix34& worldTM)
// End of Code Modification - Strand Hair Skull Fit
{
	ICharacterInstance* pCharacter = pEntity ? pEntity->GetCharacter(0) : nullptr;
	if (!pCharacter)
		return false;
	const int32 jointId = pCharacter->GetIDefaultSkeleton().GetJointIDByName(szJoint);
	if (jointId < 0)
		return false;
	const QuatT& current = pCharacter->GetISkeletonPose()->GetAbsJointByID(jointId);
	const QuatT& rest = pCharacter->GetIDefaultSkeleton().GetDefaultAbsJointByID(jointId);
	// Character space: the skull centre at the default pose, then moved by the joint from its default pose.
	const QuatT hairAtRest(Quat(IDENTITY), rest.t + skullFromJoint); // Code Modification - Strand Hair Skull Fit
	const QuatT hair = current * rest.GetInverted() * hairAtRest;
	Matrix34 entityTM = pEntity->GetWorldTM();
	entityTM.OrthonormalizeFast();
	worldTM = entityTM * Matrix34(hair);
	return true;
}

// The body under hair attached to a character joint, as capsules between joints of the human skeleton; joints the
// skeleton does not have are skipped.
void CollectJointCapsules(IEntity* pEntity, const Matrix34& hairTM, float headRadius, SCapsule* pCapsules, int& count)
{
	// Code Modification - Strand Hair Skin Binding: Skin-bound hair has no skull sphere (headRadius 0).
	if (headRadius > 0.0f)
		pCapsules[count++] = SCapsule { hairTM.GetTranslation(), hairTM.GetTranslation(), headRadius };
	// End of Code Modification - Strand Hair Skin Binding
	ICharacterInstance* pCharacter = pEntity->GetCharacter(0);
	IDefaultSkeleton& skeleton = pCharacter->GetIDefaultSkeleton();
	const ISkeletonPose& pose = *pCharacter->GetISkeletonPose();
	Matrix34 entityTM = pEntity->GetWorldTM();
	entityTM.OrthonormalizeFast();
	const struct { const char* a; const char* b; float radius; } bones[] =
	{
		{ "Bip01 Neck",       "Bip01 Head",       0.055f },
		{ "Bip01 Spine1",     "Bip01 Spine3",     0.14f  },
		{ "Bip01 L UpperArm", "Bip01 R UpperArm", 0.07f  },
		{ "Bip01 L UpperArm", "Bip01 L Forearm",  0.06f  },
		{ "Bip01 R UpperArm", "Bip01 R Forearm",  0.06f  },
	};
	for (const auto& bone : bones)
	{
		const int32 a = skeleton.GetJointIDByName(bone.a), b = skeleton.GetJointIDByName(bone.b);
		if (a < 0 || b < 0 || count >= kMaxCapsules)
			continue;
		pCapsules[count++] = SCapsule { entityTM * pose.GetAbsJointByID(a).t, entityTM * pose.GetAbsJointByID(b).t, bone.radius };
	}
}

// The body the hair rests on, as capsules: the attached entity and its children, each by the longest axis of its
// bounds and the mean of the two others as radius (a sphere when all three are equal).
void CollectCapsules(IEntity* pEntity, SCapsule* pCapsules, int& count)
{
	if (!pEntity || count >= kMaxCapsules)
		return;
	AABB bounds;
	pEntity->GetLocalBounds(bounds);
	if (!bounds.IsReset() && !bounds.IsEmpty())
	{
		const Vec3 halfSize = bounds.GetSize() * 0.5f;
		const int axis = halfSize.x >= halfSize.y && halfSize.x >= halfSize.z ? 0 : (halfSize.y >= halfSize.z ? 1 : 2);
		const float radius = 0.5f * (halfSize[(axis + 1) % 3] + halfSize[(axis + 2) % 3]);
		Vec3 direction(ZERO);
		direction[axis] = max(halfSize[axis] - radius, 0.0f);
		const Matrix34& worldTM = pEntity->GetWorldTM();
		const Vec3 centre = bounds.GetCenter();
		SCapsule& capsule = pCapsules[count++];
		capsule.a = worldTM * (centre - direction);
		capsule.b = worldTM * (centre + direction);
		capsule.radius = radius * worldTM.GetColumn0().GetLength();
	}
	for (int i = 0; i < pEntity->GetChildCount() && count < kMaxCapsules; ++i)
		CollectCapsules(pEntity->GetChild(i), pCapsules, count);
}

// Code Modification - Strand Hair Skin Binding: Bind-pose vertices of the character's skins (character space) with
// their skeleton joints and weights, read like the reflection BVH reads them (CAttachmentSKIN::GetBindSkinningSource).
struct SSkinVertex
{
	Vec3   position;
	uint16 joints[4];
	uint8  weights[4];
};

bool GatherSkinVertices(ICharacterInstance* pCharacter, std::vector<SSkinVertex>& vertices)
{
	vertices.clear();
	IAttachmentManager* pManager = pCharacter ? pCharacter->GetIAttachmentManager() : nullptr;
	if (!pManager)
		return false;
	const uint32 jointCount = pCharacter->GetIDefaultSkeleton().GetJointCount();
	DynArray<uint16> jointRemap;
	for (int32 a = 0; a < pManager->GetAttachmentCount(); ++a)
	{
		IAttachment* pAttachment = pManager->GetInterfaceByIndex(a);
		IAttachmentSkin* pSkin = pAttachment && pAttachment->GetType() == CA_SKIN ? pAttachment->GetIAttachmentSkin() : nullptr;
		if (!pSkin || pAttachment->IsAttachmentHidden())
			continue;
		Vec3 meshOffset(ZERO);
		bool bLinearSkinning = false;
		IRenderMesh* pMesh = pSkin->GetBindSkinningSource(0, jointRemap, meshOffset, bLinearSkinning);
		if (!pMesh)
			continue;
		pMesh->LockForThreadAccess();
		int32 positionStride = 0, skinStride = 0;
		const uint8* pPositions = pMesh->GetPosPtr(positionStride, FSL_READ);
		const uint8* pSkinning = pMesh->GetHWSkinPtr(skinStride, FSL_READ);
		if (pPositions && pSkinning && skinStride >= int32(sizeof(SVF_W4B_I4S)))
		{
			const int32 count = pMesh->GetVerticesCount();
			vertices.reserve(vertices.size() + count);
			for (int32 v = 0; v < count; ++v)
			{
				SVF_W4B_I4S source;
				memcpy(&source, pSkinning + size_t(v) * skinStride, sizeof(source));
				SSkinVertex vertex;
				vertex.position = *reinterpret_cast<const Vec3*>(pPositions + size_t(v) * positionStride) + meshOffset;
				for (int k = 0; k < 4; ++k)
				{
					const uint16 joint = source.indices[k] < jointRemap.size() ? jointRemap[source.indices[k]] : 0;
					vertex.joints[k] = joint < jointCount ? joint : 0;
					vertex.weights[k] = source.weights.bcolor[k];
				}
				vertices.push_back(vertex);
			}
		}
		if (pSkinning)
			pMesh->UnlockStream(VSF_HWSKIN_INFO);
		if (pPositions)
			pMesh->UnlockStream(VSF_GENERAL);
		pMesh->UnLockForThreadAccess();
	}
	return !vertices.empty();
}

// Every strand takes the joints and weights of the skin vertex nearest its root (character space, default pose: the
// asset is authored on the character at its default pose). A grid of 2 cm cells keeps the search local.
// Code Modification - Strand Hair Head Skinning: rootOffset places a groom authored around its own origin (a head groom
// around the skull centre) on the character at its default pose.
std::shared_ptr<const std::vector<SGpuSkinBinding>> BindToSkin(const SAsset& asset, const std::vector<SSkinVertex>& vertices, const Vec3& rootOffset = Vec3(ZERO))
// End of Code Modification - Strand Hair Head Skinning
{
	const float cell = 0.02f;
	auto cellKey = [cell](const Vec3& p, int dx, int dy, int dz)
	{
		const int64 x = int64(floorf(p.x / cell)) + dx, y = int64(floorf(p.y / cell)) + dy, z = int64(floorf(p.z / cell)) + dz;
		return ((x & 0x1FFFFF) << 42) | ((y & 0x1FFFFF) << 21) | (z & 0x1FFFFF);
	};
	std::unordered_map<int64, std::vector<uint32>> grid;
	for (uint32 v = 0; v < uint32(vertices.size()); ++v)
		grid[cellKey(vertices[v].position, 0, 0, 0)].push_back(v);

	std::shared_ptr<std::vector<SGpuSkinBinding>> pBindings = std::make_shared<std::vector<SGpuSkinBinding>>(asset.points.size());
	uint32 unbound = 0;
	for (const SStrand& strand : asset.strands)
	{
		const Vec3 root = asset.points[strand.firstPoint].position + rootOffset; // Code Modification - Strand Hair Head Skinning
		uint32 nearest = ~0u;
		float nearestDistanceSq = FLT_MAX;
		// Rings of cells outwards, up to 10 cm; a ring is enough once the best match is closer than its inner edge.
		for (int ring = 0; ring <= 5 && (nearest == ~0u || nearestDistanceSq > sqr((ring - 1) * cell)); ++ring)
		{
			for (int dz = -ring; dz <= ring; ++dz)
				for (int dy = -ring; dy <= ring; ++dy)
					for (int dx = -ring; dx <= ring; ++dx)
					{
						if (max(max(abs(dx), abs(dy)), abs(dz)) != ring)
							continue;
						auto it = grid.find(cellKey(root, dx, dy, dz));
						if (it == grid.end())
							continue;
						for (uint32 v : it->second)
						{
							const float distanceSq = (vertices[v].position - root).GetLengthSquared();
							if (distanceSq < nearestDistanceSq)
							{
								nearestDistanceSq = distanceSq;
								nearest = v;
							}
						}
					}
		}
		SGpuSkinBinding binding = { 0, 0, 255, 0 }; // Unbound strands follow the root joint
		if (nearest != ~0u)
		{
			const SSkinVertex& vertex = vertices[nearest];
			binding.joints01 = uint32(vertex.joints[0]) | (uint32(vertex.joints[1]) << 16);
			binding.joints23 = uint32(vertex.joints[2]) | (uint32(vertex.joints[3]) << 16);
			binding.weights = uint32(vertex.weights[0]) | (uint32(vertex.weights[1]) << 8) | (uint32(vertex.weights[2]) << 16) | (uint32(vertex.weights[3]) << 24);
		}
		else
		{
			++unbound;
		}
		for (uint32 i = 0; i < strand.pointCount; ++i)
			(*pBindings)[strand.firstPoint + i] = binding;
	}
	if (unbound)
		CryLogAlways("Strand hair: %u of %u strands have no skin within 10 cm of their root", unbound, uint32(asset.strands.size()));
	return pBindings;
}

// The skinning palette: every joint's pose relative to its default pose, in character space.
// Code Modification - Strand Hair Head Skinning: With a groom offset, the palette is expressed around the groom's origin
// (offset^-1 * joint motion * offset), so the hair's world matrix is the entity's moved by that offset and the GPU skinning
// pass and the debug view stay unchanged.
void BuildSkinPalette(ICharacterInstance* pCharacter, std::vector<DualQuat>& palette, const Vec3& groomOffset = Vec3(ZERO))
{
	const IDefaultSkeleton& skeleton = pCharacter->GetIDefaultSkeleton();
	const ISkeletonPose& pose = *pCharacter->GetISkeletonPose();
	palette.resize(skeleton.GetJointCount());
	const QuatT offset(Quat(IDENTITY), groomOffset);
	const QuatT offsetInverse(Quat(IDENTITY), -groomOffset);
	for (uint32 joint = 0; joint < uint32(palette.size()); ++joint)
		palette[joint] = DualQuat(offsetInverse * pose.GetAbsJointByID(joint) * skeleton.GetDefaultAbsJointByID(joint).GetInverted() * offset);
}
// End of Code Modification - Strand Hair Head Skinning
// End of Code Modification - Strand Hair Skin Binding

// Code Modification - Strand Hair Skull Fit: The skull centre of a character from the skin weighted mostly to its head
// joint: the scalp sphere of the hair (asset head radius) is fitted into the top and back of that mesh's bounds, so
// faces, jaws and noses of different heads do not shift it. Returns the offset from the joint's default position.
// bSkinRead tells whether the skin could be read at all (it streams in after the character).
bool FitSkullCentre(ICharacterInstance* pCharacter, int32 headJoint, float headRadius, Vec3& skullFromJoint, bool& bSkinRead)
{
	std::vector<SSkinVertex> vertices;
	bSkinRead = headJoint < 0 || headRadius <= 0.0f;
	if (bSkinRead || !GatherSkinVertices(pCharacter, vertices))
		return false;
	bSkinRead = true;
	AABB headBounds(AABB::RESET);
	for (const SSkinVertex& vertex : vertices)
	{
		for (int k = 0; k < 4; ++k)
		{
			if (vertex.joints[k] == headJoint && vertex.weights[k] >= 128)
				headBounds.Add(vertex.position);
		}
	}
	if (headBounds.IsReset() || headBounds.GetSize().z < headRadius)
		return false;
	// Characters face +y: the back of the head is its lowest y.
	const Vec3 size = headBounds.GetSize();
	const Vec3 centre(headBounds.GetCenter().x,
	                  headBounds.min.y + min(headRadius, 0.5f * size.y),
	                  headBounds.max.z - min(headRadius, 0.5f * size.z));
	skullFromJoint = centre - pCharacter->GetIDefaultSkeleton().GetDefaultAbsJointByID(headJoint).t;
	return true;
}
// End of Code Modification - Strand Hair Skull Fit

void CmdSpawn(IConsoleCmdArgs* pArgs)
{
	if (pArgs->GetArgCount() < 2)
	{
		CryLogAlways("Usage: r_HairStrands_Spawn <file.cryhair> [entity name] [[bone] joint name]"); // Code Modification - Strand Hair Head Skinning
		return;
	}

	std::shared_ptr<SAsset> pAsset = std::make_shared<SAsset>();
	string error;
	if (!LoadAsset(pArgs->GetArg(1), *pAsset, error))
	{
		CryLogAlways("r_HairStrands_Spawn: cannot load %s: %s", pArgs->GetArg(1), error.c_str());
		return;
	}

	SInstance instance;
	instance.pAsset = pAsset;
	if (pArgs->GetArgCount() >= 3)
	{
		instance.entityName = pArgs->GetArg(2);
		// Code Modification - Strand Hair Head Skinning: "bone" before the joint keeps the rigid joint attachment.
		int firstJointArg = 3;
		if (pArgs->GetArgCount() >= 5 && stricmp(pArgs->GetArg(3), "bone") == 0)
		{
			instance.bBoneOnly = true;
			firstJointArg = 4;
		}
		// Joint names often have spaces ("Bip01 Head"): the rest of the line is the joint.
		for (int i = firstJointArg; i < pArgs->GetArgCount(); ++i)
			instance.jointName += (i > firstJointArg ? " " : "") + string(pArgs->GetArg(i));
		// End of Code Modification - Strand Hair Head Skinning
		instance.spawnTM.SetIdentity();
	}
	else
	{
		// In front of the camera, facing it, so a test sees the hair without moving anything.
		const CCamera& camera = gEnv->pSystem->GetViewCamera();
		Vec3 forward = camera.GetViewdir();
		forward.z = 0.0f;
		forward = forward.GetLengthSquared() > 0.0001f ? forward.GetNormalized() : Vec3(0.0f, 1.0f, 0.0f);
		const Matrix33 facing = Matrix33::CreateRotationVDir(-forward);
		instance.spawnTM = Matrix34(facing, camera.GetPosition() + forward * 0.8f);
	}
	instance.worldTM = instance.spawnTM;

	SScene& scene = GetScene();
	AUTO_LOCK(scene.lock);
	if (scene.instances.size() >= kMaxInstances)
	{
		CryLogAlways("r_HairStrands_Spawn: at most %d hair instances", kMaxInstances);
		return;
	}
	instance.id = scene.nextId++;
	scene.instances.push_back(instance);
	CryLogAlways("r_HairStrands_Spawn: %s, %u strands, %u points%s%s", pAsset->path.c_str(), uint32(pAsset->strands.size()),
	             uint32(pAsset->points.size()), instance.entityName.empty() ? "" : ", attached to ", instance.entityName.c_str());
}

// A part of the test bust: an engine primitive scaled to the given size (m), optionally attached to a parent.
IEntity* SpawnBustPart(const char* szName, const char* szModel, const Vec3& size, const Matrix34& localTM, IEntity* pParent)
{
	SEntitySpawnParams params;
	params.pClass = gEnv->pEntitySystem->GetClassRegistry()->GetDefaultClass();
	params.sName = szName;
	params.nFlags = ENTITY_FLAG_CLIENT_ONLY | ENTITY_FLAG_NO_SAVE;
	IEntity* pEntity = gEnv->pEntitySystem->SpawnEntity(params);
	if (!pEntity)
		return nullptr;
	pEntity->LoadGeometry(0, szModel);
	AABB bounds;
	pEntity->GetLocalBounds(bounds);
	const Vec3 extent = bounds.GetSize();
	const Vec3 scale(extent.x > 0.0f ? size.x / extent.x : 1.0f, extent.y > 0.0f ? size.y / extent.y : 1.0f, extent.z > 0.0f ? size.z / extent.z : 1.0f);
	// Centre the primitive on its pivot, so the size and position above describe the visible shape.
	const Vec3 centreOffset = -bounds.GetCenter().CompMul(scale);
	pEntity->SetSlotLocalTM(0, Matrix34::CreateScale(scale, centreOffset));
	if (pParent)
	{
		pParent->AttachChild(pEntity);
		pEntity->SetLocalTM(localTM);
	}
	else
	{
		pEntity->SetWorldTM(localTM);
	}
	return pEntity;
}

// Test bust for the generated hair (head radius 9.5 cm at the origin of the hair, shoulders and upper arms below it),
// spawned in front of the camera, facing it. It lives only in memory and is never saved with the level.
void CmdSpawnBust(IConsoleCmdArgs* pArgs)
{
	if (!gEnv->pEntitySystem)
		return;
	for (const char* szPart : { "HairBust", "HairBustNeck", "HairBustTorso", "HairBustArmL", "HairBustArmR" })
	{
		if (IEntity* pOld = gEnv->pEntitySystem->FindEntityByName(szPart))
			gEnv->pEntitySystem->RemoveEntity(pOld->GetId(), true);
	}

	const CCamera& camera = gEnv->pSystem->GetViewCamera();
	Vec3 forward = camera.GetViewdir();
	forward.z = 0.0f;
	forward = forward.GetLengthSquared() > 0.0001f ? forward.GetNormalized() : Vec3(0.0f, 1.0f, 0.0f);
	const float distance = pArgs->GetArgCount() >= 2 ? (float)atof(pArgs->GetArg(1)) : 0.8f;
	const Matrix34 headTM(Matrix33::CreateRotationVDir(-forward), camera.GetPosition() + forward * distance);

	IEntity* pHead = SpawnBustPart("HairBust", "objects/default/primitive_sphere.cgf", Vec3(0.19f), headTM, nullptr);
	if (!pHead)
		return;
	SpawnBustPart("HairBustNeck", "objects/default/primitive_cylinder.cgf", Vec3(0.09f, 0.09f, 0.12f), Matrix34::CreateTranslationMat(Vec3(0.0f, 0.0f, -0.13f)), pHead);
	SpawnBustPart("HairBustTorso", "objects/default/primitive_cylinder.cgf", Vec3(0.34f, 0.22f, 0.40f), Matrix34::CreateTranslationMat(Vec3(0.0f, 0.0f, -0.40f)), pHead);
	for (float side : { -1.0f, 1.0f })
	{
		// Upper arms along the fur capsules of the generator: from the shoulder (±0.06, 0, -0.17) to (±0.30, 0, -0.40).
		const Vec3 a(0.06f * side, 0.0f, -0.17f), b(0.30f * side, 0.0f, -0.40f);
		const Matrix33 rotation = Matrix33::CreateRotationV0V1(Vec3(0.0f, 0.0f, 1.0f), (b - a).GetNormalized());
		SpawnBustPart(side < 0.0f ? "HairBustArmL" : "HairBustArmR", "objects/default/primitive_cylinder.cgf", Vec3(0.10f, 0.10f, (b - a).GetLength()),
		              Matrix34(rotation, 0.5f * (a + b)), pHead);
	}
	CryLogAlways("r_HairStrands_SpawnBust: HairBust spawned %.2f m in front of the camera", distance);
}

// Test character 'HairCharacter' in front of the camera, facing it, playing a looped animation; in memory only.
void CmdSpawnCharacter(IConsoleCmdArgs* pArgs)
{
	if (!gEnv->pEntitySystem || pArgs->GetArgCount() < 3)
	{
		CryLogAlways("Usage: r_HairStrands_SpawnCharacter <file.cdf> <animation> [distance m] [right m] [name]"); // Code Modification - Strand Hair Test Commands
		return;
	}
	// Code Modification - Strand Hair Test Commands: Several test characters side by side, each by its own name.
	const char* const name = pArgs->GetArgCount() >= 6 ? pArgs->GetArg(5) : "HairCharacter";
	const float right = pArgs->GetArgCount() >= 5 ? (float)atof(pArgs->GetArg(4)) : 0.0f;
	if (IEntity* pOld = gEnv->pEntitySystem->FindEntityByName(name))
		gEnv->pEntitySystem->RemoveEntity(pOld->GetId(), true);
	// End of Code Modification - Strand Hair Test Commands

	const CCamera& camera = gEnv->pSystem->GetViewCamera();
	Vec3 forward = camera.GetViewdir();
	forward.z = 0.0f;
	forward = forward.GetLengthSquared() > 0.0001f ? forward.GetNormalized() : Vec3(0.0f, 1.0f, 0.0f);
	const float distance = pArgs->GetArgCount() >= 4 ? (float)atof(pArgs->GetArg(3)) : 1.5f;
	// Feet one eye height below the camera, so the head is in view whatever the floor is made of.
	const Vec3 position = camera.GetPosition() + forward * distance - Vec3(0.0f, 0.0f, 1.65f) + Vec3(forward.y, -forward.x, 0.0f) * right; // Code Modification - Strand Hair Test Commands

	SEntitySpawnParams params;
	params.pClass = gEnv->pEntitySystem->GetClassRegistry()->GetDefaultClass();
	params.sName = name; // Code Modification - Strand Hair Test Commands
	params.nFlags = ENTITY_FLAG_CLIENT_ONLY | ENTITY_FLAG_NO_SAVE;
	IEntity* pEntity = gEnv->pEntitySystem->SpawnEntity(params);
	if (!pEntity)
		return;
	pEntity->SetWorldTM(Matrix34(Matrix33::CreateRotationVDir(-forward), position));
	pEntity->LoadCharacter(0, pArgs->GetArg(1));
	ICharacterInstance* pCharacter = pEntity->GetCharacter(0);
	if (!pCharacter)
	{
		CryLogAlways("r_HairStrands_SpawnCharacter: cannot load %s", pArgs->GetArg(1));
		return;
	}
	CryCharAnimationParams animation;
	animation.m_nFlags = CA_LOOP_ANIMATION;
	const bool bPlaying = pCharacter->GetISkeletonAnim()->StartAnimation(pArgs->GetArg(2), animation);
	CryLogAlways("r_HairStrands_SpawnCharacter: %s spawned %.2f m in front of the camera, animation %s%s", name, distance, // Code Modification - Strand Hair Test Commands
	             pArgs->GetArg(2), bPlaying ? "" : " not found");
}

// Code Modification - Strand Hair Test Commands: Whole function is new. Moves a test entity in one frame, along the
// camera's right and forward (flattened) and up, and turns it about the vertical: fast motion and teleport tests.
void CmdMove(IConsoleCmdArgs* pArgs)
{
	IEntity* pEntity = gEnv->pEntitySystem && pArgs->GetArgCount() >= 5 ? gEnv->pEntitySystem->FindEntityByName(pArgs->GetArg(1)) : nullptr;
	if (!pEntity)
	{
		CryLogAlways("Usage: r_HairStrands_Move <entity> <right m> <forward m> <up m> [turn degrees]");
		return;
	}
	const CCamera& camera = gEnv->pSystem->GetViewCamera();
	Vec3 forward = camera.GetViewdir();
	forward.z = 0.0f;
	forward = forward.GetLengthSquared() > 0.0001f ? forward.GetNormalized() : Vec3(0.0f, 1.0f, 0.0f);
	const Vec3 right(forward.y, -forward.x, 0.0f);
	const Vec3 offset = right * (float)atof(pArgs->GetArg(2)) + forward * (float)atof(pArgs->GetArg(3)) + Vec3(0.0f, 0.0f, (float)atof(pArgs->GetArg(4)));
	const float turn = pArgs->GetArgCount() >= 6 ? DEG2RAD((float)atof(pArgs->GetArg(5))) : 0.0f;
	Matrix34 world = pEntity->GetWorldTM();
	const Vec3 position = world.GetTranslation() + offset;
	world = Matrix34(Matrix33::CreateRotationZ(turn) * Matrix33(world), position);
	pEntity->SetWorldTM(world);
}
// End of Code Modification - Strand Hair Test Commands

// Code Modification - Strand Hair Local Lighting: Test point light 'HairTestLight' near the camera's view line, in
// memory only, to light the hair with a local light. Offset to the right of and above the line, at the distance given.
void CmdSpawnLight(IConsoleCmdArgs* pArgs)
{
	if (!gEnv->pEntitySystem)
		return;
	if (IEntity* pOld = gEnv->pEntitySystem->FindEntityByName("HairTestLight"))
		gEnv->pEntitySystem->RemoveEntity(pOld->GetId(), true);
	const float distance = pArgs->GetArgCount() >= 2 ? (float)atof(pArgs->GetArg(1)) : 0.6f;
	const float radius = pArgs->GetArgCount() >= 3 ? max((float)atof(pArgs->GetArg(2)), 0.1f) : 2.0f;
	const ColorF color = pArgs->GetArgCount() >= 6 ? ColorF((float)atof(pArgs->GetArg(3)), (float)atof(pArgs->GetArg(4)), (float)atof(pArgs->GetArg(5)), 1.0f)
	                                                : ColorF(4.0f, 1.2f, 0.3f, 1.0f);
	const CCamera& camera = gEnv->pSystem->GetViewCamera();
	const Matrix34& cameraTM = camera.GetMatrix();
	const Vec3 position = camera.GetPosition() + cameraTM.GetColumn1() * distance + cameraTM.GetColumn0() * 0.35f + cameraTM.GetColumn2() * 0.15f;

	SEntitySpawnParams params;
	params.pClass = gEnv->pEntitySystem->GetClassRegistry()->GetDefaultClass();
	params.sName = "HairTestLight";
	params.nFlags = ENTITY_FLAG_CLIENT_ONLY | ENTITY_FLAG_NO_SAVE;
	params.vPosition = position;
	IEntity* pEntity = gEnv->pEntitySystem->SpawnEntity(params);
	if (!pEntity)
		return;
	SRenderLight light;
	light.m_Flags = DLF_DEFERRED_LIGHT | DLF_POINT;
	light.m_fRadius = radius;
	light.SetLightColor(color);
	pEntity->LoadLight(-1, &light);
	CryLogAlways("r_HairStrands_SpawnLight: HairTestLight at %.2f m, radius %.2f m", distance, radius);
}
// End of Code Modification - Strand Hair Local Lighting

// Code Modification - Strand Hair Physics Tuning: Sets the physics of every spawned hair instance.
void CmdPhysics(IConsoleCmdArgs* pArgs)
{
	// Code Modification - Strand Hair Flowing Physics: Named presets, so the look can be picked without knowing the scales.
	Vec3 scale(1.0f);
	const char* preset = pArgs->GetArgCount() == 2 ? pArgs->GetArg(1) : "";
	if (stricmp(preset, "soft") == 0)
		scale = Vec3(0.5f, 1.3f, 1.2f);
	else if (stricmp(preset, "default") == 0)
		scale = Vec3(1.0f);
	else if (stricmp(preset, "stiff") == 0)
		scale = Vec3(2.0f, 0.8f, 1.0f);
	else if (pArgs->GetArgCount() >= 4)
		scale = Vec3(max((float)atof(pArgs->GetArg(1)), 0.0f), max((float)atof(pArgs->GetArg(2)), 0.0f), max((float)atof(pArgs->GetArg(3)), 0.0f));
	else
	{
		CryLogAlways("Usage: r_HairStrands_Physics <soft|default|stiff> or <stiffness> <drag> <friction> (scales, 1 = default)");
		return;
	}
	// End of Code Modification - Strand Hair Flowing Physics
	SScene& scene = GetScene();
	AUTO_LOCK(scene.lock);
	for (SInstance& instance : scene.instances)
		instance.physicsScale = scale;
	CryLogAlways("r_HairStrands_Physics: stiffness x%.2f, drag x%.2f, friction x%.2f on %u instances", scale.x, scale.y, scale.z, uint32(scene.instances.size()));
}
// End of Code Modification - Strand Hair Physics Tuning

void CmdClear(IConsoleCmdArgs* pArgs)
{
	{
		SScene& scene = GetScene();
		AUTO_LOCK(scene.lock);
		scene.instances.clear();
	}
	// The test bust and character go too, so a test can switch between them without one hiding the other.
	if (gEnv->pEntitySystem)
	{
		for (const char* szName : { "HairBustNeck", "HairBustTorso", "HairBustArmL", "HairBustArmR", "HairBust", "HairCharacter", "HairTestLight" }) // Code Modification - Strand Hair Local Lighting: and the test light
		{
			if (IEntity* pEntity = gEnv->pEntitySystem->FindEntityByName(szName))
				gEnv->pEntitySystem->RemoveEntity(pEntity->GetId(), true);
		}
		// Code Modification - Strand Hair Test Commands: The extra test characters, HairCharacter2 to HairCharacter8.
		for (int i = 2; i <= 8; ++i)
		{
			string name;
			name.Format("HairCharacter%d", i);
			if (IEntity* pEntity = gEnv->pEntitySystem->FindEntityByName(name.c_str()))
				gEnv->pEntitySystem->RemoveEntity(pEntity->GetId(), true);
		}
		// End of Code Modification - Strand Hair Test Commands
	}
}
}

// Code Modification - Strand Hair Skin Binding: Builds the asset from strands and points, from a file or generated.
bool BuildAsset(const std::vector<SFilePoint>& filePoints, SAsset& asset, string& error);
// End of Code Modification - Strand Hair Skin Binding

bool LoadAsset(const char* szPath, SAsset& asset, string& error)
{
	ICryPak* pPak = gEnv->pCryPak;
	FILE* pFile = pPak->FOpen(szPath, "rb");
	if (!pFile)
	{
		error = "file not found";
		return false;
	}

	bool bOk = false;
	do
	{
		SFileHeader header;
		if (!ReadExact(pPak, pFile, &header, sizeof(header)) || memcmp(header.magic, "CRHR", 4) != 0)
		{
			error = "not a .cryhair file";
			break;
		}
		if (header.version != kHairStrandsFileVersion)
		{
			error.Format("version %u, this build reads %u", header.version, kHairStrandsFileVersion);
			break;
		}
		if (header.strandCount == 0 || header.strandCount > kHairStrandsMaxStrands || header.pointCount > kHairStrandsMaxPoints)
		{
			error = "strand or point count out of range";
			break;
		}

		asset.strands.resize(header.strandCount);
		std::vector<SFilePoint> filePoints(header.pointCount);
		if (!ReadExact(pPak, pFile, asset.strands.data(), asset.strands.size() * sizeof(SStrand))
		    || !ReadExact(pPak, pFile, filePoints.data(), filePoints.size() * sizeof(SFilePoint)))
		{
			error = "file is truncated";
			break;
		}

		asset.path = szPath;
		asset.scalpCentre = Vec3(header.scalpCentre[0], header.scalpCentre[1], header.scalpCentre[2]);
		// Code Modification - Strand Hair Skin Binding: The rest is shared with hair generated in the engine.
		bOk = BuildAsset(filePoints, asset, error);
	}
	while (false);

	pPak->FClose(pFile);
	return bOk;
}

bool BuildAsset(const std::vector<SFilePoint>& filePoints, SAsset& asset, string& error)
{
	const SFileHeader header = { { 'C', 'R', 'H', 'R' }, kHairStrandsFileVersion, uint32(asset.strands.size()), uint32(filePoints.size()), { 0.0f, 0.0f, 0.0f }, 0 };
	bool bOk = false;
	do
	{
		// End of Code Modification - Strand Hair Skin Binding
		asset.points.resize(header.pointCount);
		asset.shades.resize(header.pointCount);
		asset.segments.clear();
		asset.segmentEnds.clear();
		asset.bounds.Reset();
		bool bStrandsValid = true;
		for (const SStrand& strand : asset.strands)
		{
			if (strand.pointCount < 2 || strand.firstPoint >= header.pointCount || strand.pointCount > header.pointCount - strand.firstPoint)
			{
				bStrandsValid = false;
				break;
			}

			// Position along the strand by length, so the tip fade and the root-to-tip gradient do not depend on how
			// densely the exporter sampled it.
			float totalLength = 0.0f;
			for (uint32 i = 1; i < strand.pointCount; ++i)
			{
				const SFilePoint& a = filePoints[strand.firstPoint + i - 1];
				const SFilePoint& b = filePoints[strand.firstPoint + i];
				totalLength += Vec3(b.position[0] - a.position[0], b.position[1] - a.position[1], b.position[2] - a.position[2]).GetLength();
			}
			float length = 0.0f;
			for (uint32 i = 0; i < strand.pointCount; ++i)
			{
				const uint32 index = strand.firstPoint + i;
				const SFilePoint& source = filePoints[index];
				const Vec3 position(source.position[0], source.position[1], source.position[2]);
				if (i > 0)
				{
					const SFilePoint& previous = filePoints[index - 1];
					length += (position - Vec3(previous.position[0], previous.position[1], previous.position[2])).GetLength();
				}
				asset.points[index].position = position;
				asset.points[index].radius = max(source.radius, 0.0f);
				asset.shades[index].color = Vec3(source.color[0], source.color[1], source.color[2]);
				asset.shades[index].along = totalLength > 0.0f ? length / totalLength : float(i) / float(strand.pointCount - 1);
				asset.bounds.Add(position);
			}
		}
		if (!bStrandsValid)
		{
			error = "a strand has fewer than 2 points or points outside the file";
			break;
		}

		// Segments in a shuffled strand order (fixed seed, so a file always draws the same strands at a given tier):
		// the quality tiers and the LOD draw the first strands of this order.
		std::vector<uint32> order(asset.strands.size());
		for (uint32 s = 0; s < uint32(order.size()); ++s)
			order[s] = s;
		uint32 seed = 0x9E3779B9u;
		for (uint32 s = uint32(order.size()) - 1; s > 0; --s)
		{
			seed = seed * 1664525u + 1013904223u;
			std::swap(order[s], order[(seed >> 8) % (s + 1)]);
		}
		asset.segmentEnds.reserve(order.size());
		for (uint32 s : order)
		{
			const SStrand& strand = asset.strands[s];
			for (uint32 i = 0; i + 1 < strand.pointCount; ++i)
				asset.segments.push_back((strand.firstPoint + i) | (i + 2 == strand.pointCount ? kLastSegmentBit : 0u));
			asset.segmentEnds.push_back(uint32(asset.segments.size()));
		}

		// Scalp radius: mean distance of the roots from the skull centre, the head sphere the hair collides with.
		float rootDistance = 0.0f;
		for (const SStrand& strand : asset.strands)
			rootDistance += (asset.points[strand.firstPoint].position - asset.scalpCentre).GetLength();
		asset.headRadius = rootDistance / float(asset.strands.size());

		// Guides: strands marked as guide, and followers whose guide is missing or is itself a follower.
		const uint32 strandCount = uint32(asset.strands.size());
		auto isGuide = [&asset, strandCount](const SStrand& strand)
		{
			return strand.guideStrand >= strandCount || asset.strands[strand.guideStrand].guideStrand < strandCount;
		};
		std::vector<uint32> guideOfStrand(strandCount, 0);
		asset.guides.clear();
		asset.guidePointCount = 0;
		for (uint32 s = 0; s < strandCount; ++s)
		{
			const SStrand& strand = asset.strands[s];
			if (!isGuide(strand))
				continue;
			guideOfStrand[s] = uint32(asset.guides.size());
			const uint32 simulated = min(strand.pointCount, kMaxGuidePoints);
			asset.guides.push_back(SGpuGuide { strand.firstPoint, simulated, asset.guidePointCount, 0 });
			asset.guidePointCount += simulated;
		}
		asset.pointGuides.resize(header.pointCount);
		for (uint32 s = 0; s < strandCount; ++s)
		{
			const SStrand& strand = asset.strands[s];
			const bool bGuide = isGuide(strand);
			const uint32 guide = bGuide ? guideOfStrand[s] : guideOfStrand[strand.guideStrand];
			const float lastGuidePoint = float(asset.guides[guide].pointCount - 1);
			for (uint32 i = 0; i < strand.pointCount; ++i)
			{
				const uint32 index = strand.firstPoint + i;
				// A guide follows itself point by point; a follower samples its guide at the same fraction of length.
				const float coordinate = bGuide ? min(float(i), lastGuidePoint) : asset.shades[index].along * lastGuidePoint;
				asset.pointGuides[index] = SGpuPointGuide { guide, coordinate };
			}
		}
		// Code Modification - Strand Hair Flowing Physics: The three guides with the nearest roots, weighted by inverse
		// distance. A guide keeps only itself, so the simulated strands stay exactly where they were simulated.
		{
			std::vector<Vec3> guideRoots(asset.guides.size());
			for (size_t g = 0; g < asset.guides.size(); ++g)
				guideRoots[g] = asset.points[asset.guides[g].firstPoint].position;
			const uint32 fullWeight = 255u << 24;
			asset.guideBlends.resize(strandCount);
			for (uint32 s = 0; s < strandCount; ++s)
			{
				const SStrand& strand = asset.strands[s];
				SGuideBlend& blend = asset.guideBlends[s];
				if (isGuide(strand) || asset.guides.size() < 3)
				{
					const uint32 guide = isGuide(strand) ? guideOfStrand[s] : guideOfStrand[strand.guideStrand];
					blend = SGuideBlend { { guide | fullWeight, guide, guide } };
					continue;
				}
				const Vec3 root = asset.points[strand.firstPoint].position;
				uint32 nearest[3] = { 0, 0, 0 };
				float distance[3] = { FLT_MAX, FLT_MAX, FLT_MAX };
				for (uint32 g = 0; g < uint32(guideRoots.size()); ++g)
				{
					const float d = (guideRoots[g] - root).GetLengthSquared();
					if (d >= distance[2])
						continue;
					int k = 2;
					for (; k > 0 && d < distance[k - 1]; --k)
					{
						distance[k] = distance[k - 1];
						nearest[k] = nearest[k - 1];
					}
					distance[k] = d;
					nearest[k] = g;
				}
				// A few mm keep a strand next to a guide root from ignoring the others completely.
				float weight[3];
				float sum = 0.0f;
				for (int k = 0; k < 3; ++k)
				{
					weight[k] = 1.0f / (sqrtf(distance[k]) + 0.003f);
					sum += weight[k];
				}
				const uint32 w0 = uint32(weight[0] / sum * 255.0f + 0.5f);
				const uint32 w1 = min(uint32(weight[1] / sum * 255.0f + 0.5f), 255u - w0);
				const uint32 w2 = 255u - w0 - w1;
				blend = SGuideBlend { { nearest[0] | (w0 << 24), nearest[1] | (w1 << 24), nearest[2] | (w2 << 24) } };
			}
		}
		// End of Code Modification - Strand Hair Flowing Physics
		bOk = true;
	}
	while (false);
	return bOk;
}

// Code Modification - Strand Hair Skin Binding: Test fur grown from the skin of a character around one joint, bound to
// that skin: every strand starts on a body vertex and points away from the joint, drooping a little at the tip.
static void CmdSpawnFur(IConsoleCmdArgs* pArgs)
{
	if (pArgs->GetArgCount() < 3 || !gEnv->pEntitySystem)
	{
		CryLogAlways("Usage: r_HairStrands_SpawnFur <entity name> <joint name> [min weight 0..1] [length m] [strands]"); // Code Modification - Strand Hair Fur Roots
		return;
	}
	IEntity* pEntity = gEnv->pEntitySystem->FindEntityByName(pArgs->GetArg(1));
	ICharacterInstance* pCharacter = pEntity ? pEntity->GetCharacter(0) : nullptr;
	// The joint name is the third argument; "Bip01 L UpperArm" is given with underscores for spaces.
	string jointName = pArgs->GetArg(2);
	jointName.replace('_', ' ');
	const int32 joint = pCharacter ? pCharacter->GetIDefaultSkeleton().GetJointIDByName(jointName.c_str()) : -1;
	std::vector<SSkinVertex> vertices;
	if (joint < 0 || !GatherSkinVertices(pCharacter, vertices))
	{
		CryLogAlways("r_HairStrands_SpawnFur: no character skin or joint '%s' on '%s'", jointName.c_str(), pArgs->GetArg(1));
		return;
	}
	const float minWeight = pArgs->GetArgCount() >= 4 ? crymath::clamp((float)atof(pArgs->GetArg(3)), 0.01f, 1.0f) : 0.5f; // Code Modification - Strand Hair Fur Roots
	const float length = pArgs->GetArgCount() >= 5 ? max((float)atof(pArgs->GetArg(4)), 0.005f) : 0.05f;
	const uint32 strandCount = pArgs->GetArgCount() >= 6 ? crymath::clamp(uint32(atoi(pArgs->GetArg(5))), 1u, 200000u) : 6000u;

	// Code Modification - Strand Hair Fur Roots: The roots are the skin the joint moves (its weight at least minWeight),
	// not the skin near the joint's default position: on a T-pose character that also caught torso vertices.
	const Vec3 jointPosition = pCharacter->GetIDefaultSkeleton().GetDefaultAbsJointByID(joint).t;
	std::vector<uint32> roots;
	Vec3 rootsCentre(ZERO);
	const uint32 minWeightByte = uint32(ceilf(minWeight * 255.0f));
	for (uint32 v = 0; v < uint32(vertices.size()); ++v)
	{
		uint32 weight = 0;
		for (int k = 0; k < 4; ++k)
			weight += vertices[v].joints[k] == uint16(joint) ? vertices[v].weights[k] : 0;
		if (weight >= minWeightByte)
		{
			roots.push_back(v);
			rootsCentre += vertices[v].position;
		}
	}
	if (roots.empty())
	{
		CryLogAlways("r_HairStrands_SpawnFur: no skin weighted at least %.2f to '%s'", minWeight, jointName.c_str());
		return;
	}
	rootsCentre /= float(roots.size());
	// The fur grows away from the bone: the line from the joint through the middle of its skin.
	const Vec3 boneAxis = (rootsCentre - jointPosition).GetNormalizedSafe(Vec3(0.0f, 0.0f, 1.0f));
	const Vec3 centre = rootsCentre;
	// End of Code Modification - Strand Hair Fur Roots

	const uint32 pointsPerStrand = 6;
	std::shared_ptr<SAsset> pAsset = std::make_shared<SAsset>();
	pAsset->path.Format("fur:%s/%s", pArgs->GetArg(1), jointName.c_str());
	pAsset->scalpCentre = centre;
	pAsset->strands.resize(strandCount);
	std::vector<SFilePoint> points(strandCount * pointsPerStrand);
	uint32 seed = 0x2545F491u;
	auto random = [&seed]() { seed = seed * 1664525u + 1013904223u; return float(seed >> 8) / float(1u << 24); };
	for (uint32 s = 0; s < strandCount; ++s)
	{
		const SSkinVertex& vertex = vertices[roots[uint32(random() * float(roots.size())) % roots.size()]];
		// Spread inside the triangle fan around the vertex, so fur denser than the mesh does not grow in clumps.
		const Vec3 jitter = Vec3(random() - 0.5f, random() - 0.5f, random() - 0.5f) * 0.01f;
		const Vec3 root = vertex.position + jitter;
		// Code Modification - Strand Hair Fur Roots
		const Vec3 fromJoint = root - jointPosition;
		const Vec3 outward = (fromJoint - boneAxis * (fromJoint | boneAxis)).GetNormalizedSafe(Vec3(0.0f, 0.0f, 1.0f));
		// End of Code Modification - Strand Hair Fur Roots
		const float strandLength = length * (0.7f + 0.6f * random());
		const Vec3 colorRoot(0.09f, 0.06f, 0.04f), colorTip(0.35f, 0.26f, 0.17f);
		pAsset->strands[s] = SStrand { s * pointsPerStrand, pointsPerStrand, 0xFFFFFFFFu, 0 };
		for (uint32 i = 0; i < pointsPerStrand; ++i)
		{
			const float t = float(i) / float(pointsPerStrand - 1);
			const Vec3 p = root + outward * (strandLength * t) + Vec3(0.0f, 0.0f, -0.35f * strandLength * t * t);
			const Vec3 color = Vec3::CreateLerp(colorRoot, colorTip, t);
			SFilePoint& point = points[s * pointsPerStrand + i];
			point.position[0] = p.x; point.position[1] = p.y; point.position[2] = p.z;
			point.radius = 0.00025f * (1.0f - 0.8f * t);
			point.color[0] = color.x; point.color[1] = color.y; point.color[2] = color.z;
			point.reserved = 0.0f;
		}
	}
	string error;
	if (!BuildAsset(points, *pAsset, error))
	{
		CryLogAlways("r_HairStrands_SpawnFur: %s", error.c_str());
		return;
	}

	SInstance instance;
	instance.pAsset = pAsset;
	instance.entityName = pArgs->GetArg(1);
	instance.jointName = "skin";
	instance.spawnTM.SetIdentity();
	instance.worldTM = pEntity->GetWorldTM();
	SScene& scene = GetScene();
	AUTO_LOCK(scene.lock);
	if (scene.instances.size() >= kMaxInstances)
		return;
	instance.id = scene.nextId++;
	scene.instances.push_back(instance);
	CryLogAlways("r_HairStrands_SpawnFur: %u strands on %u skin vertices around '%s' of '%s'", strandCount, uint32(roots.size()),
	             jointName.c_str(), pArgs->GetArg(1));
}
// End of Code Modification - Strand Hair Skin Binding

void RegisterCommands()
{
	REGISTER_COMMAND("r_HairStrands_Spawn", &CmdSpawn, VF_NULL,
	                 "Spawns strand hair from a .cryhair file (test, not saved).\n"
	                 // Code Modification - Strand Hair Head Skinning
	                 "Usage: r_HairStrands_Spawn <file.cryhair> [entity name] [[bone] joint name]\n"
	                 "Without an entity it is placed in front of the camera. With a\n"
	                 "joint it sits on that joint of the entity's character and every\n"
	                 "root follows the skin under it; 'bone' before the joint keeps\n"
	                 "it rigid on the joint (helmets, characters without skin). The\n"
	                 "joint name 'skin' binds a groom made on the body to its skin.");
	                 // End of Code Modification - Strand Hair Head Skinning
	// Code Modification - Strand Hair Local Lighting
	REGISTER_COMMAND("r_HairStrands_SpawnLight", &CmdSpawnLight, VF_NULL,
	                 "Spawns the test point light 'HairTestLight' in front of the\n"
	                 "camera, a little right and up, in memory only.\n"
	                 "Usage: r_HairStrands_SpawnLight [distance m] [radius m] [r g b]");
	// End of Code Modification - Strand Hair Local Lighting
	// Code Modification - Strand Hair Physics Tuning
	REGISTER_COMMAND("r_HairStrands_Physics", &CmdPhysics, VF_NULL,
	                 "Sets the hair physics of every spawned hair instance, as scales of\n"
	                 "the defaults (1): shape stiffness, air drag, friction between strands.\n"
	                 "Usage: r_HairStrands_Physics <stiffness> <drag> <friction>\n"
	                 "   or: r_HairStrands_Physics <soft|default|stiff>"); // Code Modification - Strand Hair Flowing Physics
	// End of Code Modification - Strand Hair Physics Tuning
	// Code Modification - Strand Hair Skin Binding
	REGISTER_COMMAND("r_HairStrands_SpawnFur", &CmdSpawnFur, VF_NULL,
	                 "Grows test fur on the skin a joint moves (weight at least\n"
	                 "min weight, default 0.5), bound to the skin (not saved).\n"
	                 "Use _ for spaces in the joint name.\n"
	                 "Usage: r_HairStrands_SpawnFur <entity> <joint> [min weight 0..1] [length m] [strands]"); // Code Modification - Strand Hair Fur Roots
	// End of Code Modification - Strand Hair Skin Binding
	REGISTER_COMMAND("r_HairStrands_SpawnBust", &CmdSpawnBust, VF_NULL,
	                 "Spawns the test bust 'HairBust' (head, neck, torso, upper arms) in front of\n"
	                 "the camera, in memory only, for the generated test hair.\n"
	                 "Usage: r_HairStrands_SpawnBust [distance m]");
	// Code Modification - Strand Hair Test Commands
	REGISTER_COMMAND("r_HairStrands_Move", &CmdMove, VF_NULL,
	                 "Moves a test entity in one frame along the camera's right and\n"
	                 "forward and up, and turns it about the vertical (degrees).\n"
	                 "Usage: r_HairStrands_Move <entity> <right m> <forward m> <up m> [turn degrees]");
	// End of Code Modification - Strand Hair Test Commands
	REGISTER_COMMAND("r_HairStrands_SpawnCharacter", &CmdSpawnCharacter, VF_NULL,
	                 "Spawns the test character 'HairCharacter' in front of the\n"
	                 "camera, playing a looped animation, in memory only.\n"
	                 "More side by side: a right offset and a name, HairCharacter2..8.\n"
	                 "Usage: r_HairStrands_SpawnCharacter <file.cdf> <animation> [distance m] [right m] [name]"); // Code Modification - Strand Hair Test Commands
	REGISTER_COMMAND("r_HairStrands_Clear", &CmdClear, VF_NULL,
	                 "Removes all hair spawned with r_HairStrands_Spawn and the test\n"
	                 "bust and character.");
}

// Code Modification - Strand Hair Character Definition: Hair is a joint attachment of a character definition (.cdf)
// whose geometry is a .cryhair file, made like any other attachment in the Character Tool:
//   <Attachment Type="CA_BONE" AName="hair" BoneName="Bip01 Head" Binding="objects/.../hair.cryhair" .../>
// The character loader keeps it as an empty joint attachment (it only loads cgf, cga, chr and cdf bindings), and every
// entity whose character comes from that file gets the hair, bound to the skin under its roots around that joint.
// The attachment flag "hidden" turns it off. A <StrandHair File="..." Joint="..." Bone="1"/> child of
// <CharacterDefinition> declares the same with the rigid joint attachment (Bone="1").
struct SDefinitionHair
{
	string file;
	string joint;
	bool   bBoneOnly = false;
};

struct SDefinitionHairList
{
	std::vector<SDefinitionHair> hairs;
	ICryPak::FileTime            modified = 0;
	uint32                       version = 0; // Raised when the file changed, so its characters take the new hair
};

static ICryPak::FileTime GetFileModificationTime(const char* szPath)
{
	ICryPak::FileTime time = 0;
	if (FILE* pFile = gEnv->pCryPak->FOpen(szPath, "rb"))
	{
		time = gEnv->pCryPak->GetModificationTime(pFile);
		gEnv->pCryPak->FClose(pFile);
	}
	return time;
}

static const SDefinitionHairList& GetDefinitionHair(const char* szCharacterPath, bool bCheckChanges)
{
	static std::map<string, SDefinitionHairList> cache; // Main thread only
	string key(szCharacterPath);
	key.MakeLower();
	auto it = cache.find(key);
	const bool bCdf = key.size() > 4 && key.substr(key.size() - 4) == ".cdf";
	if (it != cache.end())
	{
		// In the editor a .cdf saved by the Character Tool is read again; the game never changes them.
		if (!bCdf || !bCheckChanges || GetFileModificationTime(szCharacterPath) == it->second.modified)
			return it->second;
	}
	SDefinitionHairList& list = cache[key];
	list.hairs.clear();
	++list.version;
	if (!bCdf)
		return list;
	list.modified = GetFileModificationTime(szCharacterPath);
	XmlNodeRef root = gEnv->pSystem->LoadXmlFromFile(szCharacterPath);
	for (int i = 0; root && i < root->getChildCount(); ++i)
	{
		XmlNodeRef node = root->getChild(i);
		if (stricmp(node->getTag(), "AttachmentList") == 0)
		{
			for (int a = 0; a < node->getChildCount(); ++a)
			{
				XmlNodeRef attachment = node->getChild(a);
				const string binding = attachment->getAttr("Binding");
				uint32 flags = 0;
				attachment->getAttr("Flags", flags);
				if (stricmp(attachment->getAttr("Type"), "CA_BONE") != 0 || stricmp(PathUtil::GetExt(binding.c_str()), "cryhair") != 0 || (flags & FLAGS_ATTACH_HIDE_ATTACHMENT))
					continue;
				SDefinitionHair hair;
				hair.file = binding;
				hair.joint = attachment->getAttr("BoneName");
				list.hairs.push_back(hair);
			}
		}
		else if (stricmp(node->getTag(), "StrandHair") == 0 && node->haveAttr("File"))
		{
			SDefinitionHair hair;
			hair.file = node->getAttr("File");
			hair.joint = node->haveAttr("Joint") ? node->getAttr("Joint") : "Bip01 Head";
			int bone = 0;
			node->getAttr("Bone", bone);
			hair.bBoneOnly = bone != 0;
			list.hairs.push_back(hair);
		}
	}
	return list;
}

// The groom of a file is loaded once and shared by every character that uses it.
static std::shared_ptr<const SAsset> LoadSharedAsset(const string& file)
{
	static std::map<string, std::weak_ptr<const SAsset>> cache;
	string key(file);
	key.MakeLower();
	if (std::shared_ptr<const SAsset> pShared = cache[key].lock())
		return pShared;
	std::shared_ptr<SAsset> pAsset = std::make_shared<SAsset>();
	string error;
	if (!LoadAsset(file.c_str(), *pAsset, error))
	{
		CryLogAlways("Strand hair: cannot load %s: %s", file.c_str(), error.c_str());
		return nullptr;
	}
	cache[key] = pAsset;
	return pAsset;
}

// Called with the scene locked. Removes the hair of entities that are gone or hidden at once; looks for new characters
// once a second, so the entity walk stays off the frame cost.
static void UpdateDefinitionHair(SScene& scene)
{
	if (!gEnv->pEntitySystem)
		return;
	for (size_t i = 0; i < scene.instances.size(); )
	{
		const SInstance& instance = scene.instances[i];
		IEntity* pEntity = instance.bFromCharacterDefinition ? gEnv->pEntitySystem->GetEntity(instance.entityId) : nullptr;
		ICharacterInstance* pCharacter = pEntity ? pEntity->GetCharacter(0) : nullptr;
		const bool bChanged = pCharacter && (instance.definitionPath != pCharacter->GetFilePath() || GetDefinitionHair(pCharacter->GetFilePath(), false).version != instance.definitionVersion);
		if (instance.bFromCharacterDefinition && (!pEntity || pEntity->IsHidden() || !pCharacter || bChanged))
			scene.instances.erase(scene.instances.begin() + i);
		else
			++i;
	}

	static CTimeValue lastScan;
	const CTimeValue now = gEnv->pTimer->GetAsyncTime();
	if ((now - lastScan).GetSeconds() < 1.0f)
		return;
	lastScan = now;

	// Character files that changed on disk are read again (editor only), which drops the hair of their characters above
	// on the next frame and adds the new one on the next scan.
	std::set<string> checked; // Every file is looked at once per scan
	if (gEnv->IsEditor())
	{
		for (const SInstance& instance : scene.instances)
		{
			if (instance.bFromCharacterDefinition && checked.insert(instance.definitionPath).second)
				GetDefinitionHair(instance.definitionPath.c_str(), true);
		}
	}
	std::set<EntityId> withHair;
	for (const SInstance& instance : scene.instances)
	{
		if (instance.bFromCharacterDefinition)
			withHair.insert(instance.entityId);
	}
	IEntityItPtr pIterator = gEnv->pEntitySystem->GetEntityIterator();
	while (IEntity* pEntity = pIterator->Next())
	{
		ICharacterInstance* pCharacter = pEntity->GetCharacter(0);
		if (!pCharacter || pEntity->IsHidden() || withHair.count(pEntity->GetId()))
			continue;
		const SDefinitionHairList& list = GetDefinitionHair(pCharacter->GetFilePath(), gEnv->IsEditor() && checked.insert(pCharacter->GetFilePath()).second);
		for (const SDefinitionHair& hair : list.hairs)
		{
			if (scene.instances.size() >= kMaxInstances)
				return;
			std::shared_ptr<const SAsset> pAsset = LoadSharedAsset(hair.file);
			if (!pAsset)
				continue;
			SInstance instance;
			instance.pAsset = pAsset;
			instance.entityName = pEntity->GetName();
			instance.entityId = pEntity->GetId();
			instance.jointName = hair.joint;
			instance.bBoneOnly = hair.bBoneOnly;
			instance.bFromCharacterDefinition = true;
			instance.definitionPath = pCharacter->GetFilePath();
			instance.definitionVersion = list.version;
			instance.spawnTM.SetIdentity();
			instance.worldTM = pEntity->GetWorldTM();
			instance.previousTM = instance.worldTM;
			instance.id = scene.nextId++;
			scene.instances.push_back(instance);
			CryLogAlways("Strand hair: %s on '%s' from %s", hair.file.c_str(), pEntity->GetName(), pCharacter->GetFilePath());
		}
	}
}
// End of Code Modification - Strand Hair Character Definition

void UpdateMainThread()
{
	SScene& scene = GetScene();
	AUTO_LOCK(scene.lock);
	UpdateDefinitionHair(scene); // Code Modification - Strand Hair Character Definition
	if (scene.instances.empty())
	{
		scene.motion = 0;
		return;
	}

	const float now = gEnv->pTimer->GetCurrTime();
	const int motion = CRendererCVars::CV_r_HairStrands_TestMotion;
	const bool bMotionChanged = motion != scene.motion;
	// The pose to come back to is taken only when a motion starts from rest, not when switching motions or stopping.
	const bool bMotionStarted = bMotionChanged && scene.motion == 0;
	if (bMotionChanged)
	{
		scene.motion = motion;
		scene.motionStart = now;
	}
	const Matrix34 motionOffset = GetTestMotionOffset(motion, now - scene.motionStart);
	scene.frameTime = gEnv->pTimer->GetFrameTime();

	for (SInstance& instance : scene.instances)
	{
		IEntity* pEntity = nullptr;
		if (!instance.entityName.empty() && gEnv->pEntitySystem)
		{
			pEntity = instance.entityId ? gEnv->pEntitySystem->GetEntity(instance.entityId) : nullptr;
			if (!pEntity)
			{
				pEntity = gEnv->pEntitySystem->FindEntityByName(instance.entityName.c_str());
				instance.entityId = pEntity ? pEntity->GetId() : 0;
				if (pEntity)
					instance.spawnTM = pEntity->GetWorldTM();
			}
		}

		Matrix34 skullTM(IDENTITY); // Code Modification - Strand Hair Head Skinning: Skull sphere of skin-bound head hair
		// Code Modification - Strand Hair Skin Binding: The joint name "skin" binds the strands to the skin under them.
		ICharacterInstance* pCharacter = pEntity ? pEntity->GetCharacter(0) : nullptr;
		const bool bSkinBound = pCharacter && instance.jointName == "skin";
		if (bSkinBound)
		{
			if (bMotionStarted)
				instance.spawnTM = pEntity->GetWorldTM();
			if (motion > 0 || bMotionChanged)
				pEntity->SetWorldTM(instance.spawnTM * motionOffset);
			Matrix34 entityTM = pEntity->GetWorldTM();
			entityTM.OrthonormalizeFast();
			instance.worldTM = entityTM;
			// The skin streams in after the character: binding is retried until its vertices can be read.
			if (!instance.pSkinBindings)
			{
				std::vector<SSkinVertex> vertices;
				if (GatherSkinVertices(pCharacter, vertices))
				{
					instance.pSkinBindings = BindToSkin(*instance.pAsset, vertices);
					CryLogAlways("Strand hair: instance %u bound to %u skin vertices", instance.id, uint32(vertices.size()));
				}
			}
			BuildSkinPalette(pCharacter, instance.skinPalette);
		}
		else
		// End of Code Modification - Strand Hair Skin Binding
		if (pEntity && !instance.jointName.empty())
		{
			// On a character joint the animation moves the hair; the test motions move the whole character.
			if (bMotionStarted)
				instance.spawnTM = pEntity->GetWorldTM();
			if (motion > 0 || bMotionChanged)
				pEntity->SetWorldTM(instance.spawnTM * motionOffset);
			// Code Modification - Strand Hair Skull Fit: Fitted once, when the head skin can be read.
			if (!instance.bSkullFitted && pCharacter)
			{
				const int32 headJoint = pCharacter->GetIDefaultSkeleton().GetJointIDByName(instance.jointName.c_str());
				Vec3 skullFromJoint;
				bool bSkinRead = false;
				const bool bFitted = FitSkullCentre(pCharacter, headJoint, instance.pAsset->headRadius, skullFromJoint, bSkinRead);
				// Without head skin the estimate stays; the search is only repeated while the skin is not loaded.
				instance.bSkullFitted = bSkinRead;
				if (bFitted)
				{
					instance.skullFromJoint = skullFromJoint;
					instance.bSkullFitted = true;
					instance.bTeleported = true; // The hair moved to the fitted place: restart from the rest shape
					CryLogAlways("Strand hair: skull centre fitted to the head mesh, %.3f %.3f %.3f m from '%s'",
					             skullFromJoint.x, skullFromJoint.y, skullFromJoint.z, instance.jointName.c_str());
				}
			}
			if (!GetJointAttachment(pEntity, instance.jointName.c_str(), instance.skullFromJoint, instance.worldTM))
			// End of Code Modification - Strand Hair Skull Fit
				instance.worldTM = pEntity->GetWorldTM();
			// Code Modification - Strand Hair Head Skinning: Once the skull is placed on the head skin, every root takes the
			// joints and weights of the skin under it. The joint attachment above stays the skull sphere of the collisions.
			const int32 headJoint = pCharacter ? pCharacter->GetIDefaultSkeleton().GetJointIDByName(instance.jointName.c_str()) : -1;
			if (!instance.bBoneOnly && instance.bSkullFitted && !instance.bHeadSkinTried && headJoint >= 0)
			{
				instance.bHeadSkinTried = true;
				std::vector<SSkinVertex> vertices;
				const Vec3 groomOffset = pCharacter->GetIDefaultSkeleton().GetDefaultAbsJointByID(headJoint).t + instance.skullFromJoint;
				if (GatherSkinVertices(pCharacter, vertices))
				{
					instance.pSkinBindings = BindToSkin(*instance.pAsset, vertices, groomOffset);
					instance.bTeleported = true; // From the joint attachment to the skin: restart from the rest shape
					CryLogAlways("Strand hair: instance %u bound to %u skin vertices around '%s'", instance.id, uint32(vertices.size()), instance.jointName.c_str());
				}
			}
			if (instance.pSkinBindings && headJoint >= 0)
			{
				const Vec3 groomOffset = pCharacter->GetIDefaultSkeleton().GetDefaultAbsJointByID(headJoint).t + instance.skullFromJoint;
				BuildSkinPalette(pCharacter, instance.skinPalette, groomOffset);
				skullTM = instance.worldTM;
				Matrix34 entityTM = pEntity->GetWorldTM();
				entityTM.OrthonormalizeFast();
				instance.worldTM = entityTM * Matrix34::CreateTranslationMat(groomOffset);
			}
			// End of Code Modification - Strand Hair Head Skinning
		}
		else if (pEntity)
		{
			// The motion moves the entity, so the head and its hair move together; when it stops the entity goes back.
			if (bMotionStarted)
				instance.spawnTM = pEntity->GetWorldTM();
			if (motion > 0 || bMotionChanged)
				pEntity->SetWorldTM(instance.spawnTM * motionOffset);
			Matrix34 entityTM = pEntity->GetWorldTM();
			entityTM.OrthonormalizeFast(); // The hair keeps its real size whatever the entity's scale
			instance.worldTM = entityTM;
		}
		else
		{
			instance.worldTM = instance.spawnTM * motionOffset;
		}

		// A jump of more than 1 m or 60 degrees in one frame is a teleport, not a motion to simulate.
		const Quat rotationChange = Quat(Matrix33(instance.previousTM)).GetInverted() * Quat(Matrix33(instance.worldTM));
		if ((instance.worldTM.GetTranslation() - instance.previousTM.GetTranslation()).GetLengthSquared() > 1.0f || fabsf(rotationChange.w) < cosf(DEG2RAD(30.0f)))
			instance.bTeleported = true;
		instance.previousTM = instance.worldTM;

		instance.capsuleCount = 0;
		if (pEntity && !instance.jointName.empty() && pEntity->GetCharacter(0))
			// Code Modification - Strand Hair Head Skinning: Skin-bound head hair keeps its skull sphere on the head joint.
			CollectJointCapsules(pEntity, bSkinBound ? instance.worldTM : (instance.pSkinBindings ? skullTM : instance.worldTM),
			                     bSkinBound ? 0.0f : instance.pAsset->headRadius, instance.capsules, instance.capsuleCount); // Code Modification - Strand Hair Skin Binding
			// End of Code Modification - Strand Hair Head Skinning
		else
			CollectCapsules(pEntity, instance.capsules, instance.capsuleCount);
		instance.wind = gEnv->p3DEngine ? gEnv->p3DEngine->GetWind(AABB(instance.worldTM.GetTranslation(), 0.5f), false) : Vec3(ZERO);
	}
	if (!scene.instances.empty())
		scene.gust = GetTestGust(motion, now - scene.motionStart, scene.instances.front().worldTM);

	if (CRendererCVars::CV_r_HairStrands_Debug == 1 && CRendererCVars::CV_r_HairStrands > 0)
	{
		IRenderAuxGeom* pAux = gEnv->pRenderer->GetIRenderAuxGeom();
		const ColorB rootColor(255, 220, 0), tipColor(255, 40, 0);
		for (const SInstance& instance : scene.instances)
		{
			// At most ~2000 strands, so the debug view stays usable on dense assets.
			const SAsset& asset = *instance.pAsset;
			const size_t step = max<size_t>(1, asset.strands.size() / 2000);
			for (size_t s = 0; s < asset.strands.size(); s += step)
			{
				const SStrand& strand = asset.strands[s];
				// Code Modification - Strand Hair Skin Binding: Skin-bound strands are drawn where the skin moved them (the
				// GPU skins them the same way), not at the default pose.
				auto debugPoint = [&instance, &asset](uint32 index)
				{
					const Vec3& rest = asset.points[index].position;
					if (!instance.pSkinBindings || instance.skinPalette.empty() || index >= instance.pSkinBindings->size())
						return instance.worldTM * rest;
					const SGpuSkinBinding& binding = (*instance.pSkinBindings)[index];
					const uint32 joints[4] = { binding.joints01 & 0xFFFF, binding.joints01 >> 16, binding.joints23 & 0xFFFF, binding.joints23 >> 16 };
					const Quat& pivot = instance.skinPalette[min<uint32>(joints[0], uint32(instance.skinPalette.size()) - 1)].nq;
					DualQuat blend;
					blend.nq = Quat(0.0f, 0.0f, 0.0f, 0.0f);
					blend.dq = Quat(0.0f, 0.0f, 0.0f, 0.0f);
					for (int k = 0; k < 4; ++k)
					{
						const DualQuat& joint = instance.skinPalette[min<uint32>(joints[k], uint32(instance.skinPalette.size()) - 1)];
						const float weight = float((binding.weights >> (8 * k)) & 0xFF) / 255.0f * ((joint.nq | pivot) < 0.0f ? -1.0f : 1.0f);
						blend.nq += joint.nq * weight;
						blend.dq += joint.dq * weight;
					}
					const float length = blend.nq.GetLength();
					if (length < 1e-6f)
						return instance.worldTM * rest;
					blend.nq *= 1.0f / length;
					blend.dq *= 1.0f / length;
					return instance.worldTM * (blend * rest);
				};
				for (uint32 i = 1; i < strand.pointCount; ++i)
				{
					const uint32 index = strand.firstPoint + i;
					pAux->DrawLine(debugPoint(index - 1), i == 1 ? rootColor : tipColor, debugPoint(index), tipColor);
				}
				// End of Code Modification - Strand Hair Skin Binding
			}
		}
	}
}

// Code Modification - Strand Hair Frame Sync: The render thread draws frame N while the main thread already moves the
// entities for frame N + 1. Reading the live instances on the render thread gave the hair the pose of the next frame,
// one frame ahead of the body it is attached to (it led the head when the character moved). The main thread now takes
// the snapshot of its frame and hands it to the render thread with that frame's render commands.
void BuildSnapshot(std::vector<SInstanceSnapshot>& instances)
{
	instances.clear();
	SScene& scene = GetScene();
	AUTO_LOCK(scene.lock);
	for (SInstance& instance : scene.instances)
	{
		SInstanceSnapshot snapshot;
		snapshot.pAsset = instance.pAsset;
		snapshot.worldTM = instance.worldTM;
		snapshot.id = instance.id;
		snapshot.entityId = instance.entityId; // Code Modification - Strand Hair Flowing Physics
		snapshot.frameTime = scene.frameTime;
		snapshot.bTeleported = instance.bTeleported;
		instance.bTeleported = false; // Taken by this frame
		snapshot.wind = scene.gust + instance.wind;
		snapshot.capsuleCount = instance.capsuleCount;
		for (int i = 0; i < instance.capsuleCount; ++i)
			snapshot.capsules[i] = instance.capsules[i];
		snapshot.physicsScale = instance.physicsScale; // Code Modification - Strand Hair Physics Tuning
		// Code Modification - Strand Hair Skin Binding
		if (instance.pSkinBindings && !instance.skinPalette.empty())
		{
			snapshot.pSkinBindings = instance.pSkinBindings;
			snapshot.skinPalette = instance.skinPalette;
		}
		// End of Code Modification - Strand Hair Skin Binding
		instances.push_back(snapshot);
	}
}

static std::vector<SInstanceSnapshot>& RenderSnapshot()
{
	static std::vector<SInstanceSnapshot> instances; // Render thread only
	return instances;
}

void SetRenderSnapshot(const std::vector<SInstanceSnapshot>& instances)
{
	RenderSnapshot() = instances;
}

bool GetRenderSnapshot(std::vector<SInstanceSnapshot>& instances)
{
	instances = RenderSnapshot();
	return !instances.empty();
}
// End of Code Modification - Strand Hair Frame Sync
}
// End of Code Modification - Strand Hair Scene
