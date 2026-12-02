// Copyright 2018-2021 Crytek GmbH / Crytek Group. All rights reserved.

#include "StdAfx.h"
#include "Utils.h"
// Code Modification - Engine Project List: Identity shared with the GameLauncher.
#include <CrySystem/EngineProjectListId.h>
// End of Code Modification - Engine Project List
#include "SplashScreen.h"
#include "ProjectManagement/Data/ProjectManager.h"

#include <CryIcon.h>
#include <FileUtils.h>
#include <PathUtils.h>
#include <QtUtil.h>

#include <CrySystem/SystemInitParams.h>
#include <CrySerialization/yasli/JSONIArchive.h>
#include <CryString/CryStringUtils.h>

#include <QApplication>
#include <QCryptographicHash>
#include <QDirIterator>
#include <QEventLoop>
#include <QFileInfo>
#include <QSettings>
#include <QStandardPaths>
#include <QTextStream>
#include <QTimer>

string FindCryEngineRootFolder()
{
	QDir dir(qApp->applicationDirPath());
	while (dir.exists())
	{

		QDirIterator iterator(dir.absolutePath(), QStringList() << "cryengine.cryengine", QDir::Files);
		if (iterator.hasNext())
		{
			return QtUtil::ToString(dir.absolutePath());
		}

		if (!dir.cdUp())
		{
			break;
		}
	}

	return "";
}

bool IsProjectSpecifiedInSystemConfig(const string& engineFolder)
{
	const string fileName = PathUtil::Make(engineFolder, "system.cfg");

	QFile configFile(fileName.c_str());
	if (!configFile.open(QIODevice::ReadOnly))
	{
		return false;
	}

	QTextStream stream(&configFile);
	while (!stream.atEnd())
	{
		QString line = stream.readLine();
		
		//Simplest check: the line should be started from it, and not commented
		if (0 == line.indexOf("sys_project"))
		{
			return true;
		}
	}
	
	return false;
}

string FindProjectInFolder(const string& folder)
{
	QFileInfo fileInfo(PathUtil::AddSlash(folder).c_str());
	QDirIterator iterator(fileInfo.absolutePath(), QStringList() << "*.cryproject", QDir::Files);
	if (!iterator.hasNext())
	{
		return "";
	}

	iterator.next();
	return QtUtil::ToString(iterator.fileInfo().absoluteFilePath());
}

// Code Modification - Sandbox Session Restore: Keep startup state isolated by engine installation and project path.
QString GetSandboxProjectSettingsKey(const char* projectFile)
{
	const QFileInfo info(QString::fromUtf8(projectFile));
	const QString canonical = info.canonicalFilePath();
	const auto path = QDir::cleanPath(canonical.isEmpty() ? info.absoluteFilePath() : canonical).toCaseFolded();
	return QString::fromLatin1(QCryptographicHash::hash(path.toUtf8(), QCryptographicHash::Sha256).toHex());
}

static QString SandboxStartupSettingsKey(const QString& key)
{
	static const auto engineKey = GetSandboxProjectSettingsKey(FindCryEngineRootFolder().c_str());
	return QStringLiteral("SandboxStartup/%1/%2").arg(engineKey, key);
}

QVariant GetSandboxStartupSetting(const QString& key, const QVariant& defaultValue)
{
	return QSettings().value(SandboxStartupSettingsKey(key), defaultValue);
}

void SetSandboxStartupSetting(const QString& key, const QVariant& value)
{
	QSettings settings;
	settings.setValue(SandboxStartupSettingsKey(key), value);
	settings.sync();
}

int GetSandboxStartupCVar(const char* name)
{
	const auto arguments = QCoreApplication::arguments();
	const int index = arguments.lastIndexOf(QStringLiteral("+") + QString::fromLatin1(name));
	if (index >= 0 && index + 1 < arguments.size())
	{
		bool valid = false;
		const int value = arguments[index + 1].toInt(&valid);
		if (valid)
			return value != 0;
	}
	return GetSandboxStartupSetting(QString::fromLatin1(name), 1).toInt() != 0;
}

static bool WaitForStartupProjectCancel()
{
	SplashScreen::SetText("Opening saved project. Press Esc for Project Browser.");
	QEventLoop loop;
	QTimer polling;
	bool cancelled = false;
	QObject::connect(&polling, &QTimer::timeout, &loop, [&loop, &cancelled]()
	{
		if (GetAsyncKeyState(VK_ESCAPE) & 0x8000)
		{
			cancelled = true;
			loop.quit();
		}
	});
	polling.start(15);
	QTimer::singleShot(2000, &loop, &QEventLoop::quit);
	loop.exec();
	if (cancelled)
		SplashScreen::SetText("Opening Project Browser...");
	return cancelled;
}
// End of Code Modification - Sandbox Session Restore

string AskUserToSpecifyProject(QWidget* pParent, bool runOnSandboxInit, CSelectProjectDialog::Tab tabToShow)
{
	// Code Modification - Sandbox Session Restore: Resolve the saved project without building the browser views on every startup.
	if (runOnSandboxInit && tabToShow == CSelectProjectDialog::Tab::Open && GetSandboxStartupCVar("ed_autoLoadProject"))
	{
		const CProjectManager projects;
		const QFileInfo pinned(QString::fromUtf8(projects.GetStartupProject().c_str()));
		const QFileInfo recent(GetSandboxStartupSetting("LastProject").toString());
		const auto project = pinned.isFile() ? pinned : recent;
		if (project.isFile() && project.suffix().compare("cryproject", Qt::CaseInsensitive) == 0 && !WaitForStartupProjectCancel())
			return QtUtil::ToString(project.absoluteFilePath());
	}
	// End of Code Modification - Sandbox Session Restore

	CSelectProjectDialog dlg(pParent, runOnSandboxInit, tabToShow);
	if (dlg.exec() != QDialog::Accepted)
	{
		return "";
	}

	return dlg.GetPathToProject();
}

void AppendProjectPathToCommandLine(const string& projectPath, SSystemInitParams& systemParams)
{
	// Code Modification - Sandbox Session Restore: Saved project paths are stored without command-line quoting.
	const bool quoted = projectPath.length() >= 2 && projectPath.front() == '"' && projectPath.back() == '"';
	cry_strcat(systemParams.szSystemCmdLine, " -project ");
	if (!quoted)
		cry_strcat(systemParams.szSystemCmdLine, "\"");
	cry_strcat(systemParams.szSystemCmdLine, projectPath);
	if (!quoted)
		cry_strcat(systemParams.szSystemCmdLine, "\"");
	// End of Code Modification - Sandbox Session Restore
}

string GetCryEngineProgramDataFolder()
{
	PWSTR programData;
	if (SHGetKnownFolderPath(FOLDERID_ProgramData, 0, nullptr, &programData) != S_OK)
		return false;

	const string cryEngineProgramDataFolder = PathUtil::Make(CryStringUtils::WStrToUTF8(programData), "Crytek/CRYENGINE/");
	CoTaskMemFree(programData);
	return cryEngineProgramDataFolder;
}

// Code Modification - Engine Project List: The list folder is named after this engine copy's root folder, the same
// identity the GameLauncher uses for its registry key (see EngineProjectListId.h).
string GetEngineProjectListFolder()
{
	const string engineRoot = FindCryEngineRootFolder();
	return PathUtil::Make(GetCryEngineProgramDataFolder(), ("Engine_" + GetEngineProjectListId(engineRoot.c_str())).c_str()) + "/";
}
// End of Code Modification - Engine Project List

SCryEngineVersion::SCryEngineVersion()
	: versionMajor(-1)
	, versionMinor(-1)
	, versionBuild(-1)
{}

void SCryEngineVersion::Serialize(Serialization::IArchive& ar)
{
	ar(id, "id");
	ar(name, "name");
	ar(version, "version");

	if (ar.isInput())
	{
		if (!IsValid())
		{
			CRY_ASSERT(false);
			// all will be -1, and will not match current verions;
			return;
		}

		versionMajor = version[0] - '0';
		versionMinor = version[2] - '0';

		string str = version.substr(4);
		std::string stdStr(str);
		versionBuild = std::stoi(stdStr);
	}
}

int SCryEngineVersion::GetVersionMajor() const
{
	return versionMajor;
}

int SCryEngineVersion::GetVersionMinor() const
{
	return versionMinor;
}

int SCryEngineVersion::GetBuild() const
{
	return versionBuild;
}

string SCryEngineVersion::GetVersionShort() const
{
	if (!IsValid())
	{
		CRY_ASSERT(false);
		// This version will not match all supported versions
		return version;
	}

	return version.substr(0, 3);
}

bool SCryEngineVersion::Equal(const SCryEngineVersion& other, bool exactMatch) const
{
	if (GetVersionMajor() != other.GetVersionMajor())
	{
		return false;
	}

	if (GetVersionMinor() != other.GetVersionMinor())
	{
		return false;
	}

	if (exactMatch)
	{
		return id.CompareNoCase(other.id) == 0;
	}

	return true;
}

bool SCryEngineVersion::IsValid() const
{
	// Format: "5.5.0"
	return !id.empty() && !name.empty() && version.length() == 5 && version[1] == '.' && version[3] == '.';
}

SCryEngineVersion GetCurrentCryEngineVersion()
{
	const string strPathToConfig = PathUtil::Make(FindCryEngineRootFolder(), "cryengine.cryengine");

	yasli::JSONIArchive ia;
	ia.load(strPathToConfig);

	// Need a particular child of a Json file
	struct SWrapper
	{
		void Serialize(Serialization::IArchive& ar)
		{
			ar(version, "info");
		}

		SCryEngineVersion version;
	};

	SWrapper wrapper;
	ia(wrapper);
	return wrapper.version;
}

QString GetDefaultProjectsRootFolder()
{
	QStringList lst = QStandardPaths::standardLocations(QStandardPaths::DocumentsLocation);
	CRY_ASSERT(!lst.empty());

	return lst[0] + "/CRYENGINE Projects";
}

CryIcon GetProjectThumbnail(const string& projectFolder, const char* szDefaultIconFile)
{
	string thumbnailFileName = PathUtil::Make(projectFolder, "Thumbnail.png");
	if (FileUtils::FileExists(thumbnailFileName))
	{
		return CryIcon(thumbnailFileName.c_str());
	}

	return CryIcon(szDefaultIconFile);
}
