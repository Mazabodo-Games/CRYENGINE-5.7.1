// Copyright 2026 Mazabodo. Custom addition to CRYENGINE 5.7.1, shared with the CRYENGINE community.
// Anyone interested is welcome to use and improve it.

// Code Modification - Texture Toolkit Conversion: Scan a folder, plan the sets and write the engine textures.
// Planning and execution share the same assembly and target rules, so the dry run shows what will happen.
#include "StdAfx.h"
#include "ConvertPipeline.h"

#include "Core/ChannelMath.h"
#include "ImageIo.h"
#include "NameAliasLibrary.h"
#include "SourceCleanup.h"
#include "Tasks.h"

#include <PathUtils.h>
#include <QtUtil.h>

#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QRegularExpression>
#include <QSaveFile>

#include <algorithm>
#include <exception>
#include <functional>
#include <map>
#include <set>
#include <tuple>

namespace TextureToolkit
{
namespace
{
// Not an image extension, so the asset monitor ignores outputs that are not published yet.
const char* const kStageExtension = ".ttkstage";

QString FromUtf8(const std::string& text)
{
	return QString::fromUtf8(text.c_str());
}

//! Case insensitive identity of a file, as the file system sees it.
QString PathKey(const QString& path)
{
	return QDir::cleanPath(QDir::fromNativeSeparators(path)).toCaseFolded();
}

bool IsTiff(const std::string& extension)
{
	return extension == "tif" || extension == "tiff";
}

//! A TIFF that already carries an engine texture name. Rebuilding one from itself would apply the
//! metallic, occlusion or green flip a second time.
bool IsReadyFile(const SSourceFile& file)
{
	if (!IsTiff(file.extension) || file.name.type == EMapType::Packed)
		return false;
	if (file.name.standardOutput)
		return true;
	static const char* const suffixes[] = { "_albedo", "_spec", "_diff", "_ddna", "_ddn", "_displ", "_em", "_sss", "_trans", "_detail", "_bump" };
	const QString stem = QFileInfo(FromUtf8(file.path)).completeBaseName();
	return std::any_of(std::begin(suffixes), std::end(suffixes), [&stem](const char* suffix)
	{
		return stem.endsWith(QLatin1String(suffix), Qt::CaseInsensitive);
	});
}

//////////////////////////////////////////////////////////////////////////
// Scanning.

void ScanFolder(const QString& folder, bool recursive, const QString& excludedKey, std::vector<SSourceFile>& files, QStringList& refused)
{
	static const QStringList accepted{ "tif", "tiff", "png", "jpg", "jpeg", "bmp", "gif", "tga" };
	static const QStringList unsupported{ "psd", "exr" };

	const QDir directory(folder);
	for (const QFileInfo& info : directory.entryInfoList(QDir::Files | QDir::NoSymLinks, QDir::Name))
	{
		const QString extension = info.suffix().toLower();
		if (unsupported.contains(extension))
		{
			refused << info.absoluteFilePath();
			continue;
		}
		// DDS files are compiler products; they are turned back into sources by the DDS export.
		if (!accepted.contains(extension))
			continue;

		SSourceFile file;
		file.path = info.absoluteFilePath().toUtf8().constData();
		file.folder = info.absolutePath().toUtf8().constData();
		file.extension = extension.toUtf8().constData();
		file.modified = info.lastModified().toMSecsSinceEpoch();
		files.push_back(file);
	}

	if (!recursive)
		return;
	for (const QFileInfo& info : directory.entryInfoList(QDir::Dirs | QDir::NoDotAndDotDot | QDir::NoSymLinks, QDir::Name))
	{
		const QString name = info.fileName();
		if (name.compare(QLatin1String(kSourceFolderName), Qt::CaseInsensitive) == 0
		    || name.startsWith(".texturetoolkit", Qt::CaseInsensitive)
		    || (!excludedKey.isEmpty() && PathKey(info.absoluteFilePath()) == excludedKey))
			continue;
		ScanFolder(info.absoluteFilePath(), recursive, excludedKey, files, refused);
	}
}

//! Shorter bases a name may share maps with: the last _Segment is cut again and again.
std::vector<std::string> ParentKeys(std::string key)
{
	std::vector<std::string> keys;
	for (size_t cut = key.find_last_of('_'); cut != std::string::npos && cut > 0; cut = key.find_last_of('_'))
	{
		key.resize(cut);
		keys.push_back(key);
	}
	return keys;
}

//! Leaves out outputs of an earlier run when the sources that produce them are still there.
void DropRebuiltOutputs(std::vector<SSourceFile>& files, const SAliasTable& table)
{
	std::vector<SSourceFile> classified = files;
	std::set<std::tuple<std::string, std::string, EMapType>> sources;
	for (SSourceFile& file : classified)
	{
		file.name = ClassifyName(QFileInfo(FromUtf8(file.path)).completeBaseName().toUtf8().constData(), table);
		if (file.name.type != EMapType::Unknown && !IsReadyFile(file))
			sources.insert(std::make_tuple(file.folder, file.name.key, file.name.type));
	}

	const auto isRebuilt = [&sources](const SSourceFile& file)
	{
		const EMapType type = file.name.type;
		if (type == EMapType::Unknown || !IsReadyFile(file))
			return false;
		if (sources.count(std::make_tuple(file.folder, file.name.key, type)) != 0)
			return true;
		// A colour variant owns outputs that were built from the maps of its shorter base.
		if ((type != EMapType::Normal && type != EMapType::Specular && type != EMapType::Height)
		    || sources.count(std::make_tuple(file.folder, file.name.key, EMapType::Albedo)) == 0)
			return false;
		for (const std::string& key : ParentKeys(file.name.key))
		{
			if (sources.count(std::make_tuple(file.folder, key, type)) != 0)
				return true;
		}
		return false;
	};

	std::vector<SSourceFile> kept;
	for (size_t i = 0; i < files.size(); ++i)
	{
		if (!isRebuilt(classified[i]))
			kept.push_back(files[i]);
	}
	files.swap(kept);
}

//////////////////////////////////////////////////////////////////////////
// Assembly of the channel images of a set.

using SLoader = std::function<bool (const SSourceFile&, EMapType, SImage&, QString&)>;

bool IsColorRole(EMapType type)
{
	return type == EMapType::Albedo || type == EMapType::Specular || type == EMapType::Normal;
}

SImage MakeImage(int width, int height, int channels, int bits)
{
	SImage image;
	image.width = width;
	image.height = height;
	image.channels = channels;
	image.sourceBits = bits;
	image.data.assign(static_cast<size_t>(width) * height * channels, 0);
	return image;
}

//! Picks the listed source channels, in order, into a new image.
SImage SelectChannels(const SImage& source, const std::vector<int>& channels)
{
	SImage result = MakeImage(source.width, source.height, static_cast<int>(channels.size()), source.sourceBits);
	const size_t count = static_cast<size_t>(source.width) * source.height;
	for (size_t i = 0; i < count; ++i)
	{
		for (size_t c = 0; c < channels.size(); ++c)
			result.data[i * channels.size() + c] = source.data[i * source.channels + channels[c]];
	}
	return result;
}

SImage ToThreeChannels(const SImage& source)
{
	if (source.channels >= 3)
		return SelectChannels(source, { 0, 1, 2 });
	return SelectChannels(source, { 0, 0, 0 });
}

bool HasUsedAlpha(const SImage& image)
{
	return image.channels == 4 && !IsChannelOpaque(image, 3);
}

//! Stand-in used while planning, so that the plan runs the real output rules without reading any pixel.
bool LoadPlaceholder(const SSourceFile&, EMapType type, SImage& image, QString&)
{
	const int channels = type == EMapType::Packed ? 4 : (IsColorRole(type) ? 3 : 1);
	image = MakeImage(4, 4, channels, 8);
	std::fill(image.data.begin(), image.data.end(), static_cast<uint16_t>(128 * 257));
	return true;
}

bool Assemble(const STextureSet& set, const SConvertOptions& options, const SLoader& load,
              std::vector<SBuiltImage>& built, QStringList& warnings, QString& error, QStringList* pUnused = nullptr)
{
	std::map<EMapType, SImage> images;
	bool normalReady = false;

	const auto packed = set.maps.find(EMapType::Packed);
	if (packed != set.maps.end())
	{
		SImage source;
		if (!load(packed->second, EMapType::Packed, source, error))
			return false;
		std::map<EMapType, std::vector<int>> channels;
		for (int c = 0; c < 4; ++c)
		{
			const EMapType type = packed->second.name.layout.channel[c];
			if (type == EMapType::Unknown || set.maps.count(type) != 0)
				continue;
			if (c < source.channels)
				channels[type].push_back(c);
			else
				warnings << QStringLiteral("%1 has no channel %2 for %3.").arg(FromUtf8(packed->second.path)).arg(c + 1).arg(GetMapTypeName(type));
		}
		for (const auto& entry : channels)
		{
			if (!IsColorRole(entry.first))
			{
				images[entry.first] = ExtractChannel(source, entry.second.front());
				continue;
			}
			std::vector<int> picked = entry.second;
			picked.resize(3, picked.back());
			images[entry.first] = SelectChannels(source, picked);
		}
	}

	for (const auto& entry : set.maps)
	{
		const EMapType type = entry.first;
		if (type == EMapType::Packed || (type == EMapType::Bump && set.maps.count(EMapType::Normal) != 0))
			continue;
		// The detail preset expects an already merged texture, so raw detail maps are never converted or consumed.
		if (type == EMapType::Detail)
		{
			if (!IsReadyFile(entry.second))
				warnings << QStringLiteral("%1 was left as is: detail maps are not converted.").arg(FromUtf8(entry.second.path));
			continue;
		}
		SImage image;
		if (!load(entry.second, type, image, error))
			return false;
		const bool engineName = entry.second.name.standardOutput || IsReadyFile(entry.second);
		switch (type)
		{
		case EMapType::Albedo:
			if (image.channels < 3 || (image.channels == 4 && !HasUsedAlpha(image)))
				image = ToThreeChannels(image);
			break;
		case EMapType::Specular:
			image = ToThreeChannels(image);
			break;
		case EMapType::Normal:
			// The channel rules ignore such a file, so it must not leave the folder as if its content were used.
			if (image.channels < 2 && pUnused)
				*pUnused << FromUtf8(entry.second.path);
			normalReady = IsReadyFile(entry.second);
			// Only an engine normal map keeps gloss in alpha; anything else stored there is dropped.
			if (image.channels == 4 && !(engineName && HasUsedAlpha(image)))
				image = ToThreeChannels(image);
			break;
		case EMapType::Height:
			// Engine displacement maps store the height in alpha.
			image = engineName && HasUsedAlpha(image) ? ExtractChannel(image, 3) : ToGray(image);
			break;
		case EMapType::Emissive:
		case EMapType::SubSurface:
		case EMapType::Translucency:
		case EMapType::Bump:
			if (image.channels == 4 && !HasUsedAlpha(image))
				image = ToThreeChannels(image);
			break;
		default:
			image = ToGray(image);
			break;
		}
		images[type] = std::move(image);
	}

	const auto get = [&images](EMapType type) -> const SImage*
	{
		const auto found = images.find(type);
		return found != images.end() && found->second.IsValid() ? &found->second : nullptr;
	};

	SSetImages inputs;
	inputs.pAlbedo = get(EMapType::Albedo);
	inputs.pSpecular = get(EMapType::Specular);
	inputs.pGlossiness = get(EMapType::Glossiness);
	inputs.pRoughness = get(EMapType::Roughness);
	inputs.pMetallic = get(EMapType::Metallic);
	inputs.pOcclusion = get(EMapType::AmbientOcclusion);
	inputs.pOpacity = get(EMapType::Opacity);
	inputs.pNormal = get(EMapType::Normal);
	inputs.pHeight = get(EMapType::Height);
	inputs.pBump = get(EMapType::Bump);
	inputs.pEmissive = get(EMapType::Emissive);
	inputs.pSubSurface = get(EMapType::SubSurface);
	inputs.pTranslucency = get(EMapType::Translucency);
	const auto normal = set.maps.find(EMapType::Normal);
	inputs.normalNeedsFlip = normal != set.maps.end() && normal->second.name.openGlNormal;

	// An engine normal map already has the right green direction; flipping it again would invert it.
	SConvertOptions buildOptions = options;
	if (normalReady)
		buildOptions.greenFlip = EGreenFlip::Off;

	if (inputs.normalNeedsFlip && !normalReady && buildOptions.greenFlip == EGreenFlip::Off)
		warnings << QStringLiteral("%1 is named for the opposite green direction and Flip normal green is Off: check the relief.")
		  .arg(FromUtf8(normal->second.path));

	std::vector<std::string> buildWarnings;
	built = BuildOutputs(inputs, buildOptions, buildWarnings);
	for (const std::string& warning : buildWarnings)
		warnings << FromUtf8(warning);
	return true;
}

//////////////////////////////////////////////////////////////////////////
// Where each output goes and which files it consumes.

const SSourceFile* FindSource(const STextureSet& set, EMapType type)
{
	const auto found = set.maps.find(type);
	if (found != set.maps.end())
		return &found->second;
	const auto packed = set.maps.find(EMapType::Packed);
	if (packed != set.maps.end())
	{
		const SChannelLayout& layout = packed->second.name.layout;
		if (std::find(layout.channel, layout.channel + 4, type) != layout.channel + 4)
			return &packed->second;
	}
	return nullptr;
}

//! Files whose content ends up in the output of that type.
std::vector<const SSourceFile*> Contributors(const STextureSet& set, EMapType type, const SConvertOptions& options)
{
	std::vector<const SSourceFile*> files;
	const auto add = [&](EMapType input)
	{
		const SSourceFile* pFile = FindSource(set, input);
		if (pFile && std::none_of(files.begin(), files.end(), [pFile](const SSourceFile* pOther) { return pOther->path == pFile->path; }))
			files.push_back(pFile);
		return pFile != nullptr;
	};

	switch (type)
	{
	case EMapType::Albedo:
		add(EMapType::Albedo);
		// A supplied specular map already describes the metals, so metallic is not used then.
		if (options.convertMetalRough && !FindSource(set, EMapType::Specular))
			add(EMapType::Metallic);
		if (options.multiplyOcclusion)
			add(EMapType::AmbientOcclusion);
		if (options.opacityInAlbedoAlpha)
			add(EMapType::Opacity);
		break;
	case EMapType::Specular:
		if (!add(EMapType::Specular))
		{
			add(EMapType::Albedo);
			add(EMapType::Metallic);
		}
		break;
	case EMapType::Normal:
		add(EMapType::Normal);
		if (!add(EMapType::Roughness))
			add(EMapType::Glossiness);
		break;
	default:
		add(type);
		break;
	}
	return files;
}

//! Outputs that colour variants share are identified by the maps that decide their content.
QString SharedKey(const STextureSet& set, EMapType type, const QString& folder)
{
	std::vector<EMapType> inputs;
	if (type == EMapType::Specular)
	{
		inputs = { EMapType::Specular, EMapType::Normal, EMapType::Packed, EMapType::Metallic };
		// A specular map built from metallic takes its metal colour from the albedo of each variant.
		if (!FindSource(set, EMapType::Specular) && FindSource(set, EMapType::Metallic))
			inputs.push_back(EMapType::Albedo);
	}
	else if (type == EMapType::Normal)
		// Code Modification - Texture Toolkit Normal From Height: The height map can decide the normal map content.
		inputs = { EMapType::Normal, EMapType::Glossiness, EMapType::Roughness, EMapType::Packed, EMapType::Height };
		// End of Code Modification - Texture Toolkit Normal From Height
	else if (type == EMapType::Height)
		inputs = { EMapType::Height, EMapType::Packed };

	QStringList paths;
	for (const EMapType input : inputs)
	{
		const auto found = set.maps.find(input);
		if (found != set.maps.end())
			paths << PathKey(FromUtf8(found->second.path));
	}
	if (paths.isEmpty())
		return QString();
	return PathKey(folder) + '|' + QString::number(static_cast<int>(type)) + '|' + paths.join('|');
}

struct STarget
{
	size_t  built = 0; //!< Index into the assembled images.
	QString path;
	bool    exists = false;
	bool    inPlace = false; //!< Replaces one of its own sources.
};

struct SResolution
{
	std::vector<STarget> targets;
	QStringList          consumed; //!< Source files whose content is used.
	QStringList          warnings;
	std::vector<std::pair<QString, size_t>> sharedKeys; //!< Shared output key and the target that holds it.
	std::vector<std::pair<QString, QString>> keptShared; //!< Shared output key and the existing file kept for it.
	bool                 keepSources = false;
	QString              error;
};

struct SResolveContext
{
	const SConvertOptions& options;
	const SAliasTable&     table;
	QString                sourceFolder;
	QString                destinationFolder;
	std::set<QString>      inputs;  //!< Every file used as a source by any set.
	std::set<QString>      claimed; //!< Outputs taken by earlier sets.
	std::map<QString, QString> shared; //!< Shared output key to the file that holds it.
};

QString OutputFolder(const SResolveContext& context, const STextureSet& set)
{
	const QString folder = FromUtf8(set.folder);
	if (context.destinationFolder.isEmpty())
		return folder;
	const QString relative = QDir(context.sourceFolder).relativeFilePath(folder);
	return QDir::cleanPath(QDir(context.destinationFolder).filePath(relative));
}

//! True when a file of this asset and type was already moved aside: the one found now is its result.
bool HasStoredSource(const SResolveContext& context, const STextureSet& set, EMapType type)
{
	const QDir folder(QDir(FromUtf8(set.folder)).filePath(kSourceFolderName));
	static const QRegularExpression copyNumber(" \\(\\d+\\)$");
	for (const QFileInfo& info : folder.entryInfoList(QDir::Files))
	{
		QString stem = info.completeBaseName();
		stem.remove(copyNumber);
		const SClassifiedName name = ClassifyName(stem.toUtf8().constData(), context.table);
		// A name that is only a type ("albedo") belongs to whatever asset its folder holds.
		if (name.type == type && (name.base.empty() || name.key == set.key))
			return true;
	}
	return false;
}

SResolution Resolve(const SResolveContext& context, const STextureSet& set, const std::vector<SBuiltImage>& built)
{
	SResolution result;
	const SConvertOptions& options = context.options;
	const QDir folder(OutputFolder(context, set));
	const QString base = FromUtf8(set.base);
	std::set<QString> consumed;

	for (size_t i = 0; i < built.size(); ++i)
	{
		const SBuiltImage& image = built[i];
		const std::vector<const SSourceFile*> contributors = Contributors(set, image.type, options);

		STarget target;
		target.built = i;
		target.path = folder.filePath(base + FromUtf8(image.suffix) + ".tif");
		const QString targetKey = PathKey(target.path);
		bool usesTarget = false;
		for (const SSourceFile* pFile : contributors)
		{
			const QString path = FromUtf8(pFile->path);
			const bool isTarget = PathKey(path) == targetKey;
			usesTarget = usesTarget || isTarget;
			// Engine textures that only feed another output are not intermediate files and stay.
			if (!IsReadyFile(*pFile) && !isTarget && consumed.insert(PathKey(path)).second)
				result.consumed << path;
		}

		const QString sharedKey = SharedKey(set, image.type, folder.absolutePath());
		const auto shared = context.shared.find(sharedKey);
		if (!sharedKey.isEmpty() && shared != context.shared.end())
		{
			result.warnings << QStringLiteral("%1 is shared with %2.").arg(FromUtf8(image.suffix), QFileInfo(shared->second).fileName());
			continue;
		}

		const QString name = QFileInfo(target.path).fileName();
		target.exists = QFileInfo::exists(target.path);
		// A kept file still holds the shared content, so later colour variants must not write a copy of it.
		const auto keep = [&result, &sharedKey, &target]()
		{
			if (!sharedKey.isEmpty() && target.exists)
				result.keptShared.emplace_back(sharedKey, target.path);
		};
		if (usesTarget && contributors.size() == 1)
		{
			keep();
			result.warnings << QStringLiteral("%1 is already in place.").arg(name);
			continue;
		}
		// With Rename the engine texture is only read and the result goes to a numbered file.
		if (usesTarget && options.existing != EExistingOutput::Rename)
		{
			// Rewriting an engine texture from itself applies metallic or occlusion on top of what it holds.
			if (options.existing == EExistingOutput::Skip)
			{
				keep();
				result.warnings << QStringLiteral("%1 already exists and was kept. Choose Overwrite to apply the other maps to it.").arg(name);
				result.keepSources = true;
				continue;
			}
			if (options.sourcePolicy == ESourcePolicy::Keep)
			{
				result.warnings << QStringLiteral("%1 was not written: it would replace its own source while sources are kept.").arg(name);
				result.keepSources = true;
				continue;
			}
			if (HasStoredSource(context, set, image.type))
			{
				result.warnings << QStringLiteral("%1 was not written: it was already converted from a file in %2.").arg(name, kSourceFolderName);
				result.keepSources = true;
				continue;
			}
			target.inPlace = true;
		}
		else if (!usesTarget && target.exists && options.existing != EExistingOutput::Rename)
		{
			const bool wouldLoseSource = options.sourcePolicy == ESourcePolicy::Keep && context.inputs.count(targetKey) != 0;
			if (options.existing == EExistingOutput::Skip || wouldLoseSource)
			{
				keep();
				result.warnings << QStringLiteral("%1 already exists and was kept.").arg(name);
				result.keepSources = true;
				continue;
			}
		}
		if (!sharedKey.isEmpty())
			result.sharedKeys.emplace_back(sharedKey, result.targets.size());
		result.targets.push_back(target);
	}

	// All renamed outputs of a set get the same number, so they stay recognizable as one asset.
	const bool rename = options.existing == EExistingOutput::Rename
	                    && std::any_of(result.targets.begin(), result.targets.end(), [](const STarget& t) { return t.exists && !t.inPlace; });
	for (int number = 1; rename; ++number)
	{
		std::vector<QString> paths;
		bool free = true;
		for (const STarget& target : result.targets)
		{
			const QString path = folder.filePath(base + '_' + QString::number(number) + FromUtf8(built[target.built].suffix) + ".tif");
			free = free && (target.inPlace || (!QFileInfo::exists(path) && context.claimed.count(PathKey(path)) == 0));
			paths.push_back(path);
		}
		if (!free)
			continue;
		for (size_t i = 0; i < paths.size(); ++i)
		{
			if (!result.targets[i].inPlace)
			{
				result.targets[i].path = paths[i];
				result.targets[i].exists = false;
			}
		}
		break;
	}

	std::set<QString> own;
	for (const STarget& target : result.targets)
	{
		const QString key = PathKey(target.path);
		if (context.claimed.count(key) != 0 || !own.insert(key).second)
			result.error = QStringLiteral("Two textures would be written to %1.").arg(target.path);
	}
	return result;
}

bool IsEverythingReady(const STextureSet& set)
{
	return std::all_of(set.maps.begin(), set.maps.end(), [](const std::pair<const EMapType, SSourceFile>& entry)
	{
		return IsReadyFile(entry.second);
	});
}

void Claim(SResolveContext& context, const SResolution& resolution)
{
	for (const STarget& target : resolution.targets)
		context.claimed.insert(PathKey(target.path));
	for (const auto& shared : resolution.sharedKeys)
		context.shared[shared.first] = resolution.targets[shared.second].path;
	for (const auto& shared : resolution.keptShared)
		context.shared[shared.first] = shared.second;
}

std::set<QString> CollectInputs(const std::vector<SSetPlan>& sets)
{
	std::set<QString> inputs;
	for (const SSetPlan& plan : sets)
	{
		for (const auto& entry : plan.set.maps)
		{
			if (!IsReadyFile(entry.second))
				inputs.insert(PathKey(FromUtf8(entry.second.path)));
		}
	}
	return inputs;
}

void SetOutputs(SSetPlan& plan, const SResolution& resolution, const std::vector<SBuiltImage>& built)
{
	plan.outputs.clear();
	for (const STarget& target : resolution.targets)
	{
		SPlannedOutput output;
		output.path = target.path;
		output.preset = FromUtf8(built[target.built].preset);
		output.type = built[target.built].type;
		output.exists = target.exists;
		plan.outputs.push_back(output);
	}
	plan.sources = resolution.consumed;
	for (const STarget& target : resolution.targets)
	{
		if (target.inPlace)
			plan.sources << target.path;
	}
	plan.keepSources = resolution.keepSources;
}

//////////////////////////////////////////////////////////////////////////
// Execution.

//! Writes and verifies every output of a set under staging names, then publishes them together.
bool PublishSet(const SSetPlan& plan, const SResolution& resolution, const std::vector<SBuiltImage>& built,
                const SConvertOptions& options, CCleanupOperation& operation, std::map<QString, QString>& replaced,
                QStringList& movedSources, QString& error)
{
	QStringList stages;
	const auto removeStages = [&stages]()
	{
		for (const QString& stage : stages)
			QFile::remove(stage);
	};

	for (const STarget& target : resolution.targets)
	{
		if (Tasks::IsCancelRequested())
		{
			error = QStringLiteral("Cancelled.");
			removeStages();
			return false;
		}
		const SBuiltImage& image = built[target.built];
		const QString stage = target.path + kStageExtension;
		if (!QDir().mkpath(QFileInfo(target.path).absolutePath()))
		{
			error = QStringLiteral("Cannot create the folder of %1.").arg(target.path);
			removeStages();
			return false;
		}
		stages << stage;
		if (!SaveTiffVerified(stage, image.image, image.preset.c_str(), error)
		    || (options.testWithResourceCompiler && !TestResourceCompiler(stage, image.preset.c_str(), error)))
		{
			removeStages();
			return false;
		}
	}

	struct SPublished
	{
		QString path;
		bool    backedUp;
	};
	std::vector<SPublished> published;
	QStringList moved;
	bool failed = false;
	for (size_t i = 0; !failed && i < resolution.targets.size(); ++i)
	{
		const STarget& target = resolution.targets[i];
		const bool backedUp = QFileInfo::exists(target.path);
		if (backedUp)
		{
			if (!operation.Backup(target.path, error))
			{
				failed = true;
				break;
			}
			// Registered before any change so that a failure below puts the original back.
			published.push_back({ target.path, true });
			// Recorded ahead of the rename, so a job that dies in between can still be restored.
			if (!operation.ExpectReplacement(target.path, target.path + kStageExtension, error))
			{
				failed = true;
				break;
			}
			if (target.inPlace && options.sourcePolicy == ESourcePolicy::MoveToSourceFolder
			    && !operation.Apply(QStringList(target.path), options.sourcePolicy, moved, error))
			{
				failed = true;
				break;
			}
			// Later sets that read this file must see its original content.
			replaced[PathKey(target.path)] = operation.GetSecuredCopy(target.path);
		}
		if (!ReplaceFileAtomic(target.path + kStageExtension, target.path, error))
		{
			failed = true;
			break;
		}
		if (!backedUp)
			published.push_back({ target.path, false });
	}

	if (failed)
	{
		for (auto it = published.rbegin(); it != published.rend(); ++it)
		{
			QString revertError;
			if (!it->backedUp)
				QFile::remove(it->path);
			else if (!operation.Revert(it->path, revertError))
				error += ' ' + revertError;
			replaced.erase(PathKey(it->path));
		}
		removeStages();
		return false;
	}
	movedSources << moved;
	return true;
}

//! Applies the source policy to what the converted sets consumed and nothing else still needs.
void CleanSources(SConvertReport& report, const SConvertOptions& options, CCleanupOperation& operation,
                  const std::set<QString>& written)
{
	if (options.sourcePolicy == ESourcePolicy::Keep)
		return;

	std::set<QString> blocked = written;
	for (const SSetPlan& plan : report.sets)
	{
		if (!plan.keepSources && (plan.status == ESetStatus::Converted || (plan.status == ESetStatus::Skipped && plan.nothingToDo)))
			continue;
		for (const auto& entry : plan.set.maps)
			blocked.insert(PathKey(FromUtf8(entry.second.path)));
	}

	QString assetsRoot;
	if (options.sourcePolicy == ESourcePolicy::Delete)
	{
		Tasks::RunOnMainThread([&assetsRoot]()
		{
			assetsRoot = QtUtil::ToQString(PathUtil::GetGameProjectAssetsPath());
		});
		assetsRoot = QFileInfo(assetsRoot).canonicalFilePath();
		if (!assetsRoot.isEmpty())
			assetsRoot = PathKey(assetsRoot) + '/';
	}

	QStringList paths;
	std::set<QString> seen;
	for (SSetPlan& plan : report.sets)
	{
		if (plan.status != ESetStatus::Converted)
			continue;
		for (const QString& source : plan.sources)
		{
			const QString key = PathKey(source);
			if (blocked.count(key) != 0 || !seen.insert(key).second)
				continue;
			if (options.sourcePolicy == ESourcePolicy::Delete
			    && (assetsRoot.isEmpty() || !PathKey(QFileInfo(source).canonicalFilePath()).startsWith(assetsRoot)))
			{
				plan.warnings << QStringLiteral("%1 was kept: only files inside the project assets are deleted.").arg(source);
				continue;
			}
			QString error;
			if (operation.Backup(source, error))
				paths << source;
			else
				plan.warnings << error;
		}
	}

	QString error;
	QStringList done;
	if (!operation.Apply(paths, options.sourcePolicy, done, error) || !error.isEmpty())
		report.error = error;
	report.movedSources << done;
}

QString CsvField(QString text)
{
	text.replace('"', "\"\"");
	return '"' + text + '"';
}

const char* StatusName(ESetStatus status)
{
	switch (status)
	{
	case ESetStatus::Converted:
		return "converted";
	case ESetStatus::Skipped:
		return "skipped";
	case ESetStatus::Failed:
		return "failed";
	default:
		return "planned";
	}
}
} // namespace

int SConvertReport::Count(ESetStatus status) const
{
	return static_cast<int>(std::count_if(sets.begin(), sets.end(), [status](const SSetPlan& plan) { return plan.status == status; }));
}

SConvertReport PlanFolder(const QString& sourceFolder, const QString& destinationFolder, const SConvertOptions& options)
{
	SConvertReport report;
	const QFileInfo source(sourceFolder);
	if (sourceFolder.isEmpty() || !source.isDir())
	{
		report.error = QStringLiteral("The source folder does not exist: %1").arg(sourceFolder);
		return report;
	}
	report.sourceFolder = QDir::cleanPath(source.absoluteFilePath());
	if (!destinationFolder.isEmpty())
	{
		const QString destination = QDir::cleanPath(QFileInfo(destinationFolder).absoluteFilePath());
		if (PathKey(destination) != PathKey(report.sourceFolder))
			report.destinationFolder = destination;
	}

	SAliasTable table;
	QString error;
	if (!LoadAliasTable(table, error))
	{
		report.error = error;
		return report;
	}

	std::vector<SSourceFile> files;
	const QString excluded = report.destinationFolder.isEmpty() ? QString() : PathKey(report.destinationFolder);
	ScanFolder(report.sourceFolder, options.recursive, excluded, files, report.unmatched);
	DropRebuiltOutputs(files, table);

	std::vector<SSourceFile> unmatched;
	for (STextureSet& set : GroupTextureSets(std::move(files), table, unmatched))
	{
		SSetPlan plan;
		plan.set = std::move(set);
		for (const std::string& warning : plan.set.warnings)
			plan.warnings << FromUtf8(warning);
		report.sets.push_back(std::move(plan));
	}
	for (const SSourceFile& file : unmatched)
		report.unmatched << FromUtf8(file.path);

	SResolveContext context{ options, table, report.sourceFolder, report.destinationFolder };
	context.inputs = CollectInputs(report.sets);
	for (SSetPlan& plan : report.sets)
	{
		if (IsEverythingReady(plan.set))
		{
			plan.status = ESetStatus::Skipped;
			plan.nothingToDo = true;
			plan.warnings << QStringLiteral("Already engine textures.");
			continue;
		}
		std::vector<SBuiltImage> built;
		if (!Assemble(plan.set, options, LoadPlaceholder, built, plan.warnings, plan.error))
		{
			plan.status = ESetStatus::Failed;
			continue;
		}
		const SResolution resolution = Resolve(context, plan.set, built);
		SetOutputs(plan, resolution, built);
		plan.warnings << resolution.warnings;
		if (!resolution.error.isEmpty())
		{
			plan.status = ESetStatus::Failed;
			plan.error = resolution.error;
		}
		else if (resolution.targets.empty())
		{
			plan.status = ESetStatus::Skipped;
			plan.nothingToDo = !resolution.keepSources;
			// A set with nothing to write can still hold the shared maps of its colour variants.
			Claim(context, resolution);
			if (built.empty())
			{
				plan.nothingToDo = false;
				plan.warnings << QStringLiteral("No output can be made from these maps.");
			}
		}
		else
		{
			Claim(context, resolution);
		}
		plan.warnings.removeDuplicates();
	}
	return report;
}

void ExecutePlan(SConvertReport& report, const SConvertOptions& options)
{
	report.dryRun = false;
	if (!report.error.isEmpty())
		return;

	SAliasTable table;
	if (!LoadAliasTable(table, report.error))
		return;

	CCleanupOperation operation(report.sourceFolder);
	operation.AllowRoot(report.destinationFolder);
	SResolveContext context{ options, table, report.sourceFolder, report.destinationFolder };
	context.inputs = CollectInputs(report.sets);
	std::map<QString, QString> replaced; // Overwritten file to the copy of its original content.
	std::set<QString> written;

	const SLoader load = [&replaced](const SSourceFile& file, EMapType, SImage& image, QString& error)
	{
		QString path = FromUtf8(file.path);
		const auto found = replaced.find(PathKey(path));
		if (found != replaced.end())
			path = found->second;
		return LoadSourceImage(path, image, error);
	};

	const int total = static_cast<int>(report.sets.size());
	for (int i = 0; i < total; ++i)
	{
		SSetPlan& plan = report.sets[i];
		if (plan.status != ESetStatus::Planned)
			continue;
		if (Tasks::IsCancelRequested())
		{
			report.cancelled = true;
			break;
		}
		Tasks::SetProgress(i, total, FromUtf8(plan.set.base));

		plan.warnings.clear();
		for (const std::string& warning : plan.set.warnings)
			plan.warnings << FromUtf8(warning);

		// One set that runs out of memory must not end the job before the others and the backup record.
		try
		{
			std::vector<SBuiltImage> built;
			QStringList unused;
			if (!Assemble(plan.set, options, load, built, plan.warnings, plan.error, &unused))
			{
				plan.status = ESetStatus::Failed;
				continue;
			}
			SResolution resolution = Resolve(context, plan.set, built);
			for (const QString& path : unused)
				resolution.consumed.removeAll(path);
			SetOutputs(plan, resolution, built);
			plan.warnings << resolution.warnings;
			plan.warnings.removeDuplicates();
			if (!resolution.error.isEmpty())
			{
				plan.status = ESetStatus::Failed;
				plan.error = resolution.error;
			}
			else if (resolution.targets.empty())
			{
				plan.status = ESetStatus::Skipped;
				plan.nothingToDo = !resolution.keepSources && !built.empty();
				Claim(context, resolution);
			}
			else if (PublishSet(plan, resolution, built, options, operation, replaced, report.movedSources, plan.error))
			{
				plan.status = ESetStatus::Converted;
				Claim(context, resolution);
				for (const STarget& target : resolution.targets)
					written.insert(PathKey(target.path));
			}
			else
			{
				plan.status = ESetStatus::Failed;
				report.cancelled = report.cancelled || Tasks::IsCancelRequested();
				if (report.cancelled)
					break;
			}
		}
		catch (const std::exception& exception)
		{
			plan.status = ESetStatus::Failed;
			plan.error = QStringLiteral("Unexpected error: %1").arg(QString::fromLocal8Bit(exception.what()));
			for (const SPlannedOutput& output : plan.outputs)
				QFile::remove(output.path + kStageExtension);
		}
	}

	// Sets that finished are complete, so their sources are handled even after a cancel.
	CleanSources(report, options, operation, written);
	QString error;
	if (!operation.Commit(error))
		report.error = error;
	Tasks::SetProgress(total, total, QString());
}

QJsonObject ReportToJson(const SConvertReport& report)
{
	QJsonArray sets;
	for (const SSetPlan& plan : report.sets)
	{
		QJsonObject inputs;
		for (const auto& entry : plan.set.maps)
			inputs[GetMapTypeName(entry.first)] = FromUtf8(entry.second.path);

		QJsonArray outputs;
		for (const SPlannedOutput& output : plan.outputs)
		{
			QJsonObject object;
			object["path"] = output.path;
			object["preset"] = output.preset;
			object["type"] = GetMapTypeName(output.type);
			object["exists"] = output.exists;
			outputs.append(object);
		}

		QJsonObject set;
		set["folder"] = FromUtf8(plan.set.folder);
		set["base"] = FromUtf8(plan.set.base);
		set["status"] = StatusName(plan.status);
		set["inputs"] = inputs;
		set["outputs"] = outputs;
		set["sources"] = QJsonArray::fromStringList(plan.sources);
		set["warnings"] = QJsonArray::fromStringList(plan.warnings);
		set["error"] = plan.error;
		sets.append(set);
	}

	QJsonObject counts;
	for (const ESetStatus status : { ESetStatus::Planned, ESetStatus::Converted, ESetStatus::Skipped, ESetStatus::Failed })
		counts[StatusName(status)] = report.Count(status);

	QJsonObject root;
	root["sourceFolder"] = report.sourceFolder;
	root["destinationFolder"] = report.destinationFolder;
	root["dryRun"] = report.dryRun;
	root["cancelled"] = report.cancelled;
	root["error"] = report.error;
	root["counts"] = counts;
	root["sets"] = sets;
	root["unmatched"] = QJsonArray::fromStringList(report.unmatched);
	root["movedSources"] = QJsonArray::fromStringList(report.movedSources);
	return root;
}

bool WriteReportCsv(const SConvertReport& report, const QString& path, QString& error)
{
	QString text = "status,folder,base,sources,outputs,warnings,error\r\n";
	for (const SSetPlan& plan : report.sets)
	{
		QStringList outputs;
		for (const SPlannedOutput& output : plan.outputs)
			outputs << output.path;
		const QStringList fields{ StatusName(plan.status), FromUtf8(plan.set.folder), FromUtf8(plan.set.base),
			                        plan.sources.join(" | "), outputs.join(" | "), plan.warnings.join(" | "), plan.error };
		QStringList quoted;
		for (const QString& field : fields)
			quoted << CsvField(field);
		text += quoted.join(',') + "\r\n";
	}
	for (const QString& file : report.unmatched)
		text += CsvField("unmatched") + ",,," + CsvField(file) + ",,,\r\n";

	// The byte order mark makes spreadsheet programs read the paths as UTF-8.
	const QByteArray bytes = QByteArray("\xEF\xBB\xBF") + text.toUtf8();
	QSaveFile file(path);
	if (!file.open(QIODevice::WriteOnly) || file.write(bytes) != bytes.size() || !file.commit())
	{
		error = QStringLiteral("Cannot write %1.").arg(path);
		return false;
	}
	return true;
}
}
// End of Code Modification - Texture Toolkit Conversion
