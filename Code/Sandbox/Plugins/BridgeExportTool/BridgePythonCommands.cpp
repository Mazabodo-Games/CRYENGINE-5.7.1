// Copyright 2026 Mazabodo. Custom addition to CRYENGINE 5.7.1, shared with the CRYENGINE community.
// Anyone interested is welcome to use and improve it.

// Code Modification - Bridge Export Tool Python Commands: The "bridge_export_tool" module lets tests drive and inspect the bridge
// from Sandbox Python without any DCC or UI. Every command returns JSON text.
#include "StdAfx.h"
#include "BridgeImporter.h"
#include "BridgeServer.h"

#include <BoostPythonMacros.h>
#include <IEditor.h>
#include <IObjectManager.h>
#include <Objects/BaseObject.h>
#include <Cry3DEngine/IRenderNode.h>
#include <CryPhysics/physinterface.h>
#include <CryRenderer/IRenderMesh.h>
#include <CryRenderer/VertexFormats.h>
#include <CryAnimation/ICryAnimation.h> // Bridge Export Tool Characters: character_info test command
#include <CryAnimation/IAttachment.h>   // Bridge Export Tool Characters
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <algorithm>

namespace Private_BridgePython
{
// Commands return strings through this buffer; Python copies it before the next call.
string g_lastResult;

const char* ReturnText(const QString& text)
{
	g_lastResult = text.toUtf8().constData();
	return g_lastResult.c_str();
}

const char* PyStatus()
{
	return ReturnText(CBridgeServer::Get().GetStatusJson());
}

const char* PyTimings()
{
	return ReturnText(CBridgeServer::Get().GetTimingsJson());
}

const char* PyImportPackage(const char* szPath)
{
	return ReturnText(CBridgeImporter::ImportPackage(QString::fromUtf8(szPath ? szPath : "")));
}
// Code Modification - Bridge Export Tool Collision: Lets tests prove a placed asset really collides: lists the physical
// parts of its brush and casts a ray straight down onto its bounding box centre.
const char* PyCollisionInfo(const char* szObjectName)
{
	QJsonObject info;
	CBaseObject* pObject = GetIEditor()->GetObjectManager()->FindObject(szObjectName ? szObjectName : "");
	IRenderNode* pNode = pObject ? pObject->GetEngineNode() : nullptr;
	IPhysicalEntity* pPhysics = pNode ? pNode->GetPhysics() : nullptr;
	info["object"] = QString::fromUtf8(szObjectName ? szObjectName : "");
	info["found"] = pObject != nullptr;
	info["physicalized"] = pPhysics != nullptr;
	if (pPhysics)
	{
		pe_status_nparts nparts;
		const int count = pPhysics->GetStatus(&nparts);
		QJsonArray parts;
		for (int i = 0; i < count; ++i)
		{
			pe_params_part part;
			part.ipart = i;
			if (!pPhysics->GetParams(&part) || !part.pPhysGeom || !part.pPhysGeom->pGeom)
				continue;
			QJsonObject entry;
			const int type = part.pPhysGeom->pGeom->GetType();
			entry["type"] = type == GEOM_TRIMESH ? "mesh" : type == GEOM_BOX ? "box" : type == GEOM_CYLINDER ? "cylinder"
			                : type == GEOM_CAPSULE ? "capsule" : type == GEOM_SPHERE ? "sphere" : QString::number(type);
			if (type == GEOM_TRIMESH)
				entry["triangles"] = static_cast<const mesh_data*>(part.pPhysGeom->pGeom->GetData())->nTris;
			entry["solid"] = (part.flagsOR & geom_colltype0) != 0 || (part.flagsAND & geom_colltype0) != 0;
			parts.append(entry);
		}
		info["parts"] = parts;
		AABB bounds;
		pNode->GetLocalBounds(bounds);
		const Vec3 top = pNode->GetPos() + Vec3(bounds.GetCenter().x, bounds.GetCenter().y, bounds.max.z + 1.0f);
		ray_hit hit;
		const int hits = gEnv->pPhysicalWorld->RayWorldIntersection(top, Vec3(0.0f, 0.0f, -(bounds.GetSize().z + 3.0f)),
		                                                          ent_static | ent_terrain, rwi_stop_at_pierceable | rwi_colltype_any, &hit, 1);
		info["ray_hit_asset"] = hits > 0 && hit.pCollider == pPhysics;
		info["ray_hit_z"] = hits > 0 ? hit.pt.z : 0.0;
		info["asset_top_z"] = pNode->GetPos().z + bounds.max.z;
	}
	return ReturnText(QString::fromUtf8(QJsonDocument(info).toJson(QJsonDocument::Compact)));
}
// End of Code Modification - Bridge Export Tool Collision

// Code Modification - Bridge Export Tool Collision Fit: Measures how closely the collision of a placed asset follows its
// render mesh, so collision modes can be compared on dense models. Compares filled volume on a voxel grid and the hit
// distance of rays cast from above and from two sides, plus any rays the caller names in the asset's local space.
namespace CollisionFit
{
//! First hit of a ray against a triangle soup (Moller-Trumbore); returns the distance along the unit direction or -1.
float FirstHit(const std::vector<Vec3>& tris, const Vec3& origin, const Vec3& dir, float maxDist)
{
	float best = -1.0f;
	for (size_t i = 0; i + 2 < tris.size(); i += 3)
	{
		const Vec3 e1 = tris[i + 1] - tris[i], e2 = tris[i + 2] - tris[i];
		const Vec3 p = dir.Cross(e2);
		const float det = e1.Dot(p);
		if (fabs_tpl(det) < 1e-12f)
			continue;
		const float inv = 1.0f / det;
		const Vec3 s = origin - tris[i];
		const float u = s.Dot(p) * inv;
		if (u < 0.0f || u > 1.0f)
			continue;
		const Vec3 q = s.Cross(e1);
		const float v = dir.Dot(q) * inv;
		if (v < 0.0f || u + v > 1.0f)
			continue;
		const float t = e2.Dot(q) * inv;
		if (t >= 0.0f && t <= maxDist && (best < 0.0f || t < best))
			best = t;
	}
	return best;
}

//! Every crossing of a line along +X at (y, z) with the triangle soup; sorted x values.
void CrossingsAlongX(const std::vector<Vec3>& tris, float y, float z, std::vector<float>& xs)
{
	xs.clear();
	for (size_t i = 0; i + 2 < tris.size(); i += 3)
	{
		const Vec3 &a = tris[i], &b = tris[i + 1], &c = tris[i + 2];
		// 2D point-in-triangle in the YZ plane, then the X of the plane at that point.
		const float d = (b.y - a.y) * (c.z - a.z) - (c.y - a.y) * (b.z - a.z);
		if (fabs_tpl(d) < 1e-14f)
			continue;
		const float u = ((y - a.y) * (c.z - a.z) - (c.y - a.y) * (z - a.z)) / d;
		const float v = ((b.y - a.y) * (z - a.z) - (y - a.y) * (b.z - a.z)) / d;
		if (u < 0.0f || v < 0.0f || u + v > 1.0f)
			continue;
		xs.push_back(a.x + u * (b.x - a.x) + v * (c.x - a.x));
	}
	std::sort(xs.begin(), xs.end());
}

struct SPart
{
	IGeometry* pGeom;
	Matrix34   worldToLocal;
};

bool InsideCollision(const std::vector<SPart>& parts, const Vec3& p)
{
	for (const SPart& part : parts)
	{
		if (part.pGeom->PointInsideStatus(part.worldToLocal * p) == 1)
			return true;
	}
	return false;
}

//! Render triangles of one mesh in world space: from the indexed mesh when the editor still holds it, otherwise from
//! the render mesh (positions may be half floats there).
void AddRenderTriangles(IStatObj* pStatObj, const Matrix34& tm, std::vector<Vec3>& tris)
{
	if (!pStatObj)
		return;
	IIndexedMesh* pIndexed = pStatObj->GetIndexedMesh(false);
	CMesh* pMesh = pIndexed ? pIndexed->GetMesh() : nullptr;
	if (pMesh && pMesh->m_pIndices && (pMesh->m_pPositions || pMesh->m_pPositionsF16))
	{
		const int count = pMesh->GetIndexCount();
		for (int i = 0; i + 2 < count; i += 3)
		{
			for (int k = 0; k < 3; ++k)
			{
				const vtx_idx v = pMesh->m_pIndices[i + k];
				tris.push_back(tm * (pMesh->m_pPositions ? pMesh->m_pPositions[v] : pMesh->m_pPositionsF16[v].ToVec3()));
			}
		}
		return;
	}
	IRenderMesh* pRenderMesh = pStatObj->GetRenderMesh();
	if (!pRenderMesh)
		return;
	pRenderMesh->LockForThreadAccess();
	if (pRenderMesh->GetIndicesCount() && pRenderMesh->GetVerticesCount())
	{
		const InputLayoutHandle format = pRenderMesh->GetVertexFormat();
		const bool halfPositions = format == EDefaultInputLayouts::P3S_C4B_T2S || format == EDefaultInputLayouts::P3S_N4B_C4B_T2S;
		int stride = 0;
		const uint8* pPositions = pRenderMesh->GetPosPtr(stride, FSL_READ);
		const vtx_idx* pIndices = pRenderMesh->GetIndexPtr(FSL_READ);
		if (pPositions && pIndices)
		{
			for (const CRenderChunk& chunk : pRenderMesh->GetChunks())
			{
				if (chunk.m_nMatFlags & MTL_FLAG_NODRAW)
					continue;
				for (uint i = chunk.nFirstIndexId; i + 2 < chunk.nFirstIndexId + chunk.nNumIndices; i += 3)
				{
					for (int k = 0; k < 3; ++k)
					{
						const uint8* pVertex = pPositions + pIndices[i + k] * stride;
						tris.push_back(tm * (halfPositions ? alias_cast<const Vec3f16*>(pVertex)->ToVec3() : *alias_cast<const Vec3*>(pVertex)));
					}
				}
			}
		}
		pRenderMesh->UnlockStream(VSF_GENERAL);
		pRenderMesh->UnlockIndexStream();
	}
	pRenderMesh->UnLockForThreadAccess();
}
} // namespace CollisionFit

const char* PyCollisionFit(const char* szObjectName, const char* szExtraRays)
{
	using namespace CollisionFit;
	const double start = gEnv->pTimer->GetAsyncTime().GetMilliSeconds();
	QJsonObject info;
	CBaseObject* pObject = GetIEditor()->GetObjectManager()->FindObject(szObjectName ? szObjectName : "");
	IRenderNode* pNode = pObject ? pObject->GetEngineNode() : nullptr;
	IPhysicalEntity* pPhysics = pNode ? pNode->GetPhysics() : nullptr;
	info["object"] = QString::fromUtf8(szObjectName ? szObjectName : "");
	Matrix34A world;
	IStatObj* pStatObj = pNode ? pNode->GetEntityStatObj(0, &world) : nullptr;
	if (!pStatObj)
	{
		info["error"] = "Object or geometry not found.";
		return ReturnText(QString::fromUtf8(QJsonDocument(info).toJson(QJsonDocument::Compact)));
	}

	// Render triangles in world space (collision proxies are never drawn, so they are left out).
	std::vector<Vec3> tris;
	if (pStatObj->GetSubObjectCount() > 0)
	{
		for (int i = 0; i < pStatObj->GetSubObjectCount(); ++i)
		{
			IStatObj::SSubObject* pSub = pStatObj->GetSubObject(i);
			if (pSub && pSub->nType == STATIC_SUB_OBJECT_MESH && pSub->pStatObj && pSub->name.c_str()[0] != '$')
				AddRenderTriangles(pSub->pStatObj, world * pSub->tm, tris);
		}
	}
	if (tris.empty())
		AddRenderTriangles(pStatObj, world, tris); // single mesh, or parts merged into the root's render mesh
	info["render_triangles"] = static_cast<int>(tris.size() / 3);

	// Collision parts in world space.
	std::vector<SPart> parts;
	QJsonObject partTypes;
	if (pPhysics)
	{
		pe_status_nparts nparts;
		const int count = pPhysics->GetStatus(&nparts);
		for (int i = 0; i < count; ++i)
		{
			pe_params_part part;
			part.ipart = i;
			pe_status_pos pos;
			pos.ipart = i;
			if (!pPhysics->GetParams(&part) || !part.pPhysGeom || !part.pPhysGeom->pGeom || !pPhysics->GetStatus(&pos))
				continue;
			const Matrix34 partWorld(Vec3(pos.scale), pos.q, pos.pos);
			parts.push_back({ part.pPhysGeom->pGeom, partWorld.GetInverted() });
			const int type = part.pPhysGeom->pGeom->GetType();
			const QString key = type == GEOM_TRIMESH ? "mesh" : type == GEOM_BOX ? "box" : type == GEOM_CYLINDER ? "cylinder"
			                    : type == GEOM_CAPSULE ? "capsule" : type == GEOM_SPHERE ? "sphere" : QString::number(type);
			partTypes[key] = partTypes.value(key).toInt() + 1;
			if (type == GEOM_TRIMESH)
				info["collision_triangles"] = info.value("collision_triangles").toInt() + static_cast<const mesh_data*>(part.pPhysGeom->pGeom->GetData())->nTris;
		}
	}
	info["collision_parts"] = static_cast<int>(parts.size());
	info["collision_part_types"] = partTypes;
	if (tris.empty())
	{
		info["error"] = "Render mesh not readable.";
		return ReturnText(QString::fromUtf8(QJsonDocument(info).toJson(QJsonDocument::Compact)));
	}

	AABB bounds(AABB::RESET);
	for (const Vec3& p : tris)
		bounds.Add(p);
	bounds.Expand(bounds.GetSize() * 0.04f + Vec3(0.01f));
	const Vec3 size = bounds.GetSize();
	const int resolution = 48;
	const float cell = max(max(size.x, size.y), size.z) / resolution;
	const int nx = max(1, int(size.x / cell)), ny = max(1, int(size.y / cell)), nz = max(1, int(size.z / cell));

	// Filled volume: render mesh by parity along X lines, collision by point inside tests.
	int model = 0, collision = 0, both = 0;
	std::vector<float> xs;
	for (int iz = 0; iz < nz; ++iz)
	{
		for (int iy = 0; iy < ny; ++iy)
		{
			const float y = bounds.min.y + (iy + 0.5f) * size.y / ny, z = bounds.min.z + (iz + 0.5f) * size.z / nz;
			CrossingsAlongX(tris, y, z, xs);
			size_t crossed = 0;
			for (int ix = 0; ix < nx; ++ix)
			{
				const float x = bounds.min.x + (ix + 0.5f) * size.x / nx;
				while (crossed < xs.size() && xs[crossed] < x)
					++crossed;
				const bool inModel = (crossed & 1) != 0;
				const bool inCollision = InsideCollision(parts, Vec3(x, y, z));
				model += inModel;
				collision += inCollision;
				both += inModel && inCollision;
			}
		}
	}
	const float cellVolume = (size.x / nx) * (size.y / ny) * (size.z / nz);
	info["grid"] = QString("%1x%2x%3").arg(nx).arg(ny).arg(nz);
	info["model_volume_m3"] = model * cellVolume;
	info["collision_volume_m3"] = collision * cellVolume;
	info["volume_ratio"] = model ? double(collision) / model : 0.0;
	info["iou"] = (model + collision - both) ? double(both) / (model + collision - both) : 0.0;
	info["model_covered"] = model ? double(both) / model : 0.0;           // share of the model that collides
	info["collision_empty"] = collision ? double(collision - both) / collision : 0.0; // share of the collision that is air

	// Ray grids from above and from two sides: distance between the render hit and the collision hit.
	const float diag = size.GetLength();
	auto traceCollision = [&](const Vec3& origin, const Vec3& dir) -> float
	{
		ray_hit hit;
		if (pPhysics && gEnv->pPhysicalWorld->RayTraceEntity(pPhysics, origin, dir * (diag * 2.0f), &hit) > 0)
			return hit.dist;
		return -1.0f;
	};
	QJsonObject rays;
	const struct { const char* name; Vec3 dir; int a, b; } views[] = {
		{ "top", Vec3(0, 0, -1), 0, 1 }, { "side_x", Vec3(1, 0, 0), 1, 2 }, { "side_y", Vec3(0, 1, 0), 0, 2 } };
	const int grid = 20;
	for (const auto& view : views)
	{
		int bothHit = 0, passThrough = 0, phantom = 0;
		std::vector<float> errors;
		for (int i = 0; i < grid; ++i)
		{
			for (int j = 0; j < grid; ++j)
			{
				Vec3 origin = bounds.GetCenter() - view.dir * diag;
				origin[view.a] = bounds.min[view.a] + (i + 0.5f) * size[view.a] / grid;
				origin[view.b] = bounds.min[view.b] + (j + 0.5f) * size[view.b] / grid;
				const float rendered = FirstHit(tris, origin, view.dir, diag * 2.0f);
				const float collided = traceCollision(origin, view.dir);
				if (rendered >= 0.0f && collided >= 0.0f)
				{
					++bothHit;
					errors.push_back(fabs_tpl(rendered - collided));
				}
				else if (rendered >= 0.0f)
					++passThrough;
				else if (collided >= 0.0f)
					++phantom;
			}
		}
		std::sort(errors.begin(), errors.end());
		float mean = 0.0f;
		for (float e : errors)
			mean += e;
		QJsonObject entry;
		entry["rays"] = grid * grid;
		entry["both_hit"] = bothHit;
		entry["pass_through"] = passThrough; // the model is hit but the collision is not
		entry["phantom"] = phantom;          // the collision is hit where the model is not
		entry["mean_error_m"] = errors.empty() ? 0.0 : mean / errors.size();
		entry["p90_error_m"] = errors.empty() ? 0.0 : errors[min(errors.size() - 1, size_t(errors.size() * 0.9f))];
		entry["max_error_m"] = errors.empty() ? 0.0 : errors.back();
		rays[view.name] = entry;
	}
	info["rays"] = rays;

	// Named rays in the asset's local space, e.g. one dropped into a bowl or one sent through a tunnel.
	QJsonArray named;
	for (const QJsonValue& value : QJsonDocument::fromJson(QByteArray(szExtraRays ? szExtraRays : "[]")).array())
	{
		const QJsonObject ray = value.toObject();
		const QJsonArray o = ray.value("o").toArray(), d = ray.value("d").toArray();
		const Vec3 origin = world * Vec3(o[0].toDouble(), o[1].toDouble(), o[2].toDouble());
		const Vec3 dir = world.TransformVector(Vec3(d[0].toDouble(), d[1].toDouble(), d[2].toDouble())).GetNormalizedSafe(Vec3(0, 0, -1));
		QJsonObject entry;
		entry["name"] = ray.value("name");
		const float rendered = FirstHit(tris, origin, dir, diag * 4.0f);
		ray_hit hit;
		const float collided = pPhysics && gEnv->pPhysicalWorld->RayTraceEntity(pPhysics, origin, dir * (diag * 4.0f), &hit) > 0 ? hit.dist : -1.0f;
		entry["render_hit_m"] = rendered;
		entry["collision_hit_m"] = collided;
		entry["error_m"] = rendered >= 0.0f && collided >= 0.0f ? fabs_tpl(rendered - collided) : -1.0;
		named.append(entry);
	}
	info["named_rays"] = named;
	info["measure_ms"] = gEnv->pTimer->GetAsyncTime().GetMilliSeconds() - start;
	return ReturnText(QString::fromUtf8(QJsonDocument(info).toJson(QJsonDocument::Compact)));
}
// End of Code Modification - Bridge Export Tool Collision Fit

// Code Modification - Bridge Export Tool Characters: Test command that loads an exported .cdf/.chr/.skin with the
// runtime character loader and reports what it built, so the exporter is checked by the engine itself.
const char* PyCharacterInfo(const char* szPath)
{
	QJsonObject info;
	const string path = szPath ? szPath : "";
	info["path"] = QString::fromUtf8(path.c_str());
	if (!gEnv->pCharacterManager)
	{
		info["ok"] = false;
		info["error"] = "No character manager.";
		return ReturnText(QString::fromUtf8(QJsonDocument(info).toJson(QJsonDocument::Compact)));
	}
	const string extension = PathUtil::GetExt(path.c_str());
	if (extension.compareNoCase("skin") == 0)
	{
		ISkin* pSkin = gEnv->pCharacterManager->LoadModelSKIN(path.c_str(), 0);
		info["ok"] = pSkin != nullptr;
		if (pSkin)
		{
			IRenderMesh* pMesh = pSkin->GetIRenderMesh(0);
			info["lods"] = int(pSkin->GetNumLODs());
			info["vertices"] = pMesh ? pMesh->GetVerticesCount() : 0;
			info["indices"] = pMesh ? pMesh->GetIndicesCount() : 0;
			info["material"] = pSkin->GetIMaterial(0) ? QString::fromUtf8(pSkin->GetIMaterial(0)->GetName()) : QString();
		}
		return ReturnText(QString::fromUtf8(QJsonDocument(info).toJson(QJsonDocument::Compact)));
	}
	ICharacterInstance* pCharacter = gEnv->pCharacterManager->CreateInstance(path.c_str());
	info["ok"] = pCharacter != nullptr;
	if (pCharacter)
	{
		pCharacter->AddRef();
		const IDefaultSkeleton& skeleton = pCharacter->GetIDefaultSkeleton();
		const uint32 joints = skeleton.GetJointCount();
		info["joints"] = int(joints);
		QJsonArray first;
		for (uint32 i = 0; i < joints && i < 4; ++i)
		{
			const QuatT& pose = skeleton.GetDefaultAbsJointByID(i);
			QJsonObject joint;
			joint["name"] = QString::fromUtf8(skeleton.GetJointNameByID(i));
			joint["pos"] = QJsonArray { pose.t.x, pose.t.y, pose.t.z };
			first.append(joint);
		}
		info["first_joints"] = first;
		AABB box(AABB::RESET);
		for (uint32 i = 0; i < joints; ++i)
			box.Add(skeleton.GetDefaultAbsJointByID(i).t);
		info["joint_box_min"] = QJsonArray { box.min.x, box.min.y, box.min.z };
		info["joint_box_max"] = QJsonArray { box.max.x, box.max.y, box.max.z };
		QJsonArray attachments;
		if (IAttachmentManager* pManager = pCharacter->GetIAttachmentManager())
		{
			for (int32 i = 0; i < pManager->GetAttachmentCount(); ++i)
			{
				IAttachment* pAttachment = pManager->GetInterfaceByIndex(i);
				QJsonObject entry;
				entry["name"] = QString::fromUtf8(pAttachment->GetName());
				IAttachmentObject* pObject = pAttachment->GetIAttachmentObject();
				entry["bound"] = pObject != nullptr;
				IAttachmentSkin* pSkinAttachment = pAttachment->GetIAttachmentSkin();
				ISkin* pSkin = pSkinAttachment ? pSkinAttachment->GetISkin() : nullptr;
				IRenderMesh* pMesh = pSkin ? pSkin->GetIRenderMesh(0) : nullptr;
				entry["vertices"] = pMesh ? pMesh->GetVerticesCount() : 0;
				if (pObject)
				{
					const AABB skinBox = pObject->GetAABB();
					entry["box_min"] = QJsonArray { skinBox.min.x, skinBox.min.y, skinBox.min.z };
					entry["box_max"] = QJsonArray { skinBox.max.x, skinBox.max.y, skinBox.max.z };
				}
				attachments.append(entry);
			}
		}
		info["attachments"] = attachments;
		pCharacter->Release();
	}
	return ReturnText(QString::fromUtf8(QJsonDocument(info).toJson(QJsonDocument::Compact)));
}
// End of Code Modification - Bridge Export Tool Characters
// Code Modification - Bridge Export Tool LODs: Scripted LOD jobs for tests and tools; the job runs after the call
// returns, so callers poll lod_status().
const char* PyAddLods(const char* szCgf, const char* szLodsJson)
{
	return ReturnText(CBridgeImporter::AddLods(QString::fromUtf8(szCgf ? szCgf : ""), QByteArray(szLodsJson ? szLodsJson : "{}")));
}

const char* PyLodStatus()
{
	return ReturnText(CBridgeImporter::GetLodStatusJson());
}
// End of Code Modification - Bridge Export Tool LODs
} // namespace Private_BridgePython

DECLARE_PYTHON_MODULE(bridge_export_tool);

REGISTER_PYTHON_COMMAND_WITH_EXAMPLE(Private_BridgePython::PyStatus, bridge_export_tool, status, "Returns the bridge server state as JSON (pipe, level, last timings).", "json.loads(bridge_export_tool.status())");
REGISTER_PYTHON_COMMAND_WITH_EXAMPLE(Private_BridgePython::PyTimings, bridge_export_tool, timings, "Returns the timings of the last import as JSON.", "json.loads(bridge_export_tool.timings())");
REGISTER_PYTHON_COMMAND_WITH_EXAMPLE(Private_BridgePython::PyImportPackage, bridge_export_tool, import_package, "Imports a .bridgeexport debug package written by a DCC and places it like a live export.", "bridge_export_tool.import_package('C:/temp/crate.bridgeexport')");
REGISTER_PYTHON_COMMAND_WITH_EXAMPLE(Private_BridgePython::PyCollisionInfo, bridge_export_tool, collision_info, "Returns the physical parts of a placed object and whether a ray from above hits it, as JSON.", "json.loads(bridge_export_tool.collision_info('Crate'))");
// Code Modification - Bridge Export Tool Collision Fit: Test command for comparing collision modes.
REGISTER_PYTHON_COMMAND_WITH_EXAMPLE(Private_BridgePython::PyCollisionFit, bridge_export_tool, collision_fit, "Measures how closely a placed asset's collision follows its render mesh (volume and ray hits), as JSON. Extra rays: JSON list of {name, o, d} in the asset's local space.", "json.loads(bridge_export_tool.collision_fit('Rock', '[]'))");
// End of Code Modification - Bridge Export Tool Collision Fit
// End of Code Modification - Bridge Export Tool Python Commands
// Code Modification - Bridge Export Tool Characters: Test command for exported characters.
REGISTER_PYTHON_COMMAND_WITH_EXAMPLE(Private_BridgePython::PyCharacterInfo, bridge_export_tool, character_info, "Loads a .cdf, .chr or .skin with the runtime character loader and reports joints, attachments and mesh sizes as JSON.", "json.loads(bridge_export_tool.character_info('Objects/Characters/Hero/Hero.cdf'))");
// End of Code Modification - Bridge Export Tool Characters
// Code Modification - Bridge Export Tool LODs: LOD commands.
REGISTER_PYTHON_COMMAND_WITH_EXAMPLE(Private_BridgePython::PyAddLods, bridge_export_tool, add_lods, "Queues LOD generation (<name>_lod1..5.cgf) for a sent model. Arguments: .cgf game or absolute path, and the options[\"lods\"] JSON. Returns JSON with the job id.", "json.loads(bridge_export_tool.add_lods('Objects/_temp/Crate/Crate.cgf', json.dumps(lods)))");
REGISTER_PYTHON_COMMAND_WITH_EXAMPLE(Private_BridgePython::PyLodStatus, bridge_export_tool, lod_status, "Returns the LOD queue, the running job and the results of the last jobs as JSON.", "json.loads(bridge_export_tool.lod_status())");
// End of Code Modification - Bridge Export Tool LODs
