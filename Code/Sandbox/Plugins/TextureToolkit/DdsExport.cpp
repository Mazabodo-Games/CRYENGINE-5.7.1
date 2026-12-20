// Copyright 2026 Mazabodo. Custom addition to CRYENGINE 5.7.1, shared with the CRYENGINE community.
// Anyone interested is welcome to use and improve it.

// Code Modification - Texture Toolkit DDS Export: Turn compiled textures, also from packages, into editable TIFFs.
#include "StdAfx.h"
#include "DdsExport.h"
#include "ImageIo.h"

#include <AssetSystem/TextureSourceDecode.h>
#include <PathUtils.h>
#include <QtUtil.h>
#include <CrySystem/File/CryFile.h>
#include <CrySystem/File/ICryPak.h>

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QObject>
#include <QTemporaryDir>

#include <vector>

namespace TextureToolkit
{
namespace Private_DdsExport
{
//! Highest split mip index a compiled texture can use as a file suffix.
const int kMaxSplitFiles = 31;

struct STarget
{
	QString     path;
	const char* preset;
	SImage      image;
};

bool IsLooseFile(const QString& path)
{
	const QFileInfo info(path);
	return info.isAbsolute() && info.isFile();
}

bool PayloadExists(const QString& path, bool loose)
{
	return loose ? QFileInfo(path).isFile() : gEnv->pCryPak->IsFileExist(path.toUtf8().constData());
}

//! Copies a loose file, or reads it through the engine file system so that package content works too.
bool CopyPayload(const QString& source, const QString& destination, bool loose)
{
	if (loose)
		return QFile::copy(source, destination);

	CCryFile input;
	if (!input.Open(source.toUtf8().constData(), "rb"))
		return false;
	const size_t size = input.GetLength();
	std::vector<char> data(size);
	if (size == 0 || input.ReadRaw(data.data(), size) != size)
		return false;
	QFile output(destination);
	return output.open(QIODevice::WriteOnly) && output.write(data.data(), static_cast<qint64>(size)) == static_cast<qint64>(size) && output.flush();
}

//! The decoder runs on a private copy: loading a DDS in place lets the engine recompile it from a newer
//! TIFF beside it, and this export must never change the source.
bool StageDds(const QString& source, bool loose, const QString& folder, QString& stagedDds, QString& error)
{
	const QString name = QFileInfo(source).fileName();
	const QString directory = source.left(source.size() - name.size());
	QStringList names{ name, name + ".a" };
	for (int i = 1; i <= kMaxSplitFiles; ++i)
		names << name + '.' + QString::number(i) << name + '.' + QString::number(i) + 'a';

	for (const QString& file : names)
	{
		if (file != name && !PayloadExists(directory + file, loose))
			continue;
		if (!CopyPayload(directory + file, QDir(folder).filePath(file), loose))
		{
			error = QObject::tr("Could not read %1.").arg(directory + file);
			return false;
		}
	}
	stagedDds = QDir(folder).filePath(name);
	return true;
}

SImage MakeImage(const TextureSourceDecode::SDecodedTexture& decoded, int firstChannel, int channels)
{
	SImage image;
	image.width = decoded.width;
	image.height = decoded.height;
	image.channels = channels;
	image.sourceBits = 8;
	const size_t count = static_cast<size_t>(decoded.width) * decoded.height;
	image.data.resize(count * channels);
	for (size_t i = 0; i < count; ++i)
	{
		for (int c = 0; c < channels; ++c)
			image.data[i * channels + c] = static_cast<uint16_t>(decoded.pixels[i * decoded.channels + firstChannel + c] * 257);
	}
	return image;
}

QString RemoveSuffix(const QString& stem, const char* suffix)
{
	const QLatin1String value(suffix);
	return stem.endsWith(value, Qt::CaseInsensitive) ? stem.left(stem.size() - value.size()) : stem;
}
}

CDdsExportBatch::CDdsExportBatch()
	: m_operation(QtUtil::ToQString(PathUtil::GetGameProjectAssetsPath()))
{
}

bool CDdsExportBatch::Commit(QString& error)
{
	return m_operation.Commit(error);
}

SDdsExportResult ExportDds(const QString& ddsPath, const SDdsExportOptions& options)
{
	CDdsExportBatch batch;
	SDdsExportResult result = batch.Export(ddsPath, options);
	QString error;
	if (!batch.Commit(error) && result.error.isEmpty())
		result.error = error;
	return result;
}

SDdsExportResult CDdsExportBatch::Export(const QString& ddsPath, const SDdsExportOptions& options)
{
	using namespace Private_DdsExport;

	SDdsExportResult result;
	QString source = QDir::fromNativeSeparators(ddsPath.trimmed());
	if (source.endsWith(".cryasset", Qt::CaseInsensitive))
		source.chop(9);
	result.source = source;
	if (!source.endsWith(".dds", Qt::CaseInsensitive))
	{
		result.error = QObject::tr("Only .dds files can be exported: %1").arg(ddsPath);
		return result;
	}

	// Game relative names refer to the project asset folder first and to the packages after that.
	const QDir assets(QDir::fromNativeSeparators(QtUtil::ToQString(PathUtil::GetGameProjectAssetsPath())));
	if (QFileInfo(source).isRelative() && !source.startsWith('%') && QFileInfo(assets.filePath(source)).isFile())
		source = assets.filePath(source);
	const bool loose = IsLooseFile(source);
	if (!loose)
	{
		if (QFileInfo(source).isAbsolute())
		{
			const QString relative = assets.relativeFilePath(source);
			if (!relative.startsWith("..") && QFileInfo(relative).isRelative())
				source = relative;
		}
		if (!gEnv->pCryPak->IsFileExist(source.toUtf8().constData()))
		{
			result.error = QObject::tr("The DDS does not exist: %1").arg(ddsPath);
			return result;
		}
	}
	result.source = source;

	QString folder = QDir::fromNativeSeparators(options.outputFolder.trimmed());
	if (folder.isEmpty())
	{
		if (!loose)
		{
			result.error = QObject::tr("This texture is inside a package. Choose an output folder.");
			return result;
		}
		folder = QFileInfo(source).absolutePath();
	}
	else if (QFileInfo(folder).isRelative())
	{
		folder = assets.filePath(folder);
	}

	QTemporaryDir workspace;
	QString staged;
	if (!workspace.isValid())
	{
		result.error = QObject::tr("Could not create a temporary folder.");
		return result;
	}
	if (!StageDds(source, loose, workspace.path(), staged, result.error))
		return result;

	TextureSourceDecode::SDecodedTexture decoded;
	result.error = TextureSourceDecode::DecodeDds(staged.toUtf8().constData(), decoded);
	if (!result.error.isEmpty())
		return result;

	const QString stem = QFileInfo(source).completeBaseName();
	const auto target = [&folder](const QString& name) { return QDir(folder).filePath(name + ".tif"); };
	std::vector<STarget> targets;
	if (options.splitChannels && decoded.isNormalMap && decoded.channels == 4)
	{
		const QString base = RemoveSuffix(RemoveSuffix(stem, "_ddna"), "_ddn");
		targets.push_back({ target(base + "_normal"), "Normals", MakeImage(decoded, 0, 3) });
		targets.push_back({ target(base + "_gloss"), "Greyscale", MakeImage(decoded, 3, 1) });
	}
	else if (options.splitChannels && decoded.isDisplacement)
	{
		targets.push_back({ target(RemoveSuffix(stem, "_displ") + "_height"), "Greyscale", MakeImage(decoded, 3, 1) });
	}
	else
	{
		targets.push_back({ target(stem), decoded.preset, MakeImage(decoded, 0, decoded.channels) });
	}

	// Check every output before writing any, so a split never ends up half replaced.
	if (!options.overwrite)
	{
		for (const STarget& entry : targets)
		{
			if (QFileInfo::exists(entry.path))
			{
				result.error = QObject::tr("The output already exists: %1").arg(entry.path);
				return result;
			}
		}
	}
	if (!QDir().mkpath(folder))
	{
		result.error = QObject::tr("Could not create the output folder: %1").arg(folder);
		return result;
	}
	const auto key = [](const QString& path) { return QDir::cleanPath(path).toCaseFolded(); };
	for (const STarget& entry : targets)
	{
		if (m_targets.count(key(entry.path)) != 0)
		{
			result.error = QObject::tr("Another texture of this export was already written to %1.").arg(entry.path);
			return result;
		}
	}

	// Everything that gets replaced is secured before the first file is written.
	m_operation.AllowRoot(folder);
	QStringList replaced;
	for (const STarget& entry : targets)
	{
		if (!QFileInfo::exists(entry.path))
			continue;
		if (!m_operation.Backup(entry.path, result.error))
			return result;
		replaced << entry.path;
	}
	for (const STarget& entry : targets)
	{
		QString error;
		if (!SaveTiffVerified(entry.path, entry.image, entry.preset, error))
		{
			result.error = error.isEmpty() ? QObject::tr("Could not write %1.").arg(entry.path) : error;
			// A split export is never left half replaced.
			for (const QString& path : result.written)
			{
				QString revertError;
				if (replaced.contains(path) && !m_operation.Revert(path, revertError))
					result.error += ' ' + revertError;
			}
			return result;
		}
		if (replaced.contains(entry.path))
			m_operation.RecordReplacement(entry.path);
		m_targets.insert(key(entry.path));
		result.written << entry.path;
	}
	return result;
}

QJsonObject DdsExportToJson(const SDdsExportResult& result)
{
	QJsonObject json;
	json["source"] = result.source;
	json["written"] = QJsonArray::fromStringList(result.written);
	json["error"] = result.error;
	return json;
}
}
// End of Code Modification - Texture Toolkit DDS Export
