// Copyright 2016-2021 Crytek GmbH / Crytek Group. All rights reserved.
#include <StdAfx.h>
#include "TextureAssetType.h"

#include <Util/Image.h>
#include <Util/ImageTIF.h>
#include <Util/ImageUtil.h>
#include <AssetSystem/Asset.h>
#include <AssetSystem/AssetEditor.h>
#include <AssetSystem/AssetManager.h>
#include <AssetSystem/Browser/AssetBrowser.h>
#include <Menu/AbstractMenu.h>
#include <PathUtils.h>
#include <CryCore/ToolsHelpers/ResourceCompilerHelper.h>
#include <CryRenderer/IImage.h>
#include <CrySystem/IConsole.h>
#include <QAction>
#include <QCheckBox>
#include <QCryptographicHash>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QMessageBox>
#include <QProgressDialog>
#include <QSaveFile>
#include <QTemporaryDir>
#include <QTemporaryFile>

REGISTER_ASSET_TYPE(CTextureType)

namespace Private_TextureType
{

static bool CallRcWithUserDialog(const string& filename, const string& options = "")
{	
	const CResourceCompilerHelper::ERcExePath path = CResourceCompilerHelper::eRcExePath_editor;
	const auto result = CResourceCompilerHelper::CallResourceCompiler(
	  filename.c_str(),
	  options.c_str(),
	  nullptr,
	  false, // may show window?
	  path,
	  true,  // silent?
	  false); // no user dialog?
	if (result != CResourceCompilerHelper::eRcCallResult_success)
	{
		return false;
	}
	return true;
}

// Code Modification - Texture Source Recovery: Recover a missing editable source and keep the DDS payloads available for rollback.
static bool CanRecoverSource(const CAsset& asset)
{
	if (asset.IsImmutable() || asset.GetFilesCount() == 0 || *asset.GetFile(0) == '%'
	    || CAssetManager::GetInstance()->IsScanning())
		return false;

	const QDir root(QtUtil::ToQString(PathUtil::GetGameProjectAssetsPath()));
	const QString data = QString::fromUtf8(asset.GetFile(0));
	return data.endsWith(".dds", Qt::CaseInsensitive)
	       && (!asset.HasSourceFile() || !QFileInfo::exists(root.filePath(QString::fromUtf8(asset.GetSourceFile()))))
	       && !QFileInfo::exists(root.filePath(data.left(data.size() - 4) + ".tif"));
}

static QDir RecoveryBackup(const QDir& root, const char* data)
{
	// Keep backups out of the project's asset scan and runtime packages.
	const auto key = QDir::fromNativeSeparators(root.absoluteFilePath(QString::fromUtf8(data))).toCaseFolded().toUtf8();
	return QDir(QDir(QtUtil::GetAppDataFolder()).filePath("TextureRecovery/" + QCryptographicHash::hash(key, QCryptographicHash::Sha256).toHex()));
}

static QByteArray PayloadHash(const QFileInfo& payload)
{
	if (!payload.isFile() || payload.isSymLink())
		return {};
	QFile file(payload.absoluteFilePath());
	QCryptographicHash hash(QCryptographicHash::Sha256);
	return file.open(QIODevice::ReadOnly) && hash.addData(&file) ? hash.result().toHex() : QByteArray();
}

static QFileInfoList DdsPayloads(const QDir& directory, const QString& name)
{
	auto files = directory.entryInfoList({ name, name + ".*" }, QDir::Files | QDir::Hidden);
	files.erase(std::remove_if(files.begin(), files.end(), [&name](const QFileInfo& file)
	{
		if (file.fileName().compare(name, Qt::CaseInsensitive) == 0)
			return false;
		QString tail = file.fileName().mid(name.size() + 1);
		if (tail.compare("a", Qt::CaseInsensitive) == 0)
			return false;
		if (tail.endsWith('a', Qt::CaseInsensitive))
			tail.chop(1);
		return tail.isEmpty() || std::any_of(tail.begin(), tail.end(), [](QChar c) { return c < '0' || c > '9'; });
	}), files.end());
	return files;
}

static QByteArray PayloadManifest(const QFileInfoList& files)
{
	QByteArray manifest;
	for (const auto& file : files)
	{
		const auto hash = PayloadHash(file);
		if (hash.isEmpty())
			return {};
		manifest += hash + ' ' + file.fileName().toUtf8() + '\n';
	}
	return manifest;
}

static QByteArray ReadManifest(const QDir& directory)
{
	QFile file(directory.filePath("manifest.txt"));
	return file.open(QIODevice::ReadOnly) ? file.readAll() : QByteArray();
}

static bool CopyPayload(const QString& sourcePath, QIODevice& destination)
{
	QFile source(sourcePath);
	if (!source.open(QIODevice::ReadOnly))
		return false;
	QByteArray buffer(1024 * 1024, Qt::Uninitialized);
	qint64 bytes;
	while ((bytes = source.read(buffer.data(), buffer.size())) > 0)
	{
		if (destination.write(buffer.constData(), bytes) != bytes)
			return false;
	}
	return bytes == 0;
}

static bool ReplacePayload(const QString& source, const QString& destination)
{
	QSaveFile replacement(destination);
	return replacement.open(QIODevice::WriteOnly) && CopyPayload(source, replacement) && replacement.commit();
}

static QString RestorePayloads(const CAsset& asset)
{
	if (asset.IsImmutable() || !asset.GetFilesCount() || CAssetManager::GetInstance()->IsScanning())
		return QObject::tr("This texture cannot be changed right now.");
	const auto& data = asset.GetFile(0);
	const QDir root(QtUtil::ToQString(PathUtil::GetGameProjectAssetsPath()));
	const QFileInfo dds(root.filePath(QString::fromUtf8(data)));
	const auto directory = dds.dir();
	const QString assetRoot = QFileInfo(root.absolutePath()).canonicalFilePath();
	const QString physicalDirectory = QFileInfo(directory.absolutePath()).canonicalFilePath();
	if (*data == '%' || assetRoot.isEmpty() || dds.suffix().compare("dds", Qt::CaseInsensitive) != 0
	    || (physicalDirectory != assetRoot && !physicalDirectory.startsWith(assetRoot + '/', Qt::CaseInsensitive)))
		return QObject::tr("The texture must be inside the writable project asset root.");

	const auto backup = RecoveryBackup(root, data);
	const auto saved = DdsPayloads(backup, dds.fileName());
	const auto manifest = PayloadManifest(saved);
	if (manifest.isEmpty() || manifest != ReadManifest(backup) || !QFileInfo(backup.filePath(dds.fileName())).isFile())
		return QObject::tr("The DDS backup is incomplete or has changed.");

	const auto current = DdsPayloads(directory, dds.fileName());
	if (manifest == PayloadManifest(current))
		return {};

	QTemporaryDir rollback(backup.absolutePath() + "-rollback-XXXXXX");
	if (!rollback.isValid())
		return QObject::tr("Could not create the DDS rollback workspace.");
	for (const auto& file : current)
	{
		if (!QFileInfo(backup.filePath(file.fileName())).isFile())
			return QObject::tr("Current DDS has additional stream files. Restore was stopped to preserve them.");
		if (file.isSymLink() || !QFile::copy(file.absoluteFilePath(), rollback.filePath(file.fileName())))
			return QObject::tr("Could not secure the current DDS for rollback.");
	}
	QStringList replaced;
	for (const auto& file : saved)
	{
		const QString name = file.fileName();
		if (ReplacePayload(file.absoluteFilePath(), directory.filePath(name)))
		{
			replaced << name;
			continue;
		}
		bool rolledBack = true;
		for (const auto& entry : replaced)
		{
			const QString previous = rollback.filePath(entry);
			const QString destination = directory.filePath(entry);
			const bool restored = QFileInfo::exists(previous) ? ReplacePayload(previous, destination) : QFile::remove(destination);
			rolledBack = restored && rolledBack;
		}
		if (rolledBack)
			return QObject::tr("Could not restore %1. The previous DDS files were restored.").arg(name);
		rollback.setAutoRemove(false);
		return QObject::tr("DDS restore and rollback were interrupted. The previous files are available at %1.").arg(rollback.path());
	}
	return {};
}

static bool SecureBackup(const QDir& backup, const QFileInfoList& files, const QString& name)
{
	const auto manifest = PayloadManifest(files);
	if (manifest.isEmpty() || !std::any_of(files.begin(), files.end(), [&name](const QFileInfo& file)
	{
		return file.fileName().compare(name, Qt::CaseInsensitive) == 0;
	}))
		return false;
	if (backup.exists())
		return manifest == ReadManifest(backup) && manifest == PayloadManifest(DdsPayloads(backup, name));

	const QFileInfo location(backup.absolutePath());
	auto parent = location.dir();
	if (!parent.mkpath("."))
		return false;
	QTemporaryDir staging(parent.filePath("pending-XXXXXX"));
	if (!staging.isValid())
		return false;
	for (const auto& file : files)
	{
		if (!QFile::copy(file.absoluteFilePath(), staging.filePath(file.fileName())))
			return false;
	}
	QFile index(staging.filePath("manifest.txt"));
	if (manifest != PayloadManifest(DdsPayloads(QDir(staging.path()), name))
	    || !index.open(QIODevice::WriteOnly) || index.write(manifest) != manifest.size() || !index.flush())
		return false;
	index.close();
	return parent.rename(QFileInfo(staging.path()).fileName(), location.fileName());
}

// Code Modification - Texture Conversion Cleanup: Remove the active payload set only after its backup and TIFF are committed.
static QString RemoveDdsPayloads(const QDir& directory, const QDir& backup, const QString& name)
{
	const auto files = DdsPayloads(directory, name);
	const auto manifest = PayloadManifest(files);
	if (manifest.isEmpty() || manifest != ReadManifest(backup) || manifest != PayloadManifest(DdsPayloads(backup, name)))
		return QObject::tr("TIFF created, but the DDS payloads changed or their backup could not be verified.");

	QTemporaryDir pending(directory.filePath(".dds-removal-XXXXXX"));
	if (!pending.isValid())
		return QObject::tr("TIFF created, but DDS removal could not be staged.");

	QDir staged(pending.path());
	QStringList moved;
	for (const auto& file : files)
	{
		const auto path = file.absoluteFilePath();
		if (staged.rename(path, file.fileName()))
		{
			moved << file.fileName();
			continue;
		}
		bool restored = true;
		for (const auto& entry : moved)
			restored = staged.rename(entry, directory.filePath(entry)) && restored;
		if (restored)
			return QObject::tr("TIFF created, but DDS files could not be removed and were kept.");
		pending.setAutoRemove(false);
		return QObject::tr("TIFF created, but DDS removal was interrupted. The verified backup can restore the original files.");
	}
	return {};
}
// End of Code Modification - Texture Conversion Cleanup

static QString RecoverSource(const CAsset& asset, bool removeDds, QString& removalWarning)
{
	if (!CanRecoverSource(asset))
		return QObject::tr("An editable source already exists or this texture cannot be changed.");

	const QDir root(QtUtil::ToQString(PathUtil::GetGameProjectAssetsPath()));
	const QFileInfo dds(root.filePath(QString::fromUtf8(asset.GetFile(0))));
	const QString assetRoot = QFileInfo(root.absolutePath()).canonicalFilePath();
	if (assetRoot.isEmpty() || !dds.isFile() || dds.isSymLink() || !dds.canonicalFilePath().startsWith(assetRoot + '/', Qt::CaseInsensitive))
		return QObject::tr("The DDS must be a local file inside the project asset root.");

	const QFileInfo metadata(root.filePath(QString::fromUtf8(asset.GetMetadataFile())));
	if (!metadata.isFile() || !metadata.isWritable() || metadata.isSymLink()
	    || !metadata.canonicalFilePath().startsWith(assetRoot + '/', Qt::CaseInsensitive)
	    || metadata.dir().canonicalPath() != dds.dir().canonicalPath())
		return QObject::tr("The texture needs writable metadata beside its DDS.");

	const string dataPath = asset.GetFile(0);
	const auto diskPath = dds.absoluteFilePath().toUtf8();
	const _smart_ptr<IImageFile> info = GetIEditor()->GetRenderer()->EF_LoadImage(diskPath.constData(), FIM_SUPPRESS_DOWNSCALING);
	if (!info || info->mfGet_NumSides() != 1 || info->mfGet_depth() != 1)
		return QObject::tr("Only supported 2D DDS textures can be recovered.");
	switch (info->mfGetFormat())
	{
	case eTF_R8G8B8A8:
	case eTF_BC1:
	case eTF_BC2:
	case eTF_BC3:
	case eTF_BC4U:
	case eTF_BC5U:
	case eTF_BC5S:
	case eTF_BC7:
		break;
	default:
		return QObject::tr("This DDS pixel format requires a dedicated recovery path.");
	}

	CImageEx image;
	if (!CImageUtil::LoadFullResolutionDds(diskPath.constData(), image) || !image.IsValid())
		return QObject::tr("The DDS could not be decoded.");

	const QString base = dds.completeBaseName();
	const auto suffix = [&base](const char* value) { return base.endsWith(QLatin1String(value), Qt::CaseInsensitive); };
	const bool normal = (info->mfGet_Flags() & FIM_NORMALMAP) || suffix("_ddn") || suffix("_ddna");
	const bool bc5 = info->mfGetFormat() == eTF_BC5U || info->mfGetFormat() == eTF_BC5S;
	const bool displacement = suffix("_displ");
	const bool alpha = displacement || image.HasAlphaChannel() || (info->mfGet_Flags() & FIM_HAS_ATTACHED_ALPHA);
	const char* preset = "Albedo";
	if (normal)
		preset = alpha ? "NormalsWithSmoothness" : "Normals";
	else if (displacement)
		preset = "Displacement";
	else if (suffix("_spec"))
		preset = alpha ? "ReflectanceWithSmoothness_Legacy" : "Reflectance";
	else if (alpha)
		preset = "AlbedoWithGenericAlpha";

	const int channels = alpha ? 4 : 3;
	const size_t count = static_cast<size_t>(image.GetWidth()) * image.GetHeight();
	const auto* input = reinterpret_cast<const uint8*>(image.GetData());
	std::vector<uint8> pixels(count * channels);
	for (size_t i = 0; i < count; ++i)
	{
		const auto* src = input + i * 4;
		auto* dst = pixels.data() + i * channels;
		std::copy_n(src, channels, dst);
		if (normal && bc5)
		{
			const float x = src[0] * (2.0f / 255.0f) - 1.0f;
			const float y = src[1] * (2.0f / 255.0f) - 1.0f;
			dst[2] = static_cast<uint8>(clamp_tpl(sqrtf(max(0.0f, 1.0f - x*x - y*y)) * 127.5f + 127.5f, 0.0f, 255.0f));
		}
		if (displacement)
			dst[3] = src[0];
	}

	QTemporaryDir workspace;
	if (!workspace.isValid())
		return QObject::tr("Could not create a recovery workspace.");
	const QString sourceName = base + ".tif";
	const QString stagedSource = workspace.filePath(sourceName);
	const string stagedPath = QtUtil::ToString(stagedSource);
	CImageEx roundTrip;
	if (!CImageTIF().SaveRAW(stagedPath, pixels.data(), image.GetWidth(), image.GetHeight(), 1, channels, false, preset)
	    || !CImageTIF().Load(stagedPath, roundTrip) || roundTrip.GetWidth() != image.GetWidth() || roundTrip.GetHeight() != image.GetHeight())
		return QObject::tr("The generated TIFF failed to load with the expected dimensions.");

	const auto* readback = reinterpret_cast<const uint8*>(roundTrip.GetData());
	for (size_t i = 0; i < count; ++i)
	{
		if (!std::equal(pixels.data() + i * channels, pixels.data() + (i + 1) * channels, readback + i * 4))
			return QObject::tr("The generated TIFF failed channel validation.");
	}
	const string options = string().Format("/targetroot=\"%s\" /preset=%s /refresh /nomsgbox", QtUtil::ToString(workspace.path()).c_str(), preset);
	const auto result = CResourceCompilerHelper::CallResourceCompiler(stagedPath.c_str(), options.c_str(), nullptr, false,
		CResourceCompilerHelper::eRcExePath_editor, true, true);
	if (result != CResourceCompilerHelper::eRcCallResult_success || QFileInfo(workspace.filePath(base + ".dds")).size() <= 0)
		return QObject::tr("The Resource Compiler did not produce a test DDS for this TIFF.");

	const QDir directory = dds.dir();
	const auto backup = RecoveryBackup(root, dataPath);
	if (!SecureBackup(backup, DdsPayloads(directory, dds.fileName()), dds.fileName()))
		return QObject::tr("Could not secure a complete backup for %1.").arg(dds.fileName());

	// Update only the source attribute. The asset monitor merges the file using the original GUID and type.
	const auto node = GetISystem()->LoadXmlFromFile(metadata.absoluteFilePath().toUtf8().constData());
	if (!node || !node->isTag("AssetMetadata"))
		return QObject::tr("Could not read the current texture metadata.");
	node->setAttr("source", sourceName.toUtf8().constData());
	const auto xml = node->getXML();
	QSaveFile metadataUpdate(metadata.absoluteFilePath());
	if (!metadataUpdate.open(QIODevice::WriteOnly) || metadataUpdate.write(xml.c_str(), xml.length()) != xml.length())
		return QObject::tr("Could not stage the recovered source reference.");

	QTemporaryFile published(directory.filePath(".texture-recovery-XXXXXX"));
	if (!published.open() || !CopyPayload(stagedSource, published) || !published.flush())
		return QObject::tr("Could not stage the recovered TIFF beside the DDS.");
	published.close();
	if (!published.rename(directory.filePath(sourceName)))
		return QObject::tr("Could not publish the recovered TIFF. The DDS backups were preserved.");
	if (!metadataUpdate.commit())
		return QObject::tr("Could not save the recovered source reference. The DDS backups were preserved.");
	published.setAutoRemove(false);
	// Code Modification - Texture Conversion Cleanup: Apply the DDS policy chosen before conversion.
	if (removeDds)
		removalWarning = RemoveDdsPayloads(directory, backup, dds.fileName());
	return {};
}

static void RecoverSources(const QStringList& requestedPaths)
{
	// Code Modification - Texture Conversion Confirmation: Resolve the full selection before asking, then apply one policy to the operation.
	QStringList metadataPaths;
	for (const auto& metadata : requestedPaths)
	{
		const auto* asset = CAssetManager::GetInstance()->FindAssetForMetadata(QtUtil::ToString(metadata));
		if (asset && CanRecoverSource(*asset))
			metadataPaths << metadata;
	}

	const auto title = QObject::tr("Convert to TIFF");
	if (metadataPaths.isEmpty())
	{
		QMessageBox::information(nullptr, title, QObject::tr("No editable DDS textures with missing source files were found."));
		return;
	}

	bool removeDds = true;
	const auto* confirmation = gEnv->pConsole->GetCVar("ed_ConfirmTextureConversion");
	if (!confirmation || confirmation->GetIVal() != 0)
	{
		QString message = QObject::tr("Convert %n DDS texture(s) to TIFF?", nullptr, metadataPaths.size());
		const int skipped = requestedPaths.size() - metadataPaths.size();
		if (skipped > 0)
			message += "\n\n" + QObject::tr("%n texture(s) with an existing source or read-only data will be skipped.", nullptr, skipped);

		QMessageBox prompt(QMessageBox::Question, title, message, QMessageBox::Yes | QMessageBox::No);
		prompt.setDefaultButton(QMessageBox::No);
		auto* removeOption = new QCheckBox(QObject::tr("Remove DDS files from the asset folder after conversion"), &prompt);
		removeOption->setChecked(removeDds);
		prompt.setCheckBox(removeOption);
		prompt.setInformativeText(QObject::tr("A verified backup is kept in either case. Clear the checkbox to keep the DDS files in the asset folder too."));
		if (prompt.exec() != QMessageBox::Yes)
			return;
		removeDds = removeOption->isChecked();
	}
	// End of Code Modification - Texture Conversion Confirmation

	QProgressDialog progress(QObject::tr("Recovering texture sources"), QObject::tr("Cancel"), 0, metadataPaths.size());
	progress.setWindowModality(Qt::ApplicationModal);
	progress.setMinimumDuration(0);
	QStringList failures;
	int completed = 0;
	for (int i = 0; i < metadataPaths.size(); ++i)
	{
		progress.setValue(i);
		QCoreApplication::processEvents();
		if (progress.wasCanceled())
			break;
		const auto& metadata = metadataPaths[i];
		progress.setLabelText(metadata);
		const CAssetPtr asset = CAssetManager::GetInstance()->FindAssetForMetadata(QtUtil::ToString(metadata));
		QString removalWarning;
		QString error = asset ? RecoverSource(*asset, removeDds, removalWarning) : QObject::tr("The asset is no longer available.");
		if (error.isEmpty())
		{
			++completed;
			error = removalWarning;
		}
		if (!error.isEmpty())
		{
			failures << metadata + ": " + error;
			CryWarning(VALIDATOR_MODULE_EDITOR, VALIDATOR_WARNING, "Texture recovery: %s", failures.back().toUtf8().constData());
		}
	}
	progress.close();
	QMessageBox::information(nullptr, title,
		QObject::tr("Converted %1 of %2 textures.").arg(completed).arg(metadataPaths.size())
		+ (failures.isEmpty() ? QString() : "\n\n" + failures.mid(0, 10).join('\n')));
}

static void AddFolderRecovery(CAbstractMenu& menu, const std::vector<string>& folders)
{
	auto* manager = CAssetManager::GetInstance();
	if (manager->IsScanning())
		return;
	QStringList prefixes;
	for (const auto& folder : folders)
	{
		const auto path = QDir::fromNativeSeparators(QtUtil::ToQString(folder));
		if (!path.startsWith('%'))
			prefixes << (path.isEmpty() || path.endsWith('/') ? path : path + '/');
	}
	if (prefixes.isEmpty())
		return;

	// Code Modification - Texture Conversion Menu: Name the operation consistently in the File and context menus.
	auto* action = menu.CreateAction(QObject::tr("Convert to TIFF in Folders"), menu.GetNextEmptySection());
	QObject::connect(action, &QAction::triggered, [prefixes]()
	{
		auto* manager = CAssetManager::GetInstance();
		if (manager->IsScanning())
			return;

		const auto* textureType = manager->FindAssetType("Texture");
		const auto textures = manager->GetAssetsFromDirectory("", [&prefixes, textureType](const CAsset* asset)
		{
			if (asset->GetType() != textureType)
				return false;
			const auto metadata = QDir::fromNativeSeparators(QString::fromUtf8(asset->GetMetadataFile()));
			return std::any_of(prefixes.begin(), prefixes.end(), [&metadata](const QString& prefix)
			{
				return prefix.isEmpty() || metadata.startsWith(prefix, Qt::CaseInsensitive);
			});
		});
		QStringList paths;
		for (const auto& texture : textures)
			paths << QString::fromUtf8(texture->GetMetadataFile());
		RecoverSources(paths);
	});
}
// End of Code Modification - Texture Source Recovery

} // namespace Private_TextureType

// Code Modification - Texture Source Recovery: Keep the browser independent of the concrete texture asset type.
CTextureType::CTextureType()
{
	CAssetBrowser::s_signalFolderRecoveryMenu.Connect(&Private_TextureType::AddFolderRecovery, reinterpret_cast<uintptr_t>(this));
}

CTextureType::~CTextureType()
{
	CAssetBrowser::s_signalFolderRecoveryMenu.DisconnectById(reinterpret_cast<uintptr_t>(this));
}
// End of Code Modification - Texture Source Recovery

 // Detail attributes.
CItemModelAttribute CTextureType::s_widthAttribute("Width", &Attributes::s_intAttributeType, CItemModelAttribute::StartHidden);
CItemModelAttribute CTextureType::s_heightAttribute("Height", &Attributes::s_intAttributeType, CItemModelAttribute::StartHidden);
CItemModelAttribute CTextureType::s_mipCountAttribute("Mip count", &Attributes::s_intAttributeType, CItemModelAttribute::StartHidden);
CItemModelAttribute CTextureType::s_parentAssetAttribute("Parent", &Attributes::s_stringAttributeType, CItemModelAttribute::StartHidden);

CryIcon CTextureType::GetIconInternal() const
{
	return CryIcon("icons:common/assets_texture.ico");
}

void CTextureType::GenerateThumbnail(const CAsset* pAsset) const
{
	CRY_ASSERT(0 < pAsset->GetFilesCount());
	if (1 > pAsset->GetFilesCount())
		return;

	const char* textureFileName = pAsset->GetFile(0);
	if (!textureFileName || !*textureFileName)
		return;

	CImageEx image;
	CImageUtil::LoadImage(textureFileName, image);
	if (!image.IsValid())
		return;

	CImageEx preview;
	int width = min(image.GetWidth(), ASSET_THUMBNAIL_SIZE);
	int height = min(image.GetHeight(), ASSET_THUMBNAIL_SIZE);

	preview.Allocate(width, height);
	preview.Fill(0);
	CImageUtil::ScaleToFit(image, preview);
	preview.SwapRedAndBlue();

	const string thumbnailFileName = PathUtil::Make(PathUtil::GetGameProjectAssetsPath(), pAsset->GetThumbnailPath());

	QDir().mkpath(QtUtil::ToQString(PathUtil::GetPathWithoutFilename(thumbnailFileName)));
	QImage thumbnail = QImage((const uchar*)preview.GetData(), width, height, QImage::Format_ARGB32);
	thumbnail.save(QtUtil::ToQString(thumbnailFileName), "PNG");
}

QWidget* CTextureType::CreateBigInfoWidget(const CAsset* pAsset) const
{
	CRY_ASSERT(0 < pAsset->GetFilesCount());
	if (1 > pAsset->GetFilesCount())
		return nullptr;

	const char* textureFileName = pAsset->GetFile(0);
	if (!textureFileName || !*textureFileName)
		return nullptr;

	CImageEx image;
	CImageUtil::LoadImage(textureFileName, image);
	if (!image.IsValid())
		return nullptr;

	image.SwapRedAndBlue();

	QImage image2 = QImage((const uchar*)image.GetData(), image.GetWidth(), image.GetHeight(), QImage::Format_ARGB32);

	auto label = new QLabel();
	label->setPixmap(QPixmap::fromImage(image2));
	return label;
}

CAssetEditor* CTextureType::Edit(CAsset* pAsset) const
{
	// Editing a texture type presents a special case, as it does not return an asset editor.
	// Instead, we present the modal dialog of the RC.  In the future, this should be changed, and
	// a properly integrated editor should exist in the Sandbox.

	using namespace Private_TextureType;

	if (!pAsset->GetSourceFile() || !*pAsset->GetSourceFile())
	{
		CryWarning(VALIDATOR_MODULE_EDITOR, VALIDATOR_WARNING, "Unable to edit %s. No source file.", pAsset->GetName());
		return nullptr;
	}

	CRY_ASSERT(pAsset && pAsset->GetType() && pAsset->GetType()->GetTypeName() == "Texture");

	// A texture can have as a source different file formats than tif, so we check first if 
	// by any chance the source isn't editable asset itself
	CAsset* potentialAsset = CAssetManager::GetInstance()->FindAssetForFile(pAsset->GetSourceFile());
	if (potentialAsset && strcmp(potentialAsset->GetType()->GetTypeName(), "SubstanceInstance") == 0)
	{
		return CAssetEditor::OpenAssetForEdit("Substance Instance Editor", potentialAsset);
	}
	
	if (!GetISystem()->GetIPak()->IsFileExist(pAsset->GetSourceFile()))
	{
		CryWarning(VALIDATOR_MODULE_EDITOR, VALIDATOR_WARNING, "Unable to edit %s. The source file not found: %s.", pAsset->GetName(), pAsset->GetSourceFile());
		return nullptr;
	}

	// A texture asset references a data file of type DDS and a source file of type TIF.
	// We want to call the RC on the TIF, as it stores the user settings.

	const string absTifFilePath = PathUtil::Make(PathUtil::GetGameProjectAssetsPath(), pAsset->GetSourceFile());
	CallRcWithUserDialog(absTifFilePath);

	return nullptr;
}

void CTextureType::AppendContextMenuActions(const std::vector<CAsset*>& assets, CAbstractMenu* pMenu) const
{
	// Code Modification - Texture Conversion Menu: Keep the action available for multi-selection and explain ineligible sources when invoked.
	QStringList recoveryPaths;
	const int recoverySection = pMenu->FindSectionByName("Texture Source Recovery");
	if (recoverySection != CAbstractMenu::eSections_Default)
	{
		for (const auto* asset : assets)
		{
			if (asset)
				recoveryPaths << QString::fromUtf8(asset->GetMetadataFile());
		}
	}
	if (!recoveryPaths.isEmpty())
	{
		// Code Modification - Texture Conversion Menu: Match the format conversion shown to the user.
		auto* recover = pMenu->CreateAction(QObject::tr("Convert to TIFF"), recoverySection);
		QObject::connect(recover, &QAction::triggered, [recoveryPaths]() { Private_TextureType::RecoverSources(recoveryPaths); });
	}
	if (recoverySection != CAbstractMenu::eSections_Default && assets.size() == 1 && assets.front()->GetFilesCount()
	    && !assets.front()->IsImmutable())
	{
		const QDir root(QtUtil::ToQString(PathUtil::GetGameProjectAssetsPath()));
		const auto backup = Private_TextureType::RecoveryBackup(root, assets.front()->GetFile(0));
		if (QFileInfo::exists(backup.filePath("manifest.txt")))
		{
			const string metadata = assets.front()->GetMetadataFile();
			auto* restore = pMenu->CreateAction(QObject::tr("Restore Original DDS Payloads"), recoverySection);
			QObject::connect(restore, &QAction::triggered, [metadata]()
			{
				const auto title = QObject::tr("Restore Original DDS Payloads");
				if (QMessageBox::question(nullptr, title, QObject::tr("Replace the current DDS payloads with the verified backup? The TIFF source is kept.")) != QMessageBox::Yes)
					return;
				const CAssetPtr asset = CAssetManager::GetInstance()->FindAssetForMetadata(metadata);
				const auto error = asset ? Private_TextureType::RestorePayloads(*asset) : QObject::tr("The asset is no longer available.");
				if (error.isEmpty())
					QMessageBox::information(nullptr, title, QObject::tr("The original DDS payloads are available in the project."));
				else
					QMessageBox::warning(nullptr, title, error);
			});
		}
	}
	// End of Code Modification - Texture Source Recovery

	if (assets.size() != 1)
	{
		return;
	}

	const CAsset* const pAsset = assets.front();
	const string parentAssetFilename = pAsset->GetDetailValue("parent");
	if (parentAssetFilename.empty())
	{
		return;
	}

	const string parentAssetPath = PathUtil::Make(pAsset->GetFolder(), parentAssetFilename);
	const CAsset* const pParentAsset = GetIEditor()->GetAssetManager()->FindAssetForFile(parentAssetPath);
	if (!pParentAsset)
	{
		return;
	}

	const QString parentAssetName = QtUtil::ToQString(pParentAsset->GetName());

	CAbstractMenu* const pSubMenu = pMenu->CreateMenu(QString("%1 (%2)").arg(QObject::tr("Parent"), QtUtil::ToQString(pParentAsset->GetType()->GetUiTypeName())));

	QAction* pAction = pSubMenu->CreateAction(QString("%1 '%2'").arg(QObject::tr("Go to"), parentAssetName));
	QObject::connect(pAction, &QAction::triggered, [parentAssetPath]()
	{
		GetIEditor()->ExecuteCommand("asset.show_in_browser '%s'", parentAssetPath.c_str());
	});

	pAction = pSubMenu->CreateAction(QString("%1 '%2'").arg(QObject::tr("Open"), parentAssetName));
	QObject::connect(pAction, &QAction::triggered, [parentAssetPath]()
	{
		GetIEditor()->ExecuteCommand("asset.edit '%s'", parentAssetPath.c_str());
	});
}

std::vector<CItemModelAttribute*> CTextureType::GetDetails() const
{
	return
	{
		&s_widthAttribute,
		&s_heightAttribute,
		&s_mipCountAttribute,
		&s_parentAssetAttribute
	};
}

QVariant CTextureType::GetDetailValue(const CAsset * pAsset, const CItemModelAttribute * pDetail) const
{
	static const std::pair<CItemModelAttribute*, const char*> attributes[]
	{
		{ &s_widthAttribute, "width" },
		{ &s_heightAttribute , "height" },
		{ &s_mipCountAttribute, "mipCount" }
	};

	if (pDetail == &s_parentAssetAttribute)
	{
		return GetVariantFromDetail(PathUtil::GetFileName(pAsset->GetDetailValue("parent")), pDetail);
	}

	for( const auto& attr : attributes)
	{
		if (attr.first == pDetail)
		{
			return GetVariantFromDetail(pAsset->GetDetailValue(attr.second), pDetail);
		}
	}
	return QVariant();
}
