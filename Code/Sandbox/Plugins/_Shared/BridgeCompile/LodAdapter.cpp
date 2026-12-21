// Copyright 2026 Mazabodo. Custom addition to CRYENGINE 5.7.1, shared with the CRYENGINE community.
// Anyone interested is welcome to use and improve it.

// Code Modification - Bridge Export Tool LODs: Drives the LOD Generator backends (compiled into the Bridge Export Tool
// plugin by path) the way the LOD Generator window chains them: decimate or remesh or fit planes, unwrap and bake when
// the level needs its own textures, stage every file, then rename and reload. The window class itself is not used,
// because it owns UI state and runs heavy steps in a nested event loop that would let the pipe server re-enter.
#include "StdAfx.h"
#include "LodAdapter.h"

#include "MeshoptimizerBackend.h"
#include "VoxelRemeshBackend.h"
#include "XAtlasBackend.h"
#include "NormalTransferBackend.h"
#include "MaterialBakeBackend.h"
#include "BillboardBackend.h"
#include "LODGeneratorTasks.h"

#include <PathUtils.h>
#include <Cry3DEngine/I3DEngine.h>
#include <Cry3DEngine/IIndexedMesh.h>
#include <Cry3DEngine/IMaterial.h>
#include <Cry3DEngine/IStatObj.h>
#include <CrySystem/IConsole.h>

#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSet>

#include <chrono>
#include <map>

namespace BridgeLod
{
namespace
{
// Same padding the LOD Generator window uses by default for unwraps and bakes.
constexpr int kAtlasPadding = 5;

double NowMilliseconds()
{
	using namespace std::chrono;
	return duration<double, std::milli>(steady_clock::now().time_since_epoch()).count();
}

string ToCry(const QString& text) { return string(text.toUtf8().constData()); }

//! Triangles the object really holds: its own indexed mesh plus the visible mesh parts, which is what the backends
//! read. Falls back to the loader's count when the editor released the indexed meshes.
int CountTriangles(IStatObj* pObject)
{
	if (!pObject)
		return 0;
	int triangles = 0;
	if (IIndexedMesh* pMesh = pObject->GetIndexedMesh(false))
		triangles += pMesh->GetIndexCount() / 3;
	for (int i = 0; i < pObject->GetSubObjectCount(); ++i)
	{
		const IStatObj::SSubObject* pSub = pObject->GetSubObject(i);
		if (pSub && !pSub->bHidden && pSub->nType == STATIC_SUB_OBJECT_MESH && pSub->pStatObj)
		{
			if (IIndexedMesh* pMesh = pSub->pStatObj->GetIndexedMesh(false))
				triangles += pMesh->GetIndexCount() / 3;
		}
	}
	if (triangles == 0)
	{
		IStatObj::SStatistics statistics;
		pObject->GetStatistics(statistics);
		triangles = statistics.nIndices / 3;
	}
	return triangles;
}

//! Square root of the geometric-mean face area, as the engine stores it for LOD selection. A compound model keeps it
//! on its parts, so the first part that has one is used.
float LodDistanceOf(IStatObj* pObject)
{
	float distance = pObject ? pObject->GetLodDistance() : 0.0f;
	for (int i = 0; pObject && (distance <= 0.0f || distance >= FLT_MAX) && i < pObject->GetSubObjectCount(); ++i)
	{
		const IStatObj::SSubObject* pSub = pObject->GetSubObject(i);
		if (pSub && !pSub->bHidden && pSub->nType == STATIC_SUB_OBJECT_MESH && pSub->pStatObj)
			distance = pSub->pStatObj->GetLodDistance();
	}
	return distance > 0.0f && distance < FLT_MAX ? distance : 0.0f;
}

float FaceAreaTargetSize()
{
	ICVar* pVar = gEnv->pConsole ? gEnv->pConsole->GetCVar("e_LodFaceAreaTargetSize") : nullptr;
	return pVar ? pVar->GetFVal() : 0.005f;
}

//! Manifest of the files the bridge wrote for one model; only these are ever replaced or deleted, so LOD files made by
//! hand or by the LOD Generator survive a re-send.
//! Only names the bridge itself writes are accepted (<base>_lodN.cgf, <base>_lodN_baked.mtl next to the model, and
//! textures_lod/<base>_lodN_*): an edited or corrupted manifest can then never make a re-send delete another file.
bool IsOwnableFile(const QString& file, const QString& base)
{
	if (file.isEmpty() || file.contains("..") || file.contains('\\') || file.contains(':') || file.startsWith('/'))
		return false;
	const QString name = file.startsWith("textures_lod/", Qt::CaseInsensitive) ? file.mid(13) : file;
	return !name.contains('/') && name.startsWith(base + "_lod", Qt::CaseInsensitive);
}

QSet<QString> ReadOwnedFiles(const QString& manifestPath, const QString& base)
{
	QSet<QString> owned;
	QFile file(manifestPath);
	if (!file.open(QIODevice::ReadOnly))
		return owned;
	for (const QJsonValue& value : QJsonDocument::fromJson(file.readAll()).object().value("files").toArray())
	{
		if (IsOwnableFile(value.toString(), base))
			owned.insert(value.toString().toLower());
	}
	return owned;
}

//! After a failed run, files this run already wrote in place (baked .mtl and textures, LODs installed before the
//! failure) are added to the manifest, so the next run still treats them as its own instead of as hand-made files.
void AddOwnedFiles(const QString& manifestPath, const QStringList& written)
{
	if (written.isEmpty())
		return;
	QJsonObject manifest;
	{
		QFile file(manifestPath);
		if (file.open(QIODevice::ReadOnly))
			manifest = QJsonDocument::fromJson(file.readAll()).object();
	}
	QJsonArray files = manifest.value("files").toArray();
	QSet<QString> known;
	for (const QJsonValue& value : files)
		known.insert(value.toString().toLower());
	for (const QString& file : written)
	{
		if (!known.contains(file.toLower()))
		{
			files.append(file);
			known.insert(file.toLower());
		}
	}
	manifest["files"] = files;
	QFile file(manifestPath);
	if (file.open(QIODevice::WriteOnly | QIODevice::Truncate))
		file.write(QJsonDocument(manifest).toJson());
}

//! Baked textures of one level (textures_lod/<base>_lod<N>_*), written after startedAt.
QStringList CollectBakedTextures(const QDir& folder, const QString& base, int lod, const QDateTime& startedAt)
{
	QStringList files;
	const QDir textures(folder.filePath("textures_lod"));
	const QString prefix = QString("%1_lod%2_").arg(base).arg(lod);
	for (const QFileInfo& info : textures.entryInfoList({ prefix + "*" }, QDir::Files))
	{
		if (info.lastModified() >= startedAt.addSecs(-2))
			files.push_back("textures_lod/" + info.fileName());
	}
	return files;
}

struct SVoxelKey
{
	int resolution;
	int surface;
	bool operator<(const SVoxelKey& other) const { return resolution != other.resolution ? resolution < other.resolution : surface < other.surface; }
};

//! Builds one level in memory. pBakedMaterial receives the baked .mtl for levels that need their own textures.
bool BuildLevel(const SLevel& level, int lod, IStatObj* pLod0, int lod0Triangles, std::map<SVoxelKey, _smart_ptr<IStatObj>>& voxelCache,
                const QFileInfo& source, _smart_ptr<IStatObj>& pOutput, string& bakedMaterial, string& error)
{
	SMaterialBakeSettings bake;
	bake.lod = lod;
	bake.resolution = level.textureResolution;
	bake.padding = kAtlasPadding;
	bake.materialCount = level.materialCount;
	bake.sourceBaseName = ToCry(source.completeBaseName());
	bake.sourceDirectory = ToCry(source.absolutePath());
	bake.textureOutputDirectory = ToCry(QDir::toNativeSeparators(QDir(source.absolutePath()).filePath("textures_lod")));

	if (IsCardMethod(level.method))
	{
		SBillboardSettings settings;
		settings.mode = level.method == EMethod::Impostor ? EBillboardMode::Impostor : level.method == EMethod::CrossPlanes ? EBillboardMode::Planes : EBillboardMode::Cloud;
		settings.planeCount = level.planeCount;
		settings.fidelity = level.fidelity;
		settings.crossPlanes = level.crossPlanes;
		settings.resolution = level.textureResolution;
		settings.padding = kAtlasPadding;
		settings.bands = level.bands;
		settings.impostorColumns = level.impostorColumns;
		settings.impostorRows = level.impostorRows;
		settings.impostorCoverage = static_cast<EImpostorCoverage>(level.coverage);
		SBillboardResult planes;
		if (!CBillboardBackend().Generate(pLod0, settings, planes))
		{
			error = "Plane fitting failed: " + planes.errorMessage;
			return false;
		}
		// Plane levels need a bake: untextured planes, or an impostor showing its proxy, are useless in the level.
		bake.materialCount = 1;
		bake.projectionDistance = planes.projectionDistance;
		bake.extraStringGenMask = planes.extraStringGenMask;
		bake.publicParams = planes.publicParams;
		SMaterialBakeResult baked;
		if (!CMaterialBakeBackend().Generate(pLod0, planes.pBakeProxy ? planes.pBakeProxy : planes.pStatObj, bake, baked))
		{
			error = "Texture bake failed: " + baked.errorMessage;
			return false;
		}
		if (planes.pBakeProxy)
		{
			// An impostor bakes onto its per-view quads; the single runtime quad takes the same material.
			planes.pStatObj->SetMaterial(baked.pStatObj->GetMaterial());
			pOutput = planes.pStatObj;
		}
		else
		{
			pOutput = baked.pStatObj;
		}
		bakedMaterial = baked.materialPath;
		return true;
	}

	IStatObj* pSimplificationSource = pLod0;
	const bool voxel = level.method == EMethod::VoxelRemesh;
	if (voxel)
	{
		// One reconstruction per resolution and surface mode, shared by every voxel level that asks for it.
		const SVoxelKey key { level.voxelResolution, level.surfaceMode };
		auto cached = voxelCache.find(key);
		if (cached == voxelCache.end())
		{
			SVoxelRemeshSettings settings;
			settings.resolution = level.voxelResolution;
			settings.surfaceMode = level.surfaceMode == 1 ? EVoxelSurfaceMode::Solid : level.surfaceMode == 2 ? EVoxelSurfaceMode::Shell : EVoxelSurfaceMode::Auto;
			SVoxelRemeshResult remesh;
			if (!CVoxelRemeshBackend().Generate(pLod0, settings, remesh))
			{
				error = "Voxel remesh failed: " + remesh.errorMessage;
				return false;
			}
			cached = voxelCache.emplace(key, remesh.pStatObj).first;
		}
		pSimplificationSource = cached->second;
	}

	// Targets are measured against the cheaper of LOD0 and the remesh, as the LOD Generator does, so a percentage
	// never yields more triangles than that share of the authored model.
	const int simplificationTriangles = max(1, CountTriangles(pSimplificationSource));
	const int baseline = min(max(1, lod0Triangles), simplificationTriangles);
	const int desired = level.target == ETarget::Triangles ? level.triangles : max(1, int(baseline * level.percent * 0.01f + 0.5f));
	SMeshoptimizerSettings settings;
	settings.targetRatio = clamp_tpl(float(desired) / float(simplificationTriangles), 0.0001f, 1.0f);
	settings.maximumError = level.maxError;
	settings.normalWeight = 1.0f;
	settings.uvWeight = voxel ? 0.0f : 0.5f; // the remesh has no meaningful UVs yet
	settings.protectBorders = !voxel && level.protectBorders;
	SMeshoptimizerResult reduced;
	if (!CMeshoptimizerBackend().Generate(pSimplificationSource, settings, reduced))
	{
		error = "Reduction failed: " + reduced.errorMessage;
		return false;
	}
	if (!voxel)
	{
		if (level.transferNormals)
		{
			SNormalTransferResult transfer;
			if (!CNormalTransferBackend().Transfer(pLod0, reduced.pStatObj, transfer))
			{
				error = "Normal transfer failed: " + transfer.errorMessage;
				return false;
			}
		}
		pOutput = reduced.pStatObj; // keeps the LOD0 material
		return true;
	}

	// The remesh has no usable UVs or material: unwrap, optionally take LOD0 normals, then bake its own textures.
	SXAtlasSettings atlasSettings;
	atlasSettings.resolution = level.textureResolution;
	atlasSettings.padding = kAtlasPadding;
	atlasSettings.materialCount = level.materialCount;
	SXAtlasResult atlas;
	if (!CXAtlasBackend().Generate(reduced.pStatObj, atlasSettings, atlas))
	{
		error = "UV unwrap failed: " + atlas.errorMessage;
		return false;
	}
	if (level.transferNormals)
	{
		SNormalTransferResult transfer;
		if (!CNormalTransferBackend().Transfer(pLod0, atlas.pStatObj, transfer))
		{
			error = "Normal transfer failed: " + transfer.errorMessage;
			return false;
		}
	}
	SMaterialBakeResult baked;
	if (!CMaterialBakeBackend().Generate(pLod0, atlas.pStatObj, bake, baked))
	{
		error = "Texture bake failed: " + baked.errorMessage;
		return false;
	}
	pOutput = baked.pStatObj;
	bakedMaterial = baked.materialPath;
	return true;
}
} // namespace

bool Generate(const SRequest& request, SResult& result, const std::function<bool(float)>& progress)
{
	result = SResult();
	LODGeneratorTasks::ResetCancel();
	const QFileInfo source(QDir::fromNativeSeparators(QString::fromUtf8(request.sourceCgf.c_str())));
	if (!source.exists())
	{
		result.error = "The model file does not exist: " + request.sourceCgf;
		return false;
	}
	// The engine loads and names LODs by the asset-relative path; an absolute path outside the engine folder would
	// also break the material path, as in the LOD Generator.
	const QString assetsRoot = QDir::cleanPath(QDir::fromNativeSeparators(QString::fromUtf8(PathUtil::GetGameProjectAssetsPath().c_str()))) + "/";
	const QString absolutePath = source.absoluteFilePath();
	if (!absolutePath.startsWith(assetsRoot, Qt::CaseInsensitive))
	{
		result.error = "The model is not inside this project's assets folder: " + request.sourceCgf;
		return false;
	}
	const QString gamePath = absolutePath.mid(assetsRoot.length());
	if (gamePath.contains("_lod", Qt::CaseInsensitive))
	{
		result.error = "The engine refuses to load a model whose path contains \"_lod\" (reserved for LOD files). Rename the file or folder.";
		return false;
	}
	// Only the folder part: QFileInfo::path() of a model at the assets root is ".", which is not a dotted folder.
	if (gamePath.left(max(0, gamePath.lastIndexOf('/'))).contains('.'))
	{
		// CStatObj::MakeLodFileName cuts the path at its first '.', so LODs of such a model are never found.
		result.error = "A folder of the model path contains a '.', so the engine could not find its LOD files. Rename the folder.";
		return false;
	}
	_smart_ptr<IStatObj> pLod0 = gEnv->p3DEngine->LoadStatObj(ToCry(gamePath).c_str(), nullptr, nullptr, false);
	if (!pLod0 || pLod0->IsDefaultObject())
	{
		result.error = "The engine could not load " + ToCry(gamePath) + ".";
		return false;
	}

	const QDir folder = source.absoluteDir();
	const QString base = source.completeBaseName();
	const QString manifestPath = folder.filePath(base + ".bridgelods.json");
	const QSet<QString> previouslyOwned = ReadOwnedFiles(manifestPath, base);
	const QDateTime startedAt = QDateTime::currentDateTime();
	const int lod0Triangles = CountTriangles(pLod0);
	result.sourceTriangles = lod0Triangles;

	struct SStaged
	{
		int                  lod;
		QString              destination;
		QString              temporary;
		_smart_ptr<IStatObj> pObject;
	};
	std::vector<SStaged> staged;
	QStringList ownedFiles;
	QStringList bakedFiles; // written in place by the bakes, before anything is installed
	std::map<SVoxelKey, _smart_ptr<IStatObj>> voxelCache;
	const int count = int(request.levels.size());
	int previousTriangles = lod0Triangles;
	bool failed = false;
	for (int i = 0; i < count && !failed; ++i)
	{
		const SLevel& level = request.levels[i];
		const int lod = i + 1;
		SLevelResult levelResult;
		levelResult.lod = lod;
		levelResult.method = MethodKey(level.method);
		const QString fileName = QString("%1_lod%2.cgf").arg(base).arg(lod);
		const QString destination = folder.filePath(fileName);
		levelResult.cgf = ToCry(destination);
		if (progress && !progress(float(i) / float(max(1, count))))
		{
			result.error = "Cancelled.";
			failed = true;
			break;
		}
		if (QFileInfo::exists(destination) && !previouslyOwned.contains(fileName.toLower()) && !request.replaceExisting)
		{
			// A LOD made by hand or by the LOD Generator: keep it; the chain stays contiguous because the file exists.
			levelResult.skipped = true;
			levelResult.error = "Kept the existing file, which the Bridge Export Tool did not write (tick Replace existing LOD files to replace it).";
			result.warnings.push_back(string().Format("LOD%d: ", lod) + levelResult.error);
			result.levels.push_back(levelResult);
			continue;
		}
		const double levelStart = NowMilliseconds();
		_smart_ptr<IStatObj> pOutput;
		string bakedMaterial, error;
		if (!BuildLevel(level, lod, pLod0, lod0Triangles, voxelCache, source, pOutput, bakedMaterial, error) || !pOutput)
		{
			levelResult.error = error.empty() ? string("No geometry was produced.") : error;
			result.levels.push_back(levelResult);
			result.error = string().Format("LOD%d: ", lod) + levelResult.error;
			failed = true;
			break;
		}
		levelResult.triangles = CountTriangles(pOutput);
		// Low-poly models with many UV seams or open borders often cannot shed triangles within Max error; the file is
		// still written so the chain stays contiguous, but the user is told why the level is not cheaper.
		if (!IsCardMethod(level.method) && levelResult.triangles >= previousTriangles)
		{
			result.warnings.push_back(string().Format("LOD%d kept %d triangles (no fewer than the level before): the target was not reached within "
			                                          "Max error. Raise Max error or turn off Protect borders.", lod, levelResult.triangles));
		}
		previousTriangles = min(previousTriangles, levelResult.triangles);
		if (!bakedMaterial.empty())
		{
			levelResult.mtl = bakedMaterial;
			QStringList levelBaked;
			levelBaked.push_back(QFileInfo(QString::fromUtf8(bakedMaterial.c_str())).fileName());
			levelBaked.append(CollectBakedTextures(folder, base, lod, startedAt));
			bakedFiles.append(levelBaked);
			ownedFiles.append(levelBaked);
		}
		const QString temporary = folder.filePath(QString(".%1_lod%2.bridge_tmp.cgf").arg(base).arg(lod));
		QFile::remove(temporary);
		if (!pOutput->SaveToCGF(temporary.toUtf8().constData()))
		{
			levelResult.error = "Could not write " + ToCry(temporary) + ".";
			result.levels.push_back(levelResult);
			result.error = string().Format("LOD%d: ", lod) + levelResult.error;
			failed = true;
			break;
		}
		levelResult.milliseconds = float(NowMilliseconds() - levelStart);
		staged.push_back({ lod, destination, temporary, pOutput });
		ownedFiles.push_back(fileName);
		result.levels.push_back(levelResult);
	}
	if (failed)
	{
		// No LOD file is installed after a failure, so a broken run never leaves half a chain.
		for (const SStaged& entry : staged)
			QFile::remove(entry.temporary);
		AddOwnedFiles(manifestPath, bakedFiles);
		return false;
	}

	QStringList installed;
	for (size_t i = 0; i < staged.size(); ++i)
	{
		const SStaged& entry = staged[i];
		const bool removed = !QFileInfo::exists(entry.destination) || QFile::remove(entry.destination);
		if (!removed || !QFile::rename(entry.temporary, entry.destination))
		{
			result.error = removed ? string().Format("Could not install LOD%d.", entry.lod)
			                       : string().Format("Could not replace LOD%d (the file is locked or read-only).", entry.lod);
			// The remaining staged files are dropped; the levels already installed and the baked files stay owned.
			for (size_t j = i; j < staged.size(); ++j)
				QFile::remove(staged[j].temporary);
			installed.append(bakedFiles);
			AddOwnedFiles(manifestPath, installed);
			return false;
		}
		installed.push_back(QFileInfo(entry.destination).fileName());
	}

	// Files of an earlier, longer or differently baked chain that this run did not write again. Only manifest-listed
	// files are removed, so a hand-made LOD or a LOD Generator texture with the same base name is never touched.
	QSet<QString> nowOwned;
	for (const QString& file : ownedFiles)
		nowOwned.insert(file.toLower());
	for (const QString& file : previouslyOwned)
	{
		if (nowOwned.contains(file))
			continue;
		const QString path = folder.filePath(file);
		if (QFileInfo::exists(path) && QFile::remove(path))
			result.removed.push_back(ToCry(path));
	}

	// The cached LOD0 owns every <name>_lodN object: reloading it picks up the new chain for every placed instance.
	pLod0->Refresh(FRO_GEOMETRY | FRO_FORCERELOAD);
	for (const SStaged& entry : staged)
	{
		IStatObj* pRuntimeLod = pLod0->GetLodObject(entry.lod, false);
		if (pRuntimeLod && entry.pObject->GetMaterial())
			pRuntimeLod->SetMaterial(entry.pObject->GetMaterial());
	}
	const float lodDistance = LodDistanceOf(pLod0);
	const float targetSize = FaceAreaTargetSize();
	for (SLevelResult& level : result.levels)
		level.estDistance = EstimateSwitchDistance(lodDistance, level.lod, request.lodRatio, targetSize);

	QJsonObject manifest;
	manifest["source"] = source.fileName();
	manifest["written"] = QDateTime::currentDateTime().toString(Qt::ISODate);
	manifest["preset"] = QString::fromUtf8(request.preset.c_str());
	manifest["source_triangles"] = lod0Triangles;
	QJsonArray levels;
	for (const SLevelResult& level : result.levels)
	{
		QJsonObject entry;
		entry["lod"] = level.lod;
		entry["method"] = QString::fromUtf8(level.method.c_str());
		entry["cgf"] = QFileInfo(QString::fromUtf8(level.cgf.c_str())).fileName();
		entry["mtl"] = level.mtl.empty() ? QString() : QFileInfo(QString::fromUtf8(level.mtl.c_str())).fileName();
		entry["triangles"] = level.triangles;
		entry["skipped"] = level.skipped;
		levels.append(entry);
	}
	manifest["levels"] = levels;
	QJsonArray files;
	for (const QString& file : ownedFiles)
		files.append(file);
	manifest["files"] = files;
	QFile manifestFile(manifestPath);
	if (manifestFile.open(QIODevice::WriteOnly | QIODevice::Truncate))
	{
		manifestFile.write(QJsonDocument(manifest).toJson());
		result.manifest = ToCry(manifestPath);
	}
	else
	{
		result.warnings.push_back("Could not write the LOD manifest " + ToCry(manifestPath) + ".");
	}
	if (progress)
		progress(1.0f);
	result.ok = true;
	return true;
}
} // namespace BridgeLod
// End of Code Modification - Bridge Export Tool LODs
