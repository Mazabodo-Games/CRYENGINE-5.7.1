// Copyright 2026 Mazabodo. Custom addition to CRYENGINE 5.7.1, shared with the CRYENGINE community.
// Anyone interested is welcome to use and improve it.

// Code Modification - Texture Toolkit Material Linking: Propose and apply texture slots of a material.
#include "StdAfx.h"
#include "MaterialLinker.h"
#include "NameAliasLibrary.h"
#include "Core/NameClassifier.h"

#include <Material/Material.h>
#include <Material/MaterialManager.h>
#include <IUndoObject.h>
#include <PathUtils.h>
#include <QtUtil.h>
#include <Cry3DEngine/IMaterial.h>
#include <CryRenderer/IRenderer.h>
#include <CrySystem/File/ICryPak.h>

#include <QDir>
#include <QFileInfo>
#include <QHash>
#include <QJsonArray>
#include <QRegularExpression>
#include <QSet>

#include <algorithm>
#include <vector>

namespace TextureToolkit
{
namespace Private_MaterialLinker
{
// Search limits keep a badly chosen folder from walking a whole drive.
const int kMaxVisitedFiles = 50000;
const int kMaterialFolderDepth = 3;
const int kParentTextureDepth = 2;
const int kSearchFolderDepth = 8;
//! Two different candidates closer than this cannot be told apart by their names.
const float kAmbiguityMargin = 0.03f;

//! How a candidate name relates to the material. Higher values always win over lower ones.
enum ERank
{
	eRank_Similar = 0, //!< Only looks alike: listed for review, never selected.
	eRank_FileName,    //!< Submaterial matched through the .mtl name only: never selected.
	eRank_Shared,      //!< Base without the last segment, the way colour variants share maps.
	eRank_Prefix,      //!< Material name followed by "_" and more segments.
	eRank_Exact        //!< Same base as the material or as a texture it already uses.
};

struct SSlotInfo
{
	EMapType       type;
	const char*    name;
	EEfResTextures slot;
};

// A bump map is listed after the normal map so that it only wins when no normal map matches.
const SSlotInfo kSlots[] =
{
	{ EMapType::Albedo,       "Diffuse",      EFTT_DIFFUSE        },
	{ EMapType::Specular,     "Specular",     EFTT_SPECULAR       },
	{ EMapType::Normal,       "Bumpmap",      EFTT_NORMALS        },
	{ EMapType::Height,       "Heightmap",    EFTT_HEIGHT         },
	{ EMapType::Emissive,     "Emittance",    EFTT_EMITTANCE      },
	{ EMapType::SubSurface,   "SubSurface",   EFTT_SUBSURFACE     },
	{ EMapType::Translucency, "Translucency", EFTT_TRANSLUCENCY   },
	{ EMapType::Detail,       "Detail",       EFTT_DETAIL_OVERLAY },
};

struct SCandidate
{
	QString  gamePath;
	QString  folder;       //!< Absolute, lower case.
	QString  stem;         //!< Unified, see Unify.
	QString  base;         //!< Unified base without the map suffix.
	QStringList tokens;
	EMapType type = EMapType::Unknown;
	bool     engineReady = false;
	int      preference = 0;
};

//! Lower case with every run of separators turned into one "_".
QString Unify(const QString& text)
{
	QString result = text.toLower();
	result.replace(QRegularExpression("[ _\\-.]+"), "_");
	while (result.startsWith('_'))
		result.remove(0, 1);
	while (result.endsWith('_'))
		result.chop(1);
	return result;
}

QString Compact(const QString& unified)
{
	QString result = unified;
	return result.remove('_');
}

QStringList Tokenize(const QString& text)
{
	QStringList tokens;
	for (const std::string& token : TokenizeName(text.toStdString()))
		tokens << QString::fromStdString(token);
	return tokens;
}

//! Material names often carry an "M_" prefix while their textures carry "T_" or none.
QStringList MakeKeys(const QString& name)
{
	const QString key = Unify(name);
	QStringList keys;
	if (key.isEmpty())
		return keys;
	if (key.startsWith("m_"))
		keys << "t_" + key.mid(2) << key << key.mid(2);
	else
		keys << key << "t_" + key;
	return keys;
}

float JaroWinkler(const QString& a, const QString& b)
{
	if (a.isEmpty() || b.isEmpty())
		return 0.0f;
	const int window = std::max(0, std::max(a.size(), b.size()) / 2 - 1);
	std::vector<char> usedA(a.size(), 0), usedB(b.size(), 0);
	int matches = 0;
	for (int i = 0; i < a.size(); ++i)
	{
		for (int j = std::max(0, i - window); j < std::min(b.size(), i + window + 1); ++j)
		{
			if (!usedB[j] && a[i] == b[j])
			{
				usedA[i] = usedB[j] = 1;
				++matches;
				break;
			}
		}
	}
	if (matches == 0)
		return 0.0f;
	int transpositions = 0;
	for (int i = 0, j = 0; i < a.size(); ++i)
	{
		if (!usedA[i])
			continue;
		while (!usedB[j])
			++j;
		if (a[i] != b[j])
			++transpositions;
		++j;
	}
	const float m = static_cast<float>(matches);
	const float jaro = (m / a.size() + m / b.size() + (m - transpositions / 2) / m) / 3.0f;
	int prefix = 0;
	while (prefix < 4 && prefix < a.size() && prefix < b.size() && a[prefix] == b[prefix])
		++prefix;
	return jaro + prefix * 0.1f * (1.0f - jaro);
}

//! Name part of the score, 0 when the candidate has nothing to do with the keys.
float ScoreName(const SCandidate& candidate, const QStringList& keys, ERank& rank)
{
	float best = 0.0f;
	rank = eRank_Similar;
	const auto offer = [&best, &rank](ERank offeredRank, float score)
	{
		if (best == 0.0f || offeredRank > rank || (offeredRank == rank && score > best))
		{
			rank = offeredRank;
			best = score;
		}
	};

	const bool shareable = candidate.type != EMapType::Albedo && candidate.type != EMapType::Emissive;
	const QString base = Compact(candidate.base);
	for (const QString& key : keys)
	{
		if (base == Compact(key))
		{
			offer(eRank_Exact, 1.0f);
			continue;
		}
		if (candidate.stem.startsWith(key + '_') && candidate.base.startsWith(key + '_'))
		{
			const int extra = candidate.base.mid(key.size() + 1).count('_') + 1;
			offer(eRank_Prefix, std::max(0.55f, 0.85f - 0.1f * extra));
			continue;
		}
		if (shareable)
		{
			QString shorter = key;
			for (int cut = 0; shorter.contains('_'); ++cut)
			{
				shorter.truncate(shorter.lastIndexOf('_'));
				if (shorter != "t" && shorter != "m" && base == Compact(shorter))
				{
					offer(eRank_Shared, std::max(0.6f, 0.72f - 0.03f * cut));
					break;
				}
			}
		}

		const QStringList keyTokens = Tokenize(key);
		int common = 0;
		for (const QString& token : keyTokens)
		{
			if (token != "t" && token != "m" && candidate.tokens.contains(token))
				++common;
		}
		const int total = keyTokens.size() + candidate.tokens.size() - common;
		const float overlap = total > 0 ? static_cast<float>(common) / total : 0.0f;
		const float likeness = JaroWinkler(base, Compact(key));
		if (likeness >= 0.85f || overlap >= 0.5f)
			offer(eRank_Similar, 0.6f * std::max(likeness, overlap));
	}
	return best;
}

bool IsTextureFolderName(const QString& name)
{
	static const QStringList names{ "textures", "texture", "tex", "maps" };
	return names.contains(name.toLower());
}

bool IsInside(const QString& folder, const QString& root)
{
	return !root.isEmpty() && (folder == root || folder.startsWith(root + '/'));
}

//! All paths lower case and absolute.
float ScoreProximity(const QString& folder, const QString& materialFolder, const QString& searchFolder, const QSet<QString>& linkedFolders)
{
	const QString parent = QFileInfo(materialFolder).path();
	const QString grandParent = QFileInfo(parent).path();
	float score = 0.5f;
	if (folder == materialFolder)
		return 1.0f;
	if (IsInside(folder, materialFolder))
		score = IsTextureFolderName(folder.mid(materialFolder.size() + 1).section('/', 0, 0)) ? 0.9f : 0.8f;
	else if (IsInside(folder, parent) && IsTextureFolderName(folder.mid(parent.size() + 1).section('/', 0, 0)))
		score = 0.85f;
	else if (folder == parent)
		score = 0.7f;
	else if (folder == grandParent)
		score = 0.6f;
	if (IsInside(folder, searchFolder) || linkedFolders.contains(folder))
		score = std::max(score, 0.75f);
	return score;
}

//! Lists the compiled textures and TIFF sources a material can reference, once per run.
class CTextureIndex
{
public:
	CTextureIndex(const QDir& assets, const SAliasTable& table, bool acceptNonStandardNames)
		: m_assets(assets)
		, m_table(table)
		, m_acceptNonStandardNames(acceptNonStandardNames)
	{
	}

	void Add(const QString& folder, int depth)
	{
		if (m_visited >= kMaxVisitedFiles)
			return;
		const QDir directory(folder);
		const QString key = directory.absolutePath().toLower();
		// A folder is walked again only when a later request reaches deeper into it.
		const auto scanned = m_scanned.constFind(key);
		if (scanned != m_scanned.constEnd() && scanned.value() >= depth)
			return;
		m_scanned.insert(key, depth);

		for (const QFileInfo& file : directory.entryInfoList({ "*.tif", "*.dds" }, QDir::Files))
		{
			if (++m_visited > kMaxVisitedFiles)
				return;
			AddFile(file);
		}
		if (depth <= 0)
			return;
		for (const QFileInfo& child : directory.entryInfoList(QDir::Dirs | QDir::NoDotAndDotDot | QDir::NoSymLinks))
		{
			if (child.fileName().compare(QLatin1String(kSourceFolderName), Qt::CaseInsensitive) != 0)
				Add(child.absoluteFilePath(), depth - 1);
		}
	}

	bool                           IsTruncated() const   { return m_visited >= kMaxVisitedFiles; }
	const std::vector<SCandidate>& GetCandidates() const { return m_candidates; }

private:
	void AddFile(const QFileInfo& file)
	{
		const QString gamePath = m_assets.relativeFilePath(file.absoluteFilePath());
		if (gamePath.startsWith("..") || QFileInfo(gamePath).isAbsolute())
			return;
		const SClassifiedName name = ClassifyName(file.completeBaseName().toUtf8().toStdString(), m_table);
		if (name.type == EMapType::Unknown)
			return;

		SCandidate candidate;
		candidate.gamePath = gamePath;
		candidate.folder = file.absolutePath().toLower();
		candidate.stem = Unify(file.completeBaseName());
		candidate.base = Unify(QString::fromStdString(name.base));
		candidate.tokens = Tokenize(QString::fromStdString(name.base));
		candidate.type = name.type;
		if (candidate.base.isEmpty())
			return;

		const QString alias = QString::fromStdString(name.matchedAlias);
		static const QStringList engineNames{ "albedo", "diff", "spec", "ddna", "ddn", "displ", "em", "sss", "trans", "detail", "bump" };
		candidate.engineReady = name.standardOutput || engineNames.contains(alias);
		if (!candidate.engineReady && !m_acceptNonStandardNames)
			return;
		// Among equal names prefer the converter's default outputs.
		candidate.preference = (candidate.engineReady ? 4 : 0) + (alias == "ddna" || alias == "albedo" || alias == "spec" ? 2 : 0)
		                       + (file.suffix().compare("tif", Qt::CaseInsensitive) == 0 ? 1 : 0);

		// A TIFF and its compiled DDS are one texture; materials written by the editor tools name the TIFF.
		const QString identity = candidate.folder + '/' + file.completeBaseName().toLower();
		const auto existing = m_identities.constFind(identity);
		if (existing == m_identities.constEnd())
		{
			m_identities.insert(identity, static_cast<int>(m_candidates.size()));
			m_candidates.push_back(candidate);
		}
		else if (candidate.preference > m_candidates[existing.value()].preference)
		{
			m_candidates[existing.value()] = candidate;
		}
	}

	QDir                    m_assets;
	const SAliasTable&      m_table;
	bool                    m_acceptNonStandardNames;
	int                     m_visited = 0;
	QHash<QString, int>     m_scanned;
	QHash<QString, int>     m_identities;
	std::vector<SCandidate> m_candidates;
};

QDir GetAssetsDir()
{
	return QDir(QDir::fromNativeSeparators(QtUtil::ToQString(PathUtil::GetGameProjectAssetsPath())));
}

bool IsPlaceholder(const QString& texture)
{
	const QString path = QDir::fromNativeSeparators(texture).toLower();
	return path.contains("replaceme") || path.contains("textures/defaults/");
}

//! True when the engine can find the file or the DDS compiled from it.
bool TextureExists(const QString& texture)
{
	if (texture.isEmpty())
		return false;
	if (gEnv->pCryPak->IsFileExist(texture.toUtf8().constData()))
		return true;
	const int dot = texture.lastIndexOf('.');
	return dot >= 0 && gEnv->pCryPak->IsFileExist((texture.left(dot) + ".dds").toUtf8().constData());
}

//! Path without extension, comparable between the TIFF and DDS spelling of one texture.
QString TextureIdentity(const QString& texture)
{
	QString path = QDir::fromNativeSeparators(texture).toLower();
	const int dot = path.lastIndexOf('.');
	if (dot > path.lastIndexOf('/'))
		path.truncate(dot);
	return path;
}

QString GetTexture(CMaterial* pMaterial, EEfResTextures slot)
{
	return QtUtil::ToQString(pMaterial->GetShaderResources().m_Textures[slot].m_Name);
}

struct STargetMaterial
{
	CMaterial* pMaterial;
	int        subMaterial;
	QString    name;
};

struct SLinkedTexture
{
	QString folder; //!< Absolute, lower case.
	QString base;   //!< Compacted base.
};

struct SMatch
{
	const SCandidate* pCandidate = nullptr;
	ERank             rank = eRank_Similar;
	float             confidence = 0.0f;

	bool IsBetterThan(const SMatch& other) const
	{
		if (!other.pCandidate)
			return true;
		if (rank != other.rank)
			return rank > other.rank;
		// Normal maps before bump maps.
		const bool bump = pCandidate->type == EMapType::Bump;
		if (bump != (other.pCandidate->type == EMapType::Bump))
			return !bump;
		if (confidence != other.confidence)
			return confidence > other.confidence;
		return pCandidate->preference > other.pCandidate->preference;
	}
};

//! Base without its last segment, empty when that leaves no asset name.
QString ParentBase(const QString& base)
{
	const QString parent = base.left(std::max(0, base.lastIndexOf('_')));
	return parent == "t" || parent == "m" ? QString() : parent;
}

//! A colour variant uses the maps that were written once under the name of a sibling variant. Only a
//! single sibling in the folder of the diffuse map qualifies, and none when the shorter base has its own.
const SCandidate* FindSiblingMap(const std::vector<SCandidate>& candidates, const SCandidate& diffuse, EMapType slotType)
{
	if (slotType != EMapType::Normal && slotType != EMapType::Specular && slotType != EMapType::Height)
		return nullptr;
	const QString parent = ParentBase(diffuse.base);
	if (parent.isEmpty())
		return nullptr;
	const SCandidate* pSibling = nullptr;
	for (const SCandidate& candidate : candidates)
	{
		if (candidate.type != slotType || candidate.folder != diffuse.folder)
			continue;
		if (candidate.base == parent || candidate.base == diffuse.base)
			return nullptr;
		if (candidate.engineReady && ParentBase(candidate.base) == parent)
		{
			if (pSibling)
				return nullptr;
			pSibling = &candidate;
		}
	}
	return pSibling;
}

void ProposeForMaterial(const STargetMaterial& target, const QString& fileName, const std::vector<SCandidate>& candidates,
                        const std::vector<SLinkedTexture>& linked, const QString& materialFolder, const QString& searchFolder,
                        const QSet<QString>& linkedFolders, const SLinkOptions& options, SLinkResult& result)
{
	const QStringList keys = MakeKeys(target.name);
	const QStringList fileKeys = target.subMaterial >= 0 ? MakeKeys(fileName) : QStringList();

	struct SPending
	{
		SSlotProposal proposal;
		ERank         rank;
		QString       folder;
	};
	std::vector<SPending> pending;
	QSet<QString> namedFolders; // Folders where the material name itself found a map.
	const SCandidate* pDiffuse = nullptr;

	for (const SSlotInfo& slot : kSlots)
	{
		const SCandidate* pSibling = pDiffuse ? FindSiblingMap(candidates, *pDiffuse, slot.type) : nullptr;
		std::vector<SMatch> matches;
		SMatch best;
		for (const SCandidate& candidate : candidates)
		{
			const EMapType type = candidate.type == EMapType::Bump ? EMapType::Normal : candidate.type;
			if (type != slot.type)
				continue;

			SMatch match;
			match.pCandidate = &candidate;
			float name = ScoreName(candidate, keys, match.rank);
			for (const SLinkedTexture& texture : linked)
			{
				if (texture.folder == candidate.folder && texture.base == Compact(candidate.base))
				{
					match.rank = eRank_Exact;
					name = 1.0f;
					break;
				}
			}
			if (!fileKeys.isEmpty() && match.rank == eRank_Similar)
			{
				ERank fileRank;
				const float fileScore = ScoreName(candidate, fileKeys, fileRank);
				if (fileRank >= eRank_Prefix)
				{
					match.rank = eRank_FileName;
					name = 0.7f * fileScore;
				}
			}
			if (&candidate == pSibling && (name <= 0.0f || match.rank < eRank_Shared))
			{
				match.rank = eRank_Shared;
				name = 0.72f;
			}
			if (name <= 0.0f)
				continue;

			const float proximity = ScoreProximity(candidate.folder, materialFolder, searchFolder, linkedFolders);
			match.confidence = 0.7f * name + 0.3f * proximity - (candidate.engineReady ? 0.0f : 0.15f);
			matches.push_back(match);
			if (match.IsBetterThan(best))
				best = match;
		}
		if (!best.pCandidate)
			continue;

		bool ambiguous = false;
		for (const SMatch& other : matches)
		{
			if (other.pCandidate != best.pCandidate && other.rank == best.rank && other.pCandidate->type == best.pCandidate->type
			    && best.confidence - other.confidence < kAmbiguityMargin
			    && (other.pCandidate->base != best.pCandidate->base || other.pCandidate->folder != best.pCandidate->folder))
			{
				ambiguous = true;
				result.warnings << QObject::tr("%1 %2: %3 and %4 match equally well, choose by hand.")
				  .arg(target.name, QLatin1String(slot.name), best.pCandidate->gamePath, other.pCandidate->gamePath);
				break;
			}
		}

		if (best.rank >= eRank_Prefix)
		{
			namedFolders.insert(best.pCandidate->folder);
			if (slot.type == EMapType::Albedo)
				pDiffuse = best.pCandidate;
		}

		const QString current = GetTexture(target.pMaterial, slot.slot);
		// Nothing to propose when the current texture is already one of the equally named candidates.
		const bool currentWorks = !IsPlaceholder(current) && TextureExists(current);
		const QString currentIdentity = TextureIdentity(current);
		if (currentIdentity == TextureIdentity(best.pCandidate->gamePath)
		    || (currentWorks && std::any_of(matches.begin(), matches.end(), [&best, &currentIdentity](const SMatch& match)
		{
			return match.rank >= best.rank && match.pCandidate->engineReady
			       && TextureIdentity(match.pCandidate->gamePath) == currentIdentity;
		})))
		{
			continue;
		}

		SPending entry;
		entry.rank = best.rank;
		entry.folder = best.pCandidate->folder;
		entry.proposal.subMaterial = target.subMaterial;
		entry.proposal.materialName = target.name;
		entry.proposal.slot = QLatin1String(slot.name);
		entry.proposal.currentFile = current;
		entry.proposal.proposedFile = best.pCandidate->gamePath;
		entry.proposal.confidence = std::max(0.0f, std::min(1.0f, best.confidence));
		// A texture that works is only replaced on an exact name match.
		const bool keepsCurrent = best.rank < eRank_Exact && currentWorks;
		entry.proposal.selected = !ambiguous && !keepsCurrent && best.rank >= eRank_Shared
		                          && entry.proposal.confidence >= options.minConfidence;
		if (!best.pCandidate->engineReady)
			result.warnings << QObject::tr("%1 is not an engine texture name; convert it first.").arg(best.pCandidate->gamePath);
		pending.push_back(entry);
	}

	for (SPending& entry : pending)
	{
		// A shared map is trusted only next to a map that carries the material name.
		if (entry.rank == eRank_Shared && !namedFolders.contains(entry.folder))
			entry.proposal.selected = false;
		result.proposals.push_back(entry.proposal);
	}
}

QString StripMaterialExtension(QString name)
{
	if (name.endsWith(".cryasset", Qt::CaseInsensitive))
		name.chop(9);
	if (name.endsWith(".mtl", Qt::CaseInsensitive))
		name.chop(4);
	return name;
}

CMaterial* LoadEditorMaterial(const QString& material)
{
	CMaterial* pMaterial = GetIEditor()->GetMaterialManager()->LoadMaterial(QtUtil::ToString(StripMaterialExtension(material)), false);
	return pMaterial && !pMaterial->IsDummy() ? pMaterial : nullptr;
}

const SSlotInfo* FindSlot(const QString& name)
{
	for (const SSlotInfo& slot : kSlots)
	{
		if (name.compare(QLatin1String(slot.name), Qt::CaseInsensitive) == 0)
			return &slot;
	}
	return nullptr;
}

//! Adds offset bump mapping unless the material already uses a height based technique.
void EnableHeightFeature(CMaterial* pMaterial)
{
	const string shader = pMaterial->GetShaderName();
	if (shader.CompareNoCase("Illum") != 0)
		return;
	const uint64 offset = gEnv->pRenderer->EF_GetShaderGlobalMaskGenFromString(shader.c_str(), "%OFFSET_BUMP_MAPPING");
	const uint64 anyHeight = gEnv->pRenderer->EF_GetShaderGlobalMaskGenFromString(shader.c_str(),
	  "%OFFSET_BUMP_MAPPING%PARALLAX_OCCLUSION_MAPPING%DISPLACEMENT_MAPPING");
	const uint64 mask = pMaterial->GetShaderGenMask();
	if (offset != 0 && (mask & anyHeight) == 0)
		pMaterial->SetShaderGenMaskFromUI(mask | offset);
}
}

SLinkResult ProposeLinks(const QString& material, const SLinkOptions& options)
{
	using namespace Private_MaterialLinker;

	SLinkResult result;
	const QDir assets = GetAssetsDir();

	CMaterial* pRoot = nullptr;
	if (material.trimmed().isEmpty())
	{
		pRoot = GetIEditor()->GetMaterialManager()->GetCurrentMaterial();
		if (pRoot && pRoot->IsPureChild() && pRoot->GetParent())
			pRoot = pRoot->GetParent();
		if (!pRoot || pRoot->IsDummy())
		{
			result.error = QObject::tr("No material is selected in the Material Editor.");
			return result;
		}
	}
	else
	{
		QString name = QDir::fromNativeSeparators(material.trimmed());
		if (QFileInfo(name).isAbsolute())
		{
			name = assets.relativeFilePath(name);
			if (name.startsWith("..") || QFileInfo(name).isAbsolute())
			{
				result.error = QObject::tr("The material is outside the project asset folder: %1").arg(material);
				return result;
			}
		}
		pRoot = LoadEditorMaterial(name);
		if (!pRoot)
		{
			result.error = QObject::tr("Could not load the material: %1").arg(material);
			return result;
		}
	}
	const QString materialName = QtUtil::ToQString(pRoot->GetName());
	result.material = materialName + ".mtl";

	SAliasTable table;
	QString tableError;
	if (!LoadAliasTable(table, tableError))
	{
		result.error = tableError;
		return result;
	}

	const QString fileName = materialName.section('/', -1);
	std::vector<STargetMaterial> targets;
	if (pRoot->IsMultiSubMaterial())
	{
		for (int i = 0; i < pRoot->GetSubMaterialCount(); ++i)
		{
			CMaterial* pSub = pRoot->GetSubMaterial(i);
			if (pSub && pSub->GetShaderName().CompareNoCase("NoDraw") != 0)
				targets.push_back({ pSub, i, QtUtil::ToQString(pSub->GetName()).section('/', -1) });
		}
	}
	else
	{
		targets.push_back({ pRoot, -1, fileName });
	}

	const QString materialDirectory = QFileInfo(assets.filePath(result.material)).absolutePath();
	QString searchDirectory = QDir::fromNativeSeparators(options.searchFolder.trimmed());
	if (!searchDirectory.isEmpty())
	{
		if (QFileInfo(searchDirectory).isRelative())
			searchDirectory = assets.filePath(searchDirectory);
		searchDirectory = QDir(searchDirectory).absolutePath();
		const QString relative = assets.relativeFilePath(searchDirectory);
		if (!QDir(searchDirectory).exists())
			result.warnings << QObject::tr("The search folder does not exist: %1").arg(searchDirectory);
		else if (relative.startsWith("..") || QFileInfo(relative).isAbsolute())
			result.warnings << QObject::tr("Textures outside the project asset folder cannot be linked: %1").arg(searchDirectory);
	}

	// Textures already in use point to their siblings, also when they live far from the material.
	std::vector<std::vector<SLinkedTexture>> linked(targets.size());
	QSet<QString> linkedFolders;
	QStringList linkedDirectories;
	for (size_t i = 0; i < targets.size(); ++i)
	{
		for (const SSlotInfo& slot : kSlots)
		{
			const QString current = GetTexture(targets[i].pMaterial, slot.slot);
			if (slot.type == EMapType::Detail || IsPlaceholder(current) || !TextureExists(current))
				continue;
			const QFileInfo file(assets.filePath(current));
			const SClassifiedName name = ClassifyName(file.completeBaseName().toUtf8().toStdString(), table);
			if (name.type == EMapType::Unknown || name.base.empty())
				continue;
			const QString directory = QDir::cleanPath(file.absolutePath());
			linked[i].push_back({ directory.toLower(), Compact(Unify(QString::fromStdString(name.base))) });
			linkedFolders.insert(directory.toLower());
			linkedDirectories << directory;
		}
	}

	CTextureIndex index(assets, table, options.acceptNonStandardNames);
	if (QDir(materialDirectory).exists())
		index.Add(materialDirectory, kMaterialFolderDepth);
	// Parent folders: only their own files and their texture folders, never above the asset folder.
	QDir parent(materialDirectory);
	for (int level = 0; level <= 2; ++level)
	{
		const QString relative = assets.relativeFilePath(parent.absolutePath());
		if (relative.startsWith("..") || !parent.exists())
			break;
		if (level > 0)
			index.Add(parent.absolutePath(), 0);
		if (level < 2)
		{
			for (const QFileInfo& child : parent.entryInfoList(QDir::Dirs | QDir::NoDotAndDotDot | QDir::NoSymLinks))
			{
				if (IsTextureFolderName(child.fileName()))
					index.Add(child.absoluteFilePath(), kParentTextureDepth);
			}
		}
		if (relative.isEmpty() || relative == "." || !parent.cdUp())
			break;
	}
	for (const QString& directory : linkedDirectories)
		index.Add(directory, 0);
	if (!searchDirectory.isEmpty() && QDir(searchDirectory).exists())
		index.Add(searchDirectory, kSearchFolderDepth);
	if (index.IsTruncated())
		result.warnings << QObject::tr("The search stopped after %1 files. Choose a smaller search folder.").arg(kMaxVisitedFiles);

	for (size_t i = 0; i < targets.size(); ++i)
	{
		ProposeForMaterial(targets[i], fileName, index.GetCandidates(), linked[i], QDir::cleanPath(materialDirectory).toLower(),
		                   searchDirectory.toLower(), linkedFolders, options, result);
	}
	return result;
}

namespace Private_MaterialLinker
{
bool ChangeMaterial(SLinkResult& result, const SLinkOptions& options, bool save, QString& error)
{
	CMaterial* pRoot = LoadEditorMaterial(result.material);
	if (!pRoot)
	{
		error = QObject::tr("Could not load the material: %1").arg(result.material);
		return false;
	}

	struct SChange
	{
		CMaterial*       pMaterial;
		const SSlotInfo* pSlot;
		SSlotProposal*   pProposal;
	};
	// Resolve every selected row before touching the material, so a stale proposal changes nothing.
	std::vector<SChange> changes;
	for (SSlotProposal& proposal : result.proposals)
	{
		if (!proposal.selected)
			continue;
		CMaterial* pMaterial = nullptr;
		if (proposal.subMaterial < 0)
		{
			if (!pRoot->IsMultiSubMaterial())
				pMaterial = pRoot;
		}
		else if (proposal.subMaterial < pRoot->GetSubMaterialCount())
		{
			pMaterial = pRoot->GetSubMaterial(proposal.subMaterial);
			if (pMaterial && QtUtil::ToQString(pMaterial->GetName()).section('/', -1) != proposal.materialName)
				pMaterial = nullptr;
		}
		const SSlotInfo* pSlot = FindSlot(proposal.slot);
		if (!pMaterial || !pSlot || proposal.proposedFile.isEmpty())
		{
			error = QObject::tr("The material changed since the analysis: %1 %2").arg(proposal.materialName, proposal.slot);
			return false;
		}
		changes.push_back({ pMaterial, pSlot, &proposal });
	}
	if (changes.empty())
	{
		error = QObject::tr("No proposal is selected.");
		return false;
	}

	pRoot->UpdateFileAttributes();
	if (!pRoot->CanModify())
	{
		error = QObject::tr("The material is read-only, inside a package or not checked out: %1").arg(result.material);
		return false;
	}

	std::vector<CMaterial*> materials;
	for (const SChange& change : changes)
	{
		if (std::find(materials.begin(), materials.end(), change.pMaterial) == materials.end())
			materials.push_back(change.pMaterial);
	}

	const char* const szUndoName = save ? "Link Textures" : "Preview Texture Links";
	CUndo undo(szUndoName);
	for (CMaterial* pMaterial : materials)
	{
		pMaterial->RecordUndo(szUndoName, true);
		SInputShaderResources& resources = pMaterial->GetShaderResources();
		bool heightLinked = false;
		for (const SChange& change : changes)
		{
			if (change.pMaterial != pMaterial)
				continue;
			// SetName keeps the string allocation inside the module that owns the resources.
			resources.m_Textures[change.pSlot->slot].SetName(change.pProposal->proposedFile.toUtf8().constData());
			heightLinked = heightLinked || change.pSlot->slot == EFTT_HEIGHT;
			if (!options.adjustMaterialParameters)
				continue;
			if (change.pSlot->slot == EFTT_SPECULAR)
			{
				// The specular map carries the reflectance, so the colour must not scale it down.
				ColorF& specular = resources.m_LMaterial.m_Specular;
				specular = ColorF(1.0f, 1.0f, 1.0f, specular.a);
			}
			else if (change.pSlot->slot == EFTT_NORMALS && TextureIdentity(change.pProposal->proposedFile).endsWith("_ddna"))
			{
				// The gloss stored with the normal map is multiplied by the material smoothness.
				resources.m_LMaterial.m_Smoothness = 255.0f;
			}
		}
		if (heightLinked && options.enableHeightFeature)
			EnableHeightFeature(pMaterial);
		pMaterial->Update();
	}

	if (save && !pRoot->Save())
	{
		undo.Cancel();
		error = QObject::tr("Could not save the material: %1").arg(result.material);
		return false;
	}
	for (CMaterial* pMaterial : materials)
	{
		pMaterial->NotifyPropertiesUpdated();
		pMaterial->NotifyChanged();
	}
	// After a preview the table keeps showing what is saved on disk.
	for (const SChange& change : changes)
	{
		if (save)
			change.pProposal->currentFile = change.pProposal->proposedFile;
	}
	return true;
}
}

bool ApplyLinks(SLinkResult& result, const SLinkOptions& options, QString& error)
{
	return Private_MaterialLinker::ChangeMaterial(result, options, true, error);
}

bool PreviewLinks(SLinkResult& result, const SLinkOptions& options, QString& error)
{
	return Private_MaterialLinker::ChangeMaterial(result, options, false, error);
}

QJsonObject LinkResultToJson(const SLinkResult& result)
{
	QJsonArray proposals;
	for (const SSlotProposal& proposal : result.proposals)
	{
		QJsonObject entry;
		entry["sub_material"] = proposal.subMaterial;
		entry["material_name"] = proposal.materialName;
		entry["slot"] = proposal.slot;
		entry["current_file"] = proposal.currentFile;
		entry["proposed_file"] = proposal.proposedFile;
		entry["confidence"] = static_cast<double>(proposal.confidence);
		entry["selected"] = proposal.selected;
		proposals.append(entry);
	}
	QJsonObject json;
	json["material"] = result.material;
	json["proposals"] = proposals;
	json["warnings"] = QJsonArray::fromStringList(result.warnings);
	json["error"] = result.error;
	return json;
}
}
// End of Code Modification - Texture Toolkit Material Linking
