// Copyright 2026 Mazabodo. Custom addition to CRYENGINE 5.7.1, shared with the CRYENGINE community.
// Anyone interested is welcome to use and improve it.

// Code Modification - Bridge Export Tool Import: Mesh assembly, material file, CGF, placement and texture queue.
#include "StdAfx.h"
#include "BridgeImporter.h"
#include "BridgeServer.h"
#include "../_Shared/CollisionGen/CollisionGen.h" // Shared Collision Generators
#include "../_Shared/BridgeCompile/BridgeCompile.h" // Bridge Export Tool Shared Compile
#include "../_Shared/BridgeCompile/LodAdapter.h" // Bridge Export Tool LODs

#include <IEditor.h>
#include <IUndoManager.h>
#include <IUndoObject.h>
#include <PathUtils.h>
#include <QtUtil.h>
#include <BoostPythonMacros.h>
#include <CryRenderer/IRenderer.h>
#include <Material/Material.h>
#include <Material/MaterialManager.h>
#include <IObjectManager.h>
#include <Objects/ObjectLayer.h>
#include <Objects/ObjectLayerManager.h>
#include <CryCore/Platform/CryWindows.h>
#include <CryPhysics/physinterface.h>

#include "../../../CryEngine/Cry3DEngine/MeshCompiler/MeshCompiler.h"

#include <QCryptographicHash>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QRegularExpression>
#include <QTimer>
#include <Util/Variable.h> // Bridge Export Tool LODs: LodRatio of the placed brush

#include <mutex> // Bridge Export Tool LODs: status read from the pipe thread

#include <algorithm>
#include <deque>
#include <chrono>
#include <map>
#include <set>
#include <tuple>

namespace Private_BridgeImporter
{
double NowMilliseconds()
{
	using namespace std::chrono;
	return duration<double, std::milli>(steady_clock::now().time_since_epoch()).count();
}

//! Bridge GUID of a DCC object -> level object it created, so a second export updates instead of duplicating.
std::map<QString, CryGUID> g_placedObjects;

QString AssetsDir()
{
	return QDir::fromNativeSeparators(QString::fromUtf8(PathUtil::GetGameProjectAssetsPath().c_str()));
}

// Code Modification - Bridge Export Tool Shared Compile: Mesh building, the material file, texture copies and the
// collision source moved to _Shared/BridgeCompile, which the Resource Compiler converter compiles too.
QString ToQt(const string& text)
{
	return QString::fromUtf8(text.c_str());
}
// End of Code Modification - Bridge Export Tool Shared Compile

// Code Modification - Bridge Export Tool Collision: Collision proxies per object and per child, built in the chosen mode
// and written as "$physics_proxy" parts.
// The engine stores collision ready-made in the CGF and does not rebuild it from the render mesh at load.
//! Builds the collision of one part in the chosen mode (see CollisionGen) and reports it to the DCC.
std::vector<phys_geometry*> BuildCollision(const BridgeJson::SValue& object, const std::vector<uint8>& blob, const CollisionGen::SCollisionParams& params,
                                           QJsonObject& report, QJsonArray& warnings)
{
	std::vector<Vec3> positions;
	std::vector<int> indices;
	if (params.mode == CollisionGen::ECollisionMode::None)
		return {};
	if (!BridgeCompile::BuildCollisionSource(object, blob.data(), blob.size(), positions, indices))
	{
		warnings.append("No collision: the part has no usable triangles.");
		return {};
	}
	CollisionGen::SCollisionReport built;
	std::vector<phys_geometry*> result = CollisionGen::BuildCollisionGeometry(positions, indices, params, built);
	for (const string& warning : built.warnings)
		warnings.append(QString::fromUtf8(warning.c_str()));
	if (!built.voxels.empty())
		report["voxels"] = QString::fromUtf8(built.voxels.c_str());
	if (built.coverage >= 0.0f)
	{
		report["coverage"] = built.coverage;
		QJsonObject kinds;
		if (built.boxes)
			kinds["box"] = built.boxes;
		if (built.spheres)
			kinds["sphere"] = built.spheres;
		if (built.capsules)
			kinds["capsule"] = built.capsules;
		report["primitives"] = kinds;
	}
	report["shapes"] = built.shapes;
	report["mesh_triangles"] = built.meshTriangles;
	report["source_triangles"] = built.sourceTriangles;
	report["build_ms"] = built.buildMilliseconds;
	return result;
}

// End of Code Modification - Bridge Export Tool Collision
// Code Modification - Bridge Export Tool Layer: Find or create "Bridge Export Tool" (folder) > <batch> (layer). The DCC
// names the batch (source folder + date + time, or the user's override). Creating them inside the placement undo step
// means one Ctrl+Z removes the first object of a batch together with the layers it created, so no empty layer is left.
IObjectLayer* GetBridgeLayer(const QString& batchName)
{
	static const char* const kRootName = "Bridge Export Tool";
	IObjectLayerManager* pLayers = GetIEditor()->GetObjectManager()->GetIObjectLayerManager();
	if (!pLayers || batchName.isEmpty())
		return nullptr;
	CObjectLayerManager* pManager = static_cast<CObjectLayerManager*>(pLayers);
	CObjectLayer* pRoot = nullptr;
	for (IObjectLayer* pLayer : pLayers->GetLayers())
	{
		CObjectLayer* pCandidate = static_cast<CObjectLayer*>(pLayer);
		if (!pCandidate->GetParent() && pCandidate->GetName() == kRootName && pCandidate->GetLayerType() == eObjectLayerType_Folder)
		{
			pRoot = pCandidate;
			break;
		}
	}
	if (!pRoot)
		pRoot = pManager->CreateLayer(kRootName, eObjectLayerType_Folder);
	const string batch = QtUtil::ToString(batchName);
	for (int i = 0; i < pRoot->GetChildCount(); ++i)
	{
		IObjectLayer* pChild = pRoot->GetChildIObjectLayer(i);
		if (pChild && pChild->GetName() == batch)
			return pChild;
	}
	return pManager->CreateLayer(batch.c_str(), eObjectLayerType_Layer, pRoot);
}
// End of Code Modification - Bridge Export Tool Layer

//! Ray forward from the camera; on a hit closer than the distance the object goes there. Otherwise a ray goes down
//! from the point at that distance and the object sits where it lands, or 1 m lower when nothing is below.
Vec3 FindPlacement(float distance, QString& rule)
{
	const CCamera& camera = gEnv->pSystem->GetViewCamera();
	const Vec3 origin = camera.GetPosition();
	const Vec3 direction = camera.GetViewdir().GetNormalizedSafe(Vec3(0.0f, 1.0f, 0.0f));
	const int objectTypes = ent_static | ent_terrain | ent_rigid | ent_sleeping_rigid;
	const int flags = rwi_stop_at_pierceable | rwi_colltype_any;
	ray_hit hit;
	if (gEnv->pPhysicalWorld && gEnv->pPhysicalWorld->RayWorldIntersection(origin, direction * distance, objectTypes, flags, &hit, 1) > 0)
	{
		rule = "forward_hit";
		return hit.pt;
	}
	const Vec3 ahead = origin + direction * distance;
	if (gEnv->pPhysicalWorld && gEnv->pPhysicalWorld->RayWorldIntersection(ahead, Vec3(0.0f, 0.0f, -1000.0f), objectTypes, flags, &hit, 1) > 0)
	{
		rule = "ground_hit";
		return hit.pt;
	}
	rule = "no_hit";
	return ahead - Vec3(0.0f, 0.0f, 1.0f);
}

// Code Modification - Bridge Export Tool Texture Queue: One texture job at a time. A Texture Toolkit conversion runs
// a nested event loop, so a second queued job used to start inside it and was refused ("another job is running"),
// leaving that model's textures unconverted (seen with several models sent at once or pending at startup).
struct STextureJob
{
	QString folder;
	QString materialGamePath;
	QString assetName;
	QString jobFile; // pending job written for an export made while Sandbox was closed; removed only on success
};

//! A Python string literal for any path (apostrophes and backslashes included).
QString PythonQuoted(const QString& text)
{
	QString quoted = text;
	quoted.replace("\\", "\\\\").replace("'", "\\'").replace("\n", "\\n").replace("\r", "\\r");
	return "'" + quoted + "'";
}
std::deque<STextureJob> g_textureJobs;
bool g_textureJobRunning = false;

void RunNextTextureJob()
{
	if (g_textureJobRunning || g_textureJobs.empty())
		return;
	g_textureJobRunning = true;
	const STextureJob job = g_textureJobs.front();
	g_textureJobs.pop_front();
	const double start = NowMilliseconds();
	const QString script = QString(
		"try:\n"
		"    _ttk = texturetoolkit\n"
		"except NameError:\n"
		"    from sandbox import texturetoolkit as _ttk\n"
		"_ttk.set_option('flip_green', 'auto')\n"
		"_ttk.convert_folder(%1, '', False, False)\n"
		"_ttk.link_material(%2, %1, False, -1)\n"
		"%3").arg(PythonQuoted(QDir::toNativeSeparators(job.folder)), PythonQuoted(job.materialGamePath),
		          // Reached only when the lines above raised nothing: a failed job stays for the next start.
		          job.jobFile.isEmpty() ? QString() : QString("import os\nos.remove(%1)\n").arg(PythonQuoted(QDir::toNativeSeparators(job.jobFile))));
	// The link step records its own undo; suspending keeps the placement a single undo step.
	IUndoManager* pUndo = GetIEditor()->GetIUndoManager();
	pUndo->Suspend();
	GetIEditor()->GetIPythonManager()->Execute(script.toUtf8().constData());
	// Code Modification - Bridge Export Tool Character Materials: The skin shader reads its translucency from the
	// Opacity slot, while the Texture Toolkit links a "_trans" map to the Translucency slot (right for other shaders).
	// Skin parts written by a character export get the map moved; props never use that shader, so they are unchanged.
	if (CMaterial* pLinked = GetIEditor()->GetMaterialManager()->LoadMaterial(QtUtil::ToString(job.materialGamePath), false))
	{
		bool moved = false;
		auto moveTranslucency = [&moved](CMaterial* pPart)
		{
			if (!pPart || pPart->GetShaderName().CompareNoCase("HumanSkin") != 0)
				return;
			SInputShaderResources& resources = pPart->GetShaderResources();
			const string translucency = resources.m_Textures[EFTT_TRANSLUCENCY].m_Name;
			if (translucency.empty() || !resources.m_Textures[EFTT_OPACITY].m_Name.empty())
				return;
			resources.m_Textures[EFTT_OPACITY].SetName(translucency.c_str());
			resources.m_Textures[EFTT_TRANSLUCENCY].SetName("");
			pPart->Update();
			moved = true;
		};
		if (pLinked->IsMultiSubMaterial())
		{
			for (int i = 0; i < pLinked->GetSubMaterialCount(); ++i)
				moveTranslucency(pLinked->GetSubMaterial(i));
		}
		else
		{
			moveTranslucency(pLinked);
		}
		if (moved && !pLinked->Save())
			CryWarning(VALIDATOR_MODULE_EDITOR, VALIDATOR_WARNING, "Bridge Export Tool: could not save %s", job.materialGamePath.toUtf8().constData());
	}
	// End of Code Modification - Bridge Export Tool Character Materials
	pUndo->Resume();
	// Code Modification - Bridge Export Tool Character Materials: No reload after the link step. The link already updated
	// the material in memory and saved it, and reloading it from disk right after left skin (HumanSkin) parts drawing a
	// released diffuse texture for the rest of the session (white, or whatever texture was created next).
	// End of Code Modification - Bridge Export Tool Character Materials
	const double elapsed = NowMilliseconds() - start;
	CryLog("Bridge Export Tool: texture job of %s ran in %.0f ms", job.assetName.toUtf8().constData(), elapsed);
	QJsonObject timings = QJsonDocument::fromJson(CBridgeServer::Get().GetTimingsJson().toUtf8()).object();
	timings["texture_job_ms"] = elapsed;
	timings["texture_job_asset"] = job.assetName;
	CBridgeServer::Get().SetLastTimings(timings);
	g_textureJobRunning = false;
	if (!g_textureJobs.empty())
		QTimer::singleShot(0, []() { RunNextTextureJob(); });
}

//! Converts the copied sources and links them to the material with the Texture Toolkit's own commands, so the result
//! is exactly what the Texture Toolkit produces on its own. Runs after the reply, so the model is already visible.
void QueueTextureJob(const QString& folder, const QString& materialGamePath, const QString& assetName, const QString& jobFile = QString())
{
	g_textureJobs.push_back({ folder, materialGamePath, assetName, jobFile });
	QTimer::singleShot(0, []() { RunNextTextureJob(); });
}
// End of Code Modification - Bridge Export Tool Texture Queue

// Code Modification - Bridge Export Tool LODs: One LOD job at a time, run on the editor thread from a zero timer after
// the reply. The LOD Generator's background runner is not used: its nested event loop would let the next pipe request
// or an Undo run in the middle of a job. A job waits for queued texture jobs, because the bakes read their output.
struct SLodJob
{
	int                id = 0;
	BridgeLod::SRequest request;
	QString            origin;   // "send", "add_lods" or "pending"
	QString            jobFile;  // pending job file, removed once the job ran (or was superseded)
	qint64             cgfMtime = 0;
	QJsonArray         warnings; // from parsing
};
std::deque<SLodJob> g_lodJobs;
bool                g_lodJobRunning = false;
int                 g_nextLodJobId = 1;
std::mutex          g_lodStatusMutex;
QJsonObject         g_lodCurrent;   // job being built, empty when idle
QJsonArray          g_lodHistory;   // results of the last jobs, newest last
int                 g_lodQueuedCount = 0;

void PublishLodQueue()
{
	std::lock_guard<std::mutex> lock(g_lodStatusMutex);
	g_lodQueuedCount = int(g_lodJobs.size());
}

void RecordLodResult(const QJsonObject& entry)
{
	std::lock_guard<std::mutex> lock(g_lodStatusMutex);
	g_lodHistory.append(entry);
	while (g_lodHistory.size() > 32)
		g_lodHistory.removeFirst();
	g_lodCurrent = QJsonObject();
}

QJsonObject LodResultJson(const SLodJob& job, const BridgeLod::SResult& result, const QString& state, double milliseconds)
{
	QJsonObject entry;
	entry["job"] = job.id;
	entry["cgf"] = ToQt(job.request.sourceCgf);
	entry["origin"] = job.origin;
	entry["state"] = state;
	entry["error"] = ToQt(result.error);
	entry["ms"] = milliseconds;
	entry["source_triangles"] = result.sourceTriangles;
	entry["manifest"] = ToQt(result.manifest);
	QJsonArray levels;
	for (const BridgeLod::SLevelResult& level : result.levels)
	{
		QJsonObject item;
		item["lod"] = level.lod;
		item["method"] = ToQt(level.method);
		item["cgf"] = ToQt(level.cgf);
		item["mtl"] = ToQt(level.mtl);
		item["triangles"] = level.triangles;
		item["est_distance_m"] = level.estDistance;
		item["ms"] = level.milliseconds;
		item["error"] = ToQt(level.error);
		item["skipped"] = level.skipped;
		levels.append(item);
	}
	entry["levels"] = levels;
	QJsonArray warnings = job.warnings;
	for (const string& warning : result.warnings)
		warnings.append(ToQt(warning));
	entry["warnings"] = warnings;
	QJsonArray removed;
	for (const string& file : result.removed)
		removed.append(ToQt(file));
	entry["removed"] = removed;
	return entry;
}

void RunNextLodJob()
{
	if (g_lodJobRunning || g_lodJobs.empty())
		return;
	if (g_textureJobRunning || !g_textureJobs.empty())
	{
		// A texture conversion runs a nested event loop; this timer can fire inside it. Try again once it is done.
		QTimer::singleShot(250, []() { RunNextLodJob(); });
		return;
	}
	g_lodJobRunning = true;
	SLodJob job = g_lodJobs.front();
	g_lodJobs.pop_front();
	PublishLodQueue();
	const double start = NowMilliseconds();
	BridgeLod::SResult result;
	QString state;
	const QFileInfo source(ToQt(job.request.sourceCgf));
	if (!source.exists())
	{
		state = "skipped";
		result.error = "The model was deleted after the LOD job was written.";
	}
	else if (job.cgfMtime > 0 && source.lastModified().toSecsSinceEpoch() > job.cgfMtime + 2)
	{
		// The model was sent again after this job was written; that send wrote its own job.
		state = "skipped";
		result.error = "The model changed after this LOD job was written; a newer job replaces it.";
	}
	else
	{
		{
			std::lock_guard<std::mutex> lock(g_lodStatusMutex);
			g_lodCurrent = QJsonObject { { "job", job.id }, { "cgf", ToQt(job.request.sourceCgf) }, { "origin", job.origin }, { "levels", int(job.request.levels.size()) }, { "lod", 1 } };
		}
		CryLog("Bridge Export Tool: building %d LOD(s) of %s", int(job.request.levels.size()), job.request.sourceCgf.c_str());
		const int levelCount = max(1, int(job.request.levels.size()));
		// Baked materials are loaded through the material manager; that must not add to the placement undo step.
		IUndoManager* pUndo = GetIEditor()->GetIUndoManager();
		pUndo->Suspend();
		const bool ok = BridgeLod::Generate(job.request, result, [levelCount](float fraction)
		{
			std::lock_guard<std::mutex> lock(g_lodStatusMutex);
			g_lodCurrent["lod"] = min(levelCount, int(fraction * levelCount) + 1);
			g_lodCurrent["progress"] = fraction;
			return true;
		});
		pUndo->Resume();
		state = ok ? "done" : "failed";
	}
	const double elapsed = NowMilliseconds() - start;
	const QJsonObject entry = LodResultJson(job, result, state, elapsed);
	for (const QJsonValue& level : entry.value("levels").toArray())
	{
		const QJsonObject item = level.toObject();
		CryLog("Bridge Export Tool: LOD%d %s, %d triangles, ~%.0f m, %.0f ms %s", item.value("lod").toInt(), item.value("method").toString().toUtf8().constData(),
		       item.value("triangles").toInt(), item.value("est_distance_m").toDouble(), item.value("ms").toDouble(), item.value("error").toString().toUtf8().constData());
	}
	if (state == "failed")
		CryWarning(VALIDATOR_MODULE_EDITOR, VALIDATOR_WARNING, "Bridge Export Tool: LODs of %s failed: %s", job.request.sourceCgf.c_str(), result.error.c_str());
	else
		CryLog("Bridge Export Tool: LOD job of %s %s in %.0f ms %s", job.request.sourceCgf.c_str(), state.toUtf8().constData(), elapsed, result.error.c_str());
	// A failed pending job stays for the next start, like texture jobs; skipped ones are obsolete.
	if (!job.jobFile.isEmpty() && state != "failed")
		QFile::remove(job.jobFile);
	RecordLodResult(entry);
	g_lodJobRunning = false;
	if (!g_lodJobs.empty())
		QTimer::singleShot(0, []() { RunNextLodJob(); });
}

//! Parses options["lods"] text into a request for an absolute .cgf path. Returns false with an empty error when LODs
//! are switched off.
bool ParseLodRequest(const QString& cgfPath, const QByteArray& lodsJson, BridgeLod::SRequest& request, QString& error, QJsonArray& warnings)
{
	BridgeJson::SValue lods;
	string parseError;
	if (!BridgeJson::Parse(lodsJson.constData(), size_t(lodsJson.size()), lods, parseError))
	{
		error = "Bad LOD request: " + ToQt(parseError);
		return false;
	}
	std::vector<string> parseWarnings;
	string requestError;
	const bool parsed = BridgeLod::ParseRequest(lods, request, requestError, parseWarnings);
	for (const string& warning : parseWarnings)
		warnings.append(ToQt(warning));
	error = ToQt(requestError);
	request.sourceCgf = QtUtil::ToString(QDir::fromNativeSeparators(cgfPath));
	return parsed;
}

int QueueParsedLodJob(const BridgeLod::SRequest& request, const QString& origin, const QJsonArray& warnings, const QString& jobFile, qint64 cgfMtime)
{
	SLodJob job;
	job.id = g_nextLodJobId++;
	job.request = request;
	job.origin = origin;
	job.jobFile = jobFile;
	job.cgfMtime = cgfMtime;
	job.warnings = warnings;
	g_lodJobs.push_back(job);
	PublishLodQueue();
	QTimer::singleShot(0, []() { RunNextLodJob(); });
	return job.id;
}
// End of Code Modification - Bridge Export Tool LODs
} // namespace Private_BridgeImporter

QJsonObject CBridgeImporter::ImportProps(const QJsonObject& request, const std::vector<uint8>& blob)
{
	using namespace Private_BridgeImporter;
	const double start = NowMilliseconds();
	QJsonObject reply;
	QJsonObject timings;
	QJsonArray results;

	if (!GetIEditor()->IsDocumentReady())
	{
		reply["ok"] = false;
		reply["error"] = "No level is open in Sandbox.";
		return reply;
	}

	const QJsonObject options = request.value("options").toObject();
	const bool sendToScene = options.value("send_to_scene").toBool(true);
	const float distance = static_cast<float>(options.value("distance").toDouble(2.0));
	const bool placeNew = options.value("existing").toString() == "place_new";
	const bool convertTextures = options.value("convert_textures").toBool(true);
	const bool replaceMaterial = options.value("always_replace_material").toBool(false);
	// Code Modification - Bridge Export Tool Layer: Level organization option from the DCC Settings tab (off places in the current layer).
	const bool useLayers = options.value("organize_layers").toBool(false);
	const QString batchLayer = options.value("batch_layer").toString().trimmed();
	// End of Code Modification - Bridge Export Tool Layer

	double meshMs = 0.0, compileMs = 0.0, materialMs = 0.0, saveMs = 0.0, placeMs = 0.0;
	bool anyError = false;
	{
		// Everything placed by one request is one undo step.
		CUndo undo("Bridge Export Tool: Place");
		// Code Modification - Bridge Export Tool Shared Compile: Grouping, meshes, material file, texture copies and collision
		// come from _Shared/BridgeCompile, the same code the Resource Compiler converter runs when no Sandbox is open. The
		// request header is read once more as plain JSON for it (the header is small; the streams are not copied).
		BridgeJson::SValue header;
		{
			string parseError;
			const QByteArray headerText = QJsonDocument(request).toJson(QJsonDocument::Compact);
			if (!BridgeJson::Parse(headerText.constData(), size_t(headerText.size()), header, parseError))
			{
				reply["ok"] = false;
				reply["error"] = "Bad request header: " + ToQt(parseError);
				return reply;
			}
		}
		const CollisionGen::SCollisionParams collisionSettings = BridgeCompile::ReadCollisionParams(header["options"]);
		const string targetFolderText = BridgeCompile::TargetFolder(header["options"]);
		// Code Modification - Bridge Export Tool LODs: Read once per request; the same levels apply to every asset sent.
		BridgeLod::SRequest lodRequest;
		QString lodError;
		QJsonArray lodWarnings;
		bool lodsEnabled = false;
		{
			std::vector<string> parseWarnings;
			string parseError;
			lodsEnabled = BridgeLod::ParseRequest(header["options"]["lods"], lodRequest, parseError, parseWarnings);
			lodError = ToQt(parseError);
			for (const string& warning : parseWarnings)
				lodWarnings.append(ToQt(warning));
		}
		// End of Code Modification - Bridge Export Tool LODs
		for (const BridgeCompile::SAssetPlan& plan : BridgeCompile::PlanAssets(header["objects"], targetFolderText))
		{
			const QString assetName = ToQt(plan.name);
			const QString guid = ToQt((*plan.parts.front())["guid"].AsString(plan.name.c_str()));
			QJsonObject result;
			QJsonArray warnings;
			result["name"] = assetName;

			const QString gameFolder = ToQt(plan.gameFolder);
			const QString folder = QDir(AssetsDir()).filePath(gameFolder);
			QDir().mkpath(folder);
			const QString cgfGamePath = ToQt(plan.cgfGamePath);
			const QString mtlGamePath = ToQt(plan.mtlGamePath);
			const QString cgfPath = QDir(AssetsDir()).filePath(cgfGamePath);
			const QString mtlPath = QDir(AssetsDir()).filePath(mtlGamePath + ".mtl");
			const int materialCount = int(plan.materials.size());

			// Geometry: every part is compiled on its own; one failing part fails the asset.
			double stepStart = NowMilliseconds();
			std::vector<CMesh> meshes(plan.parts.size());
			QString error;
			int vertices = 0, triangles = 0;
			for (size_t p = 0; p < plan.parts.size() && error.isEmpty(); ++p)
			{
				BridgeCompile::SMeshStats meshStats;
				string meshError;
				if (BridgeCompile::BuildMesh(*plan.parts[p], blob.data(), blob.size(), std::max(1, materialCount), plan.materialRemaps[p], meshes[p], meshStats, meshError))
				{
					compileMs += meshStats.compileMilliseconds;
					vertices += meshStats.vertices;
					triangles += meshStats.triangles;
				}
				else
				{
					error = plan.parts.size() > 1 ? QString("%1: %2").arg(ToQt((*plan.parts[p])["name"].AsString()), ToQt(meshError)) : ToQt(meshError);
				}
			}
			if (!error.isEmpty())
			{
				result["ok"] = false;
				result["error"] = error;
				results.append(result);
				anyError = true;
				continue;
			}
			meshMs += NowMilliseconds() - stepStart;
			result["vertices"] = vertices;
			result["triangles"] = triangles;
			result["parts"] = static_cast<int>(plan.parts.size());

			// Material: a file the engine side already has is never overwritten silently.
			stepStart = NowMilliseconds();
			const bool materialExists = QFileInfo::exists(mtlPath);
			if (materialExists && replaceMaterial)
			{
				const QString backupFolder = QDir(folder).filePath("_bridge_backup");
				QDir().mkpath(backupFolder);
				const QString backup = QDir(backupFolder).filePath(QString("%1_backup_%2.mtl").arg(assetName, QDateTime::currentDateTime().toString("dd-MM-yyyy_HHmmss")));
				QFile::copy(mtlPath, backup);
				result["material_backup"] = backup;
			}
			if (!materialExists || replaceMaterial)
			{
				XmlNodeRef root = gEnv->pSystem->CreateXmlNode("Material");
				BridgeCompile::FillMaterialXml(root, plan.materials);
				if (!root->saveToFile(mtlPath.toUtf8().constData()))
					warnings.append(QString("Could not write the material file %1.").arg(mtlPath));
			}
			else
			{
				warnings.append("Engine material already exists; kept as is (use Replace to overwrite it with a backup).");
			}
			int copiedTextures = 0;
			if (convertTextures)
			{
				std::vector<string> copyWarnings;
				copiedTextures = BridgeCompile::CopyTextures(plan.materials, folder.toUtf8().constData(), copyWarnings);
				for (const string& warning : copyWarnings)
					warnings.append(ToQt(warning));
			}
			result["textures_copied"] = copiedTextures;
			CMaterial* pEditorMaterial = GetIEditor()->GetMaterialManager()->LoadMaterial(QtUtil::ToString(mtlGamePath), false);
			if (pEditorMaterial && (!materialExists || replaceMaterial))
			{
				pEditorMaterial->Reload();
			}
			materialMs += NowMilliseconds() - stepStart;

			// CGF = one part per DCC object plus its collision parts. The brush loads it from disk, and the level needs it
			// to save.
			stepStart = NowMilliseconds();
			IStatObj* pObject = gEnv->p3DEngine->CreateStatObj();
			pObject->AddRef();
			pObject->FreeIndexedMesh();
			if (pEditorMaterial)
				pObject->SetMaterial(pEditorMaterial->GetMatInfo());
			AABB assetBounds(AABB::RESET);
			QJsonArray collisionReport;
			for (size_t p = 0; p < plan.parts.size(); ++p)
			{
				const QString partName = ToQt(plan.partNames[p]);
				IStatObj* pPart = gEnv->p3DEngine->CreateStatObj();
				IIndexedMesh* pIndexedMesh = pPart->GetIndexedMesh(true);
				pIndexedMesh->SetMesh(meshes[p]);
				pIndexedMesh->CalcBBox();
				pPart->SetBBoxMin(meshes[p].m_bbox.min);
				pPart->SetBBoxMax(meshes[p].m_bbox.max);
				assetBounds.Add(meshes[p].m_bbox);
				if (pEditorMaterial)
					pPart->SetMaterial(pEditorMaterial->GetMatInfo());
				pPart->Invalidate(false);
				pPart->SetGeoName(plan.partNames[p].c_str());
				const int slot = pObject->GetSubObjectCount();
				IStatObj::SSubObject& subObject = pObject->AddSubObject(pPart);
				subObject.name = plan.partNames[p];
				subObject.nType = STATIC_SUB_OBJECT_MESH;
				subObject.nParent = -1;
				subObject.localTM.SetIdentity();
				subObject.tm.SetIdentity();

				QJsonObject partReport;
				partReport["part"] = partName;
				QJsonArray partWarnings;
				const std::vector<phys_geometry*> proxies = BuildCollision(*plan.parts[p], blob, collisionSettings, partReport, partWarnings);
				for (phys_geometry* pPhys : proxies)
					CollisionGen::AddCollisionPart(pObject, pPhys, slot);
				for (const QJsonValue& warning : partWarnings)
					warnings.append(QString("%1: %2").arg(partName, warning.toString()));
				collisionReport.append(partReport);
			}
			pObject->SetBBoxMin(assetBounds.min);
			pObject->SetBBoxMax(assetBounds.max);
			result["collision_mode"] = ToQt(header["options"]["collision"]["mode"].AsString("convex"));
			result["collision"] = collisionReport;
			const bool saved = pObject->SaveToCGF(cgfPath.toUtf8().constData());
			pObject->Release();
			// End of Code Modification - Bridge Export Tool Shared Compile
			if (!saved)
			{
				result["ok"] = false;
				result["error"] = QString("Could not write %1.").arg(cgfPath);
				results.append(result);
				anyError = true;
				continue;
			}
			// Instances already in the level pick up the new geometry.
			if (IStatObj* pLoaded = gEnv->p3DEngine->FindStatObjectByFilename(cgfGamePath.toUtf8().constData()))
			{
				pLoaded->Refresh(FRO_GEOMETRY | FRO_FORCERELOAD);
				result["refreshed_instances"] = true;
			}
			saveMs += NowMilliseconds() - stepStart;
			result["cgf"] = cgfPath;
			result["mtl"] = mtlPath;

			// Placement.
			stepStart = NowMilliseconds();
			CBaseObject* pExisting = nullptr;
			auto placed = g_placedObjects.find(guid);
			if (!placeNew && placed != g_placedObjects.end())
				pExisting = GetIEditor()->GetObjectManager()->FindObject(placed->second);
			if (pExisting)
			{
				result["placed"] = false;
				result["updated"] = true;
				result["object"] = QString::fromUtf8(pExisting->GetName().c_str());
				// Code Modification - Bridge Export Tool Collision: The refreshed geometry brings new collision; re-create the physics.
				if (IRenderNode* pNode = pExisting->GetEngineNode())
				{
					pNode->Dephysicalize();
					pNode->Physicalize(true);
				}
				// End of Code Modification - Bridge Export Tool Collision
			}
			else if (sendToScene)
			{
				QString rule;
				const Vec3 position = FindPlacement(distance, rule);
				CBaseObject* pBrush = GetIEditor()->GetObjectManager()->NewObject("Brush", nullptr, QtUtil::ToString(cgfGamePath));
				if (pBrush)
				{
					// Code Modification - Bridge Export Tool Layer: Keep everything the bridge places in its own layer so it is easy to find, hide or delete.
					if (IObjectLayer* pLayer = useLayers ? GetBridgeLayer(batchLayer) : nullptr)
					{
						pBrush->SetLayer(pLayer);
						result["layer"] = QString::fromUtf8(pLayer->GetFullName().c_str());
					}
					// End of Code Modification - Bridge Export Tool Layer
					pBrush->SetPos(position);
					pBrush->SetName(QtUtil::ToString(assetName));
					if (pEditorMaterial)
						pBrush->SetMaterial(pEditorMaterial);
					// Code Modification - Bridge Export Tool LODs: The per-object distance scale is the only LOD distance the engine
					// stores (asset files cannot hold one per level). Set as the brush property so it is saved and undone with the
					// placement; objects this send did not place are left alone.
					if (lodsEnabled && lodRequest.lodRatio >= 0 && pBrush->GetVarObject())
					{
						if (IVariable* pRatio = pBrush->GetVarObject()->FindVariable("LodRatio"))
						{
							pRatio->Set(lodRequest.lodRatio);
							result["lod_ratio"] = lodRequest.lodRatio;
						}
					}
					// End of Code Modification - Bridge Export Tool LODs
					g_placedObjects[guid] = pBrush->GetId();
					result["placed"] = true;
					result["object"] = QString::fromUtf8(pBrush->GetName().c_str());
					result["placement_rule"] = rule;
					result["position"] = QJsonArray { position.x, position.y, position.z };
				}
				else
				{
					warnings.append("The brush could not be created (is a layer selected and editable?).");
					result["placed"] = false;
				}
			}
			placeMs += NowMilliseconds() - stepStart;

			if (convertTextures && materialCount > 0)
				QueueTextureJob(folder, mtlGamePath, assetName);
			// Code Modification - Bridge Export Tool LODs: Queued after the texture job, which runs first, and built after the
			// reply; the DCC follows it with "lod_status". LODs off leaves the reply exactly as before.
			if (lodsEnabled)
			{
				BridgeLod::SRequest assetRequest = lodRequest;
				assetRequest.sourceCgf = QtUtil::ToString(QDir::fromNativeSeparators(cgfPath));
				const int job = QueueParsedLodJob(assetRequest, "send", lodWarnings, QString(), 0);
				result["lods"] = QJsonObject { { "state", "queued" }, { "job", job }, { "levels", int(assetRequest.levels.size()) }, { "warnings", lodWarnings } };
			}
			else if (!lodError.isEmpty())
			{
				result["lods"] = QJsonObject { { "state", "failed" }, { "error", lodError } };
			}
			// End of Code Modification - Bridge Export Tool LODs

			result["ok"] = true;
			result["warnings"] = warnings;
			results.append(result);
		}
	}

	timings["mesh_build_ms"] = meshMs - compileMs;
	timings["mesh_compile_ms"] = compileMs;
	timings["material_ms"] = materialMs;
	timings["cgf_save_ms"] = saveMs;
	timings["place_ms"] = placeMs;
	timings["editor_total_ms"] = NowMilliseconds() - start;
	if (request.contains("client_timings"))
		timings["client"] = request.value("client_timings");
	reply["ok"] = !anyError;
	reply["results"] = results;
	reply["timings"] = timings;
	return reply;
}

// Code Modification - Bridge Export Tool Offline Compile: Job files are written by the DCC side after the Resource
// Compiler succeeded: %LOCALAPPDATA%/BridgeExportTool/pending/*.json with "assets", "folder", "mtl" and "asset".
void CBridgeImporter::RunPendingTextureJobs()
{
	using namespace Private_BridgeImporter;
	const QString local = QString::fromLocal8Bit(qgetenv("LOCALAPPDATA"));
	if (local.isEmpty())
		return;
	QDir pending(QDir(local).filePath("BridgeExportTool/pending"));
	const QString assets = QDir::cleanPath(AssetsDir());
	int queued = 0;
	for (const QFileInfo& jobFile : pending.entryInfoList({ "*.json" }, QDir::Files, QDir::Time | QDir::Reversed))
	{
		// Code Modification - Bridge Export Tool LODs: LOD jobs share the folder; they run after textures (RunPendingLodJobs).
		if (jobFile.fileName().endsWith(".lodjob.json", Qt::CaseInsensitive))
			continue;
		// End of Code Modification - Bridge Export Tool LODs
		QFile file(jobFile.absoluteFilePath());
		if (!file.open(QIODevice::ReadOnly))
			continue;
		const QJsonObject job = QJsonDocument::fromJson(file.readAll()).object();
		file.close();
		if (QDir::cleanPath(QDir::fromNativeSeparators(job.value("assets").toString())).compare(assets, Qt::CaseInsensitive) != 0)
			continue;
		const QString folder = QDir::fromNativeSeparators(job.value("folder").toString());
		if (QDir(folder).exists())
		{
			// The job file is removed by the job itself once conversion and linking succeed.
			QueueTextureJob(folder, job.value("mtl").toString(), job.value("asset").toString(), jobFile.absoluteFilePath());
			++queued;
		}
		else
		{
			QFile::remove(jobFile.absoluteFilePath()); // the model was deleted since the export
		}
	}
	if (queued)
		CryLog("Bridge Export Tool: converting textures of %d model(s) exported while Sandbox was closed", queued);
}
// End of Code Modification - Bridge Export Tool Offline Compile

// Code Modification - Bridge Export Tool LODs: Public entry points of the LOD queue (see BridgeImporter.h).
int CBridgeImporter::QueueLodJob(const QString& cgfPath, const QByteArray& lodsJson, const QString& origin, QString& error,
                                 QJsonArray* pWarnings, const QString& jobFile, qint64 cgfMtime)
{
	using namespace Private_BridgeImporter;
	BridgeLod::SRequest request;
	QJsonArray warnings;
	if (!ParseLodRequest(cgfPath, lodsJson, request, error, warnings))
	{
		if (error.isEmpty())
			error = "LODs are switched off in this request.";
		return -1;
	}
	if (pWarnings)
		*pWarnings = warnings;
	return QueueParsedLodJob(request, origin, warnings, jobFile, cgfMtime);
}

void CBridgeImporter::RunLodJobs()
{
	Private_BridgeImporter::RunNextLodJob();
}

void CBridgeImporter::RunPendingLodJobs()
{
	using namespace Private_BridgeImporter;
	const QString local = QString::fromLocal8Bit(qgetenv("LOCALAPPDATA"));
	if (local.isEmpty())
		return;
	QDir pending(QDir(local).filePath("BridgeExportTool/pending"));
	const QString assets = QDir::cleanPath(AssetsDir());
	int queued = 0;
	for (const QFileInfo& jobFile : pending.entryInfoList({ "*.lodjob.json" }, QDir::Files, QDir::Time | QDir::Reversed))
	{
		// A job already in the queue (start-up scan followed by "run_pending_lods") is not queued twice.
		bool alreadyQueued = false;
		for (const SLodJob& job : g_lodJobs)
			alreadyQueued = alreadyQueued || job.jobFile.compare(jobFile.absoluteFilePath(), Qt::CaseInsensitive) == 0;
		if (alreadyQueued)
			continue;
		QFile file(jobFile.absoluteFilePath());
		if (!file.open(QIODevice::ReadOnly))
			continue;
		const QJsonObject job = QJsonDocument::fromJson(file.readAll()).object();
		file.close();
		// Jobs of other projects wait for their own Sandbox.
		if (QDir::cleanPath(QDir::fromNativeSeparators(job.value("assets").toString())).compare(assets, Qt::CaseInsensitive) != 0)
			continue;
		const QString cgf = QDir::fromNativeSeparators(job.value("cgf").toString());
		if (!QFileInfo::exists(cgf))
		{
			QFile::remove(jobFile.absoluteFilePath()); // the model was deleted since the export
			continue;
		}
		QString error;
		const QByteArray lods = QJsonDocument(job.value("lods").toObject()).toJson(QJsonDocument::Compact);
		if (QueueLodJob(cgf, lods, "pending", error, nullptr, jobFile.absoluteFilePath(), static_cast<qint64>(job.value("cgfMtime").toDouble())) < 0)
		{
			CryWarning(VALIDATOR_MODULE_EDITOR, VALIDATOR_WARNING, "Bridge Export Tool: pending LOD job %s is invalid: %s", jobFile.fileName().toUtf8().constData(), error.toUtf8().constData());
			QFile::remove(jobFile.absoluteFilePath());
			continue;
		}
		++queued;
	}
	if (queued)
		CryLog("Bridge Export Tool: building LODs of %d model(s) exported while Sandbox was closed", queued);
}

QString CBridgeImporter::AddLods(const QString& cgf, const QByteArray& lodsJson)
{
	using namespace Private_BridgeImporter;
	QJsonObject reply;
	QString path = QDir::fromNativeSeparators(cgf.trimmed());
	if (!QFileInfo(path).isAbsolute())
		path = QDir(AssetsDir()).filePath(path);
	path = QDir::cleanPath(path);
	if (!QFileInfo::exists(path))
	{
		reply["ok"] = false;
		reply["error"] = QString("Send this object first: %1 does not exist.").arg(QDir::toNativeSeparators(path));
		return QString::fromUtf8(QJsonDocument(reply).toJson(QJsonDocument::Compact));
	}
	// "Add LODs to sent model" always means on, whatever the stored checkbox says.
	QJsonObject lods = QJsonDocument::fromJson(lodsJson).object();
	if (!lods.contains("enabled"))
		lods["enabled"] = true;
	QString error;
	QJsonArray warnings;
	const int job = QueueLodJob(path, QJsonDocument(lods).toJson(QJsonDocument::Compact), "add_lods", error, &warnings);
	reply["ok"] = job >= 0;
	reply["cgf"] = path;
	if (job >= 0)
	{
		reply["state"] = "queued";
		reply["job"] = job;
		reply["warnings"] = warnings;
	}
	else
	{
		reply["error"] = error;
	}
	return QString::fromUtf8(QJsonDocument(reply).toJson(QJsonDocument::Compact));
}

QString CBridgeImporter::GetLodStatusJson()
{
	using namespace Private_BridgeImporter;
	std::lock_guard<std::mutex> lock(g_lodStatusMutex);
	QJsonObject status;
	status["ok"] = true;
	status["busy"] = !g_lodCurrent.isEmpty();
	status["queued"] = g_lodQueuedCount;
	status["current"] = g_lodCurrent;
	status["jobs"] = g_lodHistory;
	return QString::fromUtf8(QJsonDocument(status).toJson(QJsonDocument::Compact));
}
// End of Code Modification - Bridge Export Tool LODs

QString CBridgeImporter::ImportPackage(const QString& packagePath)
{
	// Debug package: 4 byte header length, JSON header, then the same binary block the shared memory would hold.
	QFile file(packagePath);
	QJsonObject reply;
	if (!file.open(QIODevice::ReadOnly))
	{
		reply["ok"] = false;
		reply["error"] = QString("Could not open %1.").arg(packagePath);
		return QString::fromUtf8(QJsonDocument(reply).toJson(QJsonDocument::Compact));
	}
	const QByteArray bytes = file.readAll();
	uint32 headerSize = 0;
	if (bytes.size() >= 4)
		memcpy(&headerSize, bytes.constData(), 4);
	if (bytes.size() < 4 || static_cast<int>(headerSize) > bytes.size() - 4)
	{
		reply["ok"] = false;
		reply["error"] = "Not a bridge debug package.";
		return QString::fromUtf8(QJsonDocument(reply).toJson(QJsonDocument::Compact));
	}
	const QJsonObject request = QJsonDocument::fromJson(bytes.mid(4, headerSize)).object();
	const QByteArray payload = bytes.mid(4 + headerSize);
	std::vector<uint8> blob(payload.begin(), payload.end());
	reply = ImportProps(request, blob);
	CBridgeServer::Get().SetLastTimings(reply.value("timings").toObject());
	return QString::fromUtf8(QJsonDocument(reply).toJson(QJsonDocument::Compact));
}
// End of Code Modification - Bridge Export Tool Import
