// Copyright 2026 Mazabodo. Custom addition to CRYENGINE 5.7.1, shared with the CRYENGINE community.
// Anyone interested is welcome to use and improve it.

// Code Modification - Texture Toolkit Alias Files: Load the editable name lists from Editor/TextureToolkit/NameAliases.
#include "StdAfx.h"
#include "NameAliasLibrary.h"

#include "Core/NameClassifier.h"

#include <CryString/CryPath.h>
#include <CrySystem/ISystem.h>
#include <CrySystem/XML/IXml.h>

#include <QDir>

#include <set>

namespace TextureToolkit
{
namespace
{
void Warn(const QString& message)
{
	CryWarning(VALIDATOR_MODULE_EDITOR, VALIDATOR_WARNING, "Texture Toolkit: %s", message.toUtf8().constData());
}

// Each <Alias name=""> child of a <Type> or <Packed> block.
void AddAliases(const XmlNodeRef& block, const SAlias& prototype, const QString& file, std::set<std::string>& tokens, SAliasTable& table)
{
	for (int i = 0; i < block->getChildCount(); ++i)
	{
		const XmlNodeRef node = block->getChild(i);
		if (!node->isTag("Alias"))
			continue;

		SAlias alias = prototype;
		alias.token = NormalizeToken(node->getAttr("name"));
		node->getAttr("standardOutput", alias.standardOutput);
		if (alias.token.empty())
			continue;
		// A name must mean one thing only; the first definition stays.
		if (!tokens.insert(alias.token).second)
		{
			Warn(QString("alias '%1' in %2 is already defined and was skipped.").arg(QString::fromUtf8(alias.token.c_str()), file));
			continue;
		}
		table.aliases.push_back(alias);
	}
}

void AddMarkers(const XmlNodeRef& block, SAliasTable& table)
{
	for (int i = 0; i < block->getChildCount(); ++i)
	{
		const XmlNodeRef node = block->getChild(i);
		const std::string token = NormalizeToken(node->getAttr("name"));
		if (token.empty())
			continue;
		if (node->isTag("OpenGlNormal"))
			table.openGlNormalMarkers.push_back(token);
		else if (node->isTag("DirectXNormal"))
			table.directXNormalMarkers.push_back(token);
		else if (node->isTag("Ignored"))
			table.ignoredMarkers.push_back(token);
	}
}
} // namespace

QString GetAliasFolder()
{
	const QDir engineRoot(QString::fromUtf8(PathUtil::GetEnginePath().c_str()));
	return engineRoot.filePath("Editor/TextureToolkit/NameAliases");
}

bool LoadAliasTable(SAliasTable& table, QString& error)
{
	table = SAliasTable();
	const QDir folder(GetAliasFolder());
	std::set<std::string> tokens;

	for (const QString& fileName : folder.entryList(QStringList("*.xml"), QDir::Files, QDir::Name))
	{
		const XmlNodeRef root = GetISystem()->LoadXmlFromFile(folder.filePath(fileName).toUtf8().constData());
		if (!root || !root->isTag("NameAliases"))
		{
			Warn(QString("%1 is not a readable <NameAliases> file and was skipped.").arg(fileName));
			continue;
		}

		for (int i = 0; i < root->getChildCount(); ++i)
		{
			const XmlNodeRef block = root->getChild(i);
			SAlias prototype;
			if (block->isTag("Type"))
			{
				prototype.type = FindMapType(block->getAttr("name"));
				if (prototype.type == EMapType::Unknown || prototype.type == EMapType::Packed)
				{
					Warn(QString("unknown map type '%1' in %2.").arg(QString::fromUtf8(block->getAttr("name")), fileName));
					continue;
				}
				AddAliases(block, prototype, fileName, tokens, table);
			}
			else if (block->isTag("Packed"))
			{
				prototype.type = EMapType::Packed;
				const char* const channelNames[4] = { "r", "g", "b", "a" };
				for (int c = 0; c < 4; ++c)
					prototype.layout.channel[c] = FindMapType(block->getAttr(channelNames[c]));
				AddAliases(block, prototype, fileName, tokens, table);
			}
			else if (block->isTag("Markers"))
			{
				AddMarkers(block, table);
			}
		}
	}

	if (table.aliases.empty())
	{
		error = QString("No texture name alias was found in %1").arg(QDir::toNativeSeparators(folder.absolutePath()));
		return false;
	}
	return true;
}
}
// End of Code Modification - Texture Toolkit Alias Files
