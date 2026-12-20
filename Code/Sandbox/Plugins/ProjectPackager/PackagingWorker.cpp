// Copyright 2026 Mazabodo. Custom addition to CRYENGINE 5.7.1, shared with the CRYENGINE community.
// Anyone interested is welcome to use and improve it.
// ProjectPackager — Background Packaging Worker

#include "StdAfx.h"
#include "PackagingWorker.h"
#include "PakCreator.h"

#include <QDir>
#include <QDirIterator>
#include <QFile>
#include <QFileInfo>
#include <QHash>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QObject>
#include <QProcess>
#include <QThread>
#include <QTimer>
#include <QRegularExpression>
#include <QSaveFile>
#include <QSet>
#include <QTemporaryDir>
#include <QLockFile>
#include <winioctl.h>
// Code Modification - Packaged Pak Encryption: The tool stores the public key length as little-endian.
#include <QtEndian>
#include <stdexcept>

// Code Modification - Pak Encryption Tool Discovery: Keep the executable and key.dat working directory paired.
namespace
{
// Code Modification - Project Packager: Legacy RC converters need an ASCII working path even when the editor and CryPak support Unicode.
class CResourceCompilerPath
{
public:
	explicit CResourceCompilerPath(const QString& directory)
		: m_path(QDir(directory).absolutePath())
	{
		if (IsAscii(m_path))
			return;

		const QString nativePath = QDir::toNativeSeparators(m_path);
		wchar_t shortPath[MAX_PATH] = {};
		const DWORD shortLength = GetShortPathNameW(reinterpret_cast<LPCWSTR>(nativePath.utf16()), shortPath, MAX_PATH);
		if (shortLength > 0 && shortLength < MAX_PATH && IsAscii(QString::fromWCharArray(shortPath)))
		{
			m_path = QDir::fromNativeSeparators(QString::fromWCharArray(shortPath));
			return;
		}

		QTemporaryDir temporary(QDir::tempPath() + "/cry-rc-XXXXXX");
		if (!temporary.isValid() || !IsAscii(temporary.path()))
			throw std::runtime_error("Resource Compiler requires an ASCII temporary directory for this project path.");

		const QString alias = temporary.filePath("project");
		if (!QDir().mkdir(alias))
			throw std::runtime_error("Could not create the Resource Compiler path alias.");

		const QString nativeAlias = QDir::toNativeSeparators(alias);
		const auto aliasName = reinterpret_cast<LPCWSTR>(nativeAlias.utf16());
		const HANDLE directoryHandle = CreateFileW(aliasName, GENERIC_WRITE, 0, nullptr, OPEN_EXISTING,
			FILE_FLAG_OPEN_REPARSE_POINT | FILE_FLAG_BACKUP_SEMANTICS, nullptr);

		struct SMountPoint
		{
			DWORD tag;
			WORD dataLength;
			WORD reserved;
			WORD substituteOffset;
			WORD substituteLength;
			WORD printOffset;
			WORD printLength;
			wchar_t names[2 * MAX_PATH + 8];
		};
		SMountPoint point = {};
		const QString substitute = QStringLiteral("\\??\\") + nativePath;
		const int namesLength = (substitute.size() + nativePath.size() + 2) * sizeof(wchar_t);
		bool created = false;
		if (directoryHandle != INVALID_HANDLE_VALUE)
		{
			if (namesLength <= sizeof(point.names))
			{
				point.tag = IO_REPARSE_TAG_MOUNT_POINT;
				point.dataLength = 4 * sizeof(WORD) + namesLength;
				point.substituteLength = substitute.size() * sizeof(wchar_t);
				point.printOffset = point.substituteLength + sizeof(wchar_t);
				point.printLength = nativePath.size() * sizeof(wchar_t);
				memcpy(point.names, substitute.utf16(), point.substituteLength);
				memcpy(reinterpret_cast<char*>(point.names) + point.printOffset, nativePath.utf16(), point.printLength);
				DWORD bytesReturned = 0;
				created = DeviceIoControl(directoryHandle, FSCTL_SET_REPARSE_POINT, &point,
					8 + point.dataLength, nullptr, 0, &bytesReturned, nullptr) != FALSE;
			}
			CloseHandle(directoryHandle);
		}

		if (!created)
		{
			RemoveDirectoryW(aliasName);
			throw std::runtime_error("Could not map the project to an ASCII path for Resource Compiler.");
		}

		// Remove the junction itself before touching its parent. Never recurse into the project through the alias.
		temporary.setAutoRemove(false);
		m_alias = nativeAlias;
		m_temporaryDirectory = temporary.path();
		m_path = alias;
	}

	~CResourceCompilerPath()
	{
		if (!m_alias.isEmpty() && RemoveDirectoryW(reinterpret_cast<LPCWSTR>(m_alias.utf16())))
			QDir().rmdir(m_temporaryDirectory);
	}

	const QString& GetPath() const { return m_path; }

private:
	static bool IsAscii(const QString& path)
	{
		for (const QChar character : path)
		{
			if (character.unicode() > 127)
				return false;
		}
		return true;
	}

	QString m_path;
	QString m_alias;
	QString m_temporaryDirectory;
};
// End of Code Modification - Project Packager

// Code Modification - Project Packager: Report filesystem errors before marking a stage complete.
void RemoveOutputDirectory(const QString& path)
{
	QDir directory(path);
	if (directory.exists() && (QFileInfo(path).isSymLink() || !directory.removeRecursively()))
		throw std::runtime_error(QString("Could not safely remove %1").arg(path).toStdString());
}

void CopyFileReplacing(const QString& source, const QString& target)
{
	QFile input(source);
	if (!QDir().mkpath(QFileInfo(target).absolutePath()) || !input.open(QIODevice::ReadOnly))
		throw std::runtime_error(QString("Could not copy %1 to %2").arg(source, target).toStdString());
	QSaveFile output(target);
	if (!output.open(QIODevice::WriteOnly))
		throw std::runtime_error(QString("Could not open %1").arg(target).toStdString());
	while (!input.atEnd())
	{
		const QByteArray data = input.read(1024 * 1024);
		if (data.isEmpty() || output.write(data) != data.size())
			throw std::runtime_error(QString("Could not copy %1 to %2").arg(source, target).toStdString());
	}
	if (!output.commit())
		throw std::runtime_error(QString("Could not replace %1").arg(target).toStdString());
}

void WriteFile(const QString& path, const QByteArray& data)
{
	QSaveFile file(path);
	if (!file.open(QIODevice::WriteOnly) || file.write(data) != data.size() || !file.commit())
		throw std::runtime_error(QString("Could not write %1").arg(path).toStdString());
}
// End of Code Modification - Project Packager


QString ResolvePakEncryptDirectory(const QString& engineDir)
{
	const QString rootDirectory = engineDir + "/Tools/PakEncrypt";
	for (const QString& directory : { rootDirectory, rootDirectory + "/win_x64", rootDirectory + "/win_x86" })
	{
		if (QFile::exists(directory + "/PakEncrypt.exe") && QFile::exists(directory + "/key.dat"))
			return directory;
	}

	return QString();
}

// Code Modification - Packaged Pak Encryption: Reject an incompatible runtime before Clean Dir can discard a working package.
void ValidatePakEncryptionRuntime(const SPackagingParams& params)
{
	const QString toolDirectory = ResolvePakEncryptDirectory(params.engineDir);
	if (toolDirectory.isEmpty())
		throw std::runtime_error("PakEncrypt.exe and key.dat were not found in a supported tools directory.");

	QFile keyFile(toolDirectory + "/key.dat");
	if (!keyFile.open(QIODevice::ReadOnly))
		throw std::runtime_error("Could not open the local PakEncrypt key file.");
	constexpr int keyLengthFieldSize = sizeof(quint32);
	const QByteArray sizeBytes = keyFile.read(keyLengthFieldSize);
	if (sizeBytes.size() != keyLengthFieldSize)
		throw std::runtime_error("The local PakEncrypt key file has an incomplete public key length.");
	const auto publicKeySize = qFromLittleEndian<quint32>(reinterpret_cast<const uchar*>(sizeBytes.constData()));
	if (publicKeySize == 0 || publicKeySize > 1024)
		throw std::runtime_error("The local PakEncrypt key file has an invalid public key length.");
	const QByteArray publicKey = keyFile.read(publicKeySize);
	if (publicKey.size() != static_cast<int>(publicKeySize))
		throw std::runtime_error("The local PakEncrypt key file has an incomplete public key.");

	const bool isRelease = params.binaryConfiguration == EPackagingBinaryConfiguration::Release;
	const QString runtimeDir = params.doBuild
		? params.engineDir + (isRelease ? "/bin/win_x64_release" : "/bin/win_x64")
		: params.projectDir + "/_RELEASE_/Bin";
	if (params.doClean && !params.doBuild)
		throw std::runtime_error("Enable Copy Binaries when using Clean Dir with Encrypt (.pak) to deploy a compatible runtime.");
	QFile runtime(runtimeDir + "/CrySystem.dll");
	if (!runtime.open(QIODevice::ReadOnly) || !runtime.readAll().contains(publicKey))
		throw std::runtime_error(QString("CrySystem.dll in %1 does not have the active PakEncrypt public key. Build CrySystem in the selected configuration with the matching key.h, and enable Copy Binaries.")
			.arg(runtimeDir).toStdString());
}
// End of Code Modification - Packaged Pak Encryption
}
// End of Code Modification - Pak Encryption Tool Discovery

// -------------------------------------------------------------------------
QString ResolveProjectPackagerEncryptionDirectory(const QString& engineDir)
{
	return ResolvePakEncryptDirectory(engineDir);
}

CPackagingWorker::CPackagingWorker(QObject* pParent)
	: QObject(pParent)
	, m_cancelFlag(0)
{
}

void CPackagingWorker::SetParams(const SPackagingParams& params)
{
	m_params = params;
}

void CPackagingWorker::RequestCancel()
{
	m_cancelFlag.store(1);
}

bool CPackagingWorker::IsCancelled() const
{
	return m_cancelFlag.load() != 0;
}

void CPackagingWorker::CheckCancel()
{
	if (IsCancelled())
		throw std::runtime_error("Cancelled by user.");
}

void CPackagingWorker::Log(const QString& msg)
{
	LogMessage(msg);
}

void CPackagingWorker::Progress(int pct, const QString& status)
{
	ProgressChanged(pct, status);
}

// Code Modification - Project Packager: Resolve assets from the descriptor and keep output paths inside the project.
QString CPackagingWorker::GetGameFolderName() const
{
	const QDir project(m_params.projectDir);
	const QStringList files = project.entryList({ "*.cryproject" }, QDir::Files);
	if (m_params.projectFile.isEmpty() && files.size() != 1)
		throw std::runtime_error("Select a directory with one .cryproject, or use the current Sandbox project.");
	QFile file(m_params.projectFile.isEmpty() ? project.filePath(files.first()) : m_params.projectFile);
	if (!file.open(QIODevice::ReadOnly))
		throw std::runtime_error("Could not open the .cryproject.");
	const QJsonObject descriptor = QJsonDocument::fromJson(file.readAll()).object();
	const QJsonArray assets = descriptor.value("content").toObject().value("assets").toArray();
	const QString folder = assets.isEmpty() ? QString() : QDir::fromNativeSeparators(assets.at(0).toString());
	const QStringList components = folder.split('/');
	const QStringList reserved = { "engine", "bin", "user", "_release_", "pak_pc", "rc_out_pc_pure", "rc_temp_textures" };
	if (folder.isEmpty() || QDir::isAbsolutePath(folder) || components.contains("..") || components.contains(".")
		|| reserved.contains(components.first().toLower()) || !QDir(project.filePath(folder)).exists()
		|| !QFileInfo(project.filePath(folder)).canonicalFilePath().startsWith(project.canonicalPath() + "/", Qt::CaseInsensitive))
	{
		throw std::runtime_error("The .cryproject asset directory must point to an existing directory inside the project.");
	}
	return folder;
}
// End of Code Modification - Project Packager

int CPackagingWorker::EstimateTotalFiles() const
{
	QString gameFolder = GetGameFolderName();
	QString gameDir = m_params.projectDir + "/" + gameFolder;
	int count = 0;
	if (QDir(gameDir).exists())
	{
		QDirIterator it(gameDir, QDir::Files | QDir::NoDotAndDotDot, QDirIterator::Subdirectories);
		while (it.hasNext()) { it.next(); count++; }
	}
	return count > 0 ? count : 1000;
}

// -------------------------------------------------------------------------
void CPackagingWorker::Run()
{
	m_prepareXmlPath.clear();
	try
	{
		// Code Modification - Project Packager: Validate inputs and serialize jobs that share the same output.
		if (!QDir(m_params.projectDir).exists() || !QDir(m_params.engineDir + "/Engine").exists())
			throw std::runtime_error("Select an existing CRYENGINE installation and project directory.");
		QLockFile lock(m_params.projectDir + "/.project-packager.lock");
		if (!lock.tryLock())
			throw std::runtime_error("A packaging job already owns this project's output.");
		const QString gameFolder = GetGameFolderName();
		for (const QString& level : m_params.checkedLevels)
		{
			const QString path = m_params.projectDir + "/" + gameFolder + "/Levels/" + level + "/level.pak";
			if ((m_params.doPack || m_params.doEncrypt) && !QFileInfo(path).isFile())
				throw std::runtime_error(QString("Export the selected level first: %1").arg(path).toStdString());
		}
		for (const QString& folder : { QString("_RELEASE_"), QString("pak_PC"), QString("rc_out_PC_pure"), QString("rc_temp_textures") })
		{
			if (QFileInfo(m_params.projectDir + "/" + folder).isSymLink())
				throw std::runtime_error(QString("Packaging output cannot be a directory link: %1").arg(folder).toStdString());
		}
		// End of Code Modification - Project Packager
		m_totalWeight = 0;
		if (m_params.doClean)       m_totalWeight += 5;
		if (m_params.doPrepare)     m_totalWeight += 35;
		if (m_params.doPack)        m_totalWeight += 35;
		if (m_params.doEncrypt)     m_totalWeight += 20;
		else if (m_params.doPack)   m_totalWeight += 10;
		if (m_params.doBuild)       m_totalWeight += 5;

		if (m_totalWeight == 0)
		{
			Log("[Error] Please select at least one job to run.");
			Finished(false);
			return;
		}

		// Code Modification - Packaged Pak Encryption: Validate the key and deployed runtime before modifying output files.
		if (m_params.doEncrypt)
			ValidatePakEncryptionRuntime(m_params);
		// End of Code Modification - Packaged Pak Encryption

		m_currentPct = 0.f;
		int estimatedFiles = EstimateTotalFiles();

		if (m_params.doClean)
		{
			CheckCancel();
			Progress((int)m_currentPct, "Cleaning old directories...");
			StageClean();
			m_currentPct += (5.f / m_totalWeight) * 100.f;
		}

		if (m_params.doPrepare)
		{
			CheckCancel();
			// Code Modification - Project Packager: A new RC run must start without stale converted assets.
			RemoveOutputDirectory(m_params.projectDir + "/rc_out_PC_pure");
			RemoveOutputDirectory(m_params.projectDir + "/rc_temp_textures");
			
			GeneratePrepareXML();
			float stepWeight = (35.f / m_totalWeight) * 100.f;
			Progress((int)m_currentPct, "Preparing Assets (RC.exe)...");
			
			const CResourceCompilerPath rcProject(m_params.projectDir);
			// Code Modification - Project Packager Log: Reserve progress for texture reduction so status never jumps backward.
			const float prepareWeight = m_params.textureReduceLevel > 0 ? stepWeight * 0.5f : stepWeight;
			RunRC({ "/p=PC", "/job=" + QDir(rcProject.GetPath()).filePath("rc_out_PC_pure/run_job_asset_preparing.xml") },
				rcProject.GetPath(), rcProject.GetPath() + "/rc_out_PC_pure/prepare_", "Asset preparation",
				m_currentPct, prepareWeight, estimatedFiles);
			// End of Code Modification - Project Packager Log

			// Cleanup the temporary XML immediately after use
			if (!m_prepareXmlPath.isEmpty() && QFile::exists(m_prepareXmlPath))
			{
				if (QFile::remove(m_prepareXmlPath))
					Log("Cleaned up temporary XML: " + m_prepareXmlPath);
				m_prepareXmlPath.clear();
			}
			
			if (m_params.textureReduceLevel > 0)
			{
				// Code Modification - Project Packager Log: Start the texture status at the end of preparation.
				StageTextureQuarantine(m_currentPct + prepareWeight, stepWeight - prepareWeight);
			}

			m_currentPct += stepWeight;
		}

		if (m_params.doPack)
		{
			CheckCancel();
			Progress((int)m_currentPct, "Packing Assets (Native C++)...");
			StagePack();
			m_currentPct += (35.f / m_totalWeight) * 100.f;
		}

		if (m_params.doPack && !m_params.doEncrypt)
		{
			CheckCancel();
			Progress((int)m_currentPct, "Copying paks to _RELEASE_ (no encryption)...");
			StageCopyPaksUnencrypted();
			m_currentPct += (10.f / m_totalWeight) * 100.f;
		}

		if (m_params.doEncrypt)
		{
			CheckCancel();
			Progress((int)m_currentPct, "Starting Dynamic Encryption (_RELEASE_)...");
			StageEncrypt();
			m_currentPct += (20.f / m_totalWeight) * 100.f;
		}

		if (m_params.doBuild)
		{
			CheckCancel();
			Progress((int)m_currentPct, "Copying Binaries and configs...");
			StageCopyBinaries();
			m_currentPct += (5.f / m_totalWeight) * 100.f;
		}

		CheckCancel();
		Finished(true);
	}
	catch (const std::exception& e)
	{
		Log(QString("PROCESS HALTED: %1").arg(e.what()));

		// Ensure cleanup on failure
		if (!m_prepareXmlPath.isEmpty() && QFile::exists(m_prepareXmlPath))
		{
			QFile::remove(m_prepareXmlPath);
			m_prepareXmlPath.clear();
		}

		Finished(false);
	}
}

// -------------------------------------------------------------------------
// Code Modification - Project Packager: Stop if the previous package is still in use.
void CPackagingWorker::StageClean()
{
	for (const QString& name : { QString("_RELEASE_"), QString("pak_PC"), QString("rc_out_PC_pure"), QString("rc_temp_textures") })
	{
		const QString path = m_params.projectDir + "/" + name;
		CheckCancel();
		RemoveOutputDirectory(path);
		Log("Cleaned output: " + path);
	}
}
// End of Code Modification - Project Packager

QString CPackagingWorker::GeneratePrepareXML()
{
	Log("Generating prepare XML template...");

	QString gameFolder = GetGameFolderName();

	QString textureJobs = m_params.textureReduceLevel == 0
		? "<Run Job=\"TexturesDdsJob\" />\n\t\t<Run Job=\"TexturesTifJob\" />"
		: "";

	QString prepareXml = QString(
R"(<?xml version="1.0" encoding="UTF-8"?>
<RCJobs>
	<DefaultProperties game="%1" l10n="localization" src="." trg="rc_out_${p}" pak_root="pak_${p}" />
	<DefaultProperties DataFolder="${game}" /> 
	<DefaultProperties LocalizationFolder="${l10n}" /> 
	<DefaultProperties P="PC" /> 
	<Properties Platform="${P}" /> 
	<DefaultProperties InputPath="${src}" /> 
	<DefaultProperties TempPath="${trg}" /> 
	<DefaultProperties OutputPath="${pak_root}" />
	<DefaultProperties VertexIndexFormat="u32" />
	<DefaultProperties CreateStartupCache="0" />
	<DefaultProperties CreateIntroMovies="0" />
	<Properties XmlFilterFile="${_rc_exe_folder}xmlfilter.txt" />
	<!-- Code Modification - ENV Packaging: The suffix also identifies binary animation envelopes, so preserve ENV files verbatim. -->
	<Properties XmlExtensions="*.animevents;*.adb;*.bspace;*.cdf;*.chrparams;*.comb;*.dlg;*.ent;*.fsq;*.fxl;*.ik;*.lmg;*.mtl;*.setup;*.xml;*.node;*.veg;*.lyr" />
	<!-- End of Code Modification - ENV Packaging -->
	<Properties CryassetType="*.cryasset" />
	<Properties CaxCryassetType="*.cax.cryasset" />
	<DefaultProperties TargetHasEditor="0" />
	<If TargetHasEditor="">
		<If Platform="PC"><Properties TargetHasEditor="0" /></If>
		<IfNot Platform="PC"><Properties TargetHasEditor="0" /></IfNot>
	</If>
	<If TargetHasEditor="0">
		<If Platform="PC"><Properties TempPath="${TempPath}_pure" /></If>
	</If>
	<MeshesJob>
		<DefaultProperties VertexPositionFormat="exporter" /> 
		<DefaultProperties SplitLoDs="1" />
		<Job Input="*.cgf;*.cga" />
	</MeshesJob>
	<AnimationsJob>
		<DefaultProperties DbaStreamPrepare="1" />
		<DefaultProperties CafAlignTracks="1" />
		<DefaultProperties AnimConfigFolder="Animations" />
		<Job Input="*.i_caf" Refresh="1" />
		<Job Input="*.anm" CopyOnly="1" />
		<Job Input="*.caf" CopyOnly="1" />
	</AnimationsJob>
	<AlembicJob>
		<DefaultProperties SkipFilesWithoutBuildConfig="1" />
		<Job Input="*.abc" />
	</AlembicJob>

	<TexturesTifJob>
		<If Streaming=""> 
			<If Platform="PC"><Properties Streaming="1" /></If>
		</If>
		<If PreventDdsSplitting=""> 
			<If Streaming="0"><Properties PreventDdsSplitting="1" /></If>
			<IfNot Streaming="0"><Properties PreventDdsSplitting="0" /></IfNot>
		</If>
		<Job Input="*.tif"  />
	</TexturesTifJob>

	<TexturesDdsJob>
		<If Streaming=""> 
			<If Platform="PC"><Properties Streaming="1" /></If>
		</If>
		<If PreventDdsSplitting=""> 
			<If Streaming="0"><Properties PreventDdsSplitting="1" /></If>
			<IfNot Streaming="0"><Properties PreventDdsSplitting="0" /></IfNot>
		</If>
		<Job Input="*.dds" CopyOnly="${PreventDdsSplitting}" />
		<Job Input="*.gfx" SourceRoot="${SourceRoot}/Textures" TargetRoot="${TargetRoot}/Textures" CopyOnly="1" />
	</TexturesDdsJob>

	<XmlJob>
		<Properties OverwriteExtension="xml" />
		<If TargetHasEditor="1"><Properties CopyOnly="1" /></If>
		<Job Input="${XmlExtensions}" />
	</XmlJob>
	<CharactersJob>
		<Properties CopyOnly="1" /> 
		<DefaultProperties CompactVertexStreams="1" />
		<DefaultProperties CompactVertexStreamsKeepNormals="1" />
		<DefaultProperties ComputeSubsetTexelDensity="1" />
		<DefaultProperties VertexPositionFormat="exporter" /> 
		<DefaultProperties QTangents="1" />
		<DefaultProperties OverwriteExtension="chr" />
		<Job Input="*.chr" Write_Manifests="1" StripMesh="4" />
		<Job Input="*.chr" Refresh="1" StripNonMesh="1" />
		<Job Input="*.skin" Write_Manifests="1" StripMesh="3" />
		<Job Input="*.skin" Refresh="1" StripNonMesh="1" />
	</CharactersJob>
	<LuaJob>
		<If TargetHasEditor="1"><Properties CopyOnly="1" /></If>
		<Job Input="*.lua" />
	</LuaJob>
	<CopySubfolderJob>
		<Properties SourceRoot="${SourceRoot}/${Subfolder}" />
		<Properties TargetRoot="${TargetRoot}/${Subfolder}" />
		<Job Input="${Input}" CopyOnly="1" />
	</CopySubfolderJob>
	<GameAssetsConversion>
		<Properties SourceRoot="${InputPath}/${DataFolder}" />
		<Properties TargetRoot="${TempPath}/${DataFolder}_Assets" />
		<Properties AllExtensions="*.bank;*.bnk;*.cal;*.cfg;*.schematyc_ent;*.dat;*.dialog;*.fdp;*.fev;*.fsb;*.gfx;*.swf;*.grd;*.grp;*.lua;*.lut;*.ogg;*.pfx2;*.pfx;*.pfxp;*.response;*.thread_config;*.txt;*.usm;*.wem;*.xls;*.webm;*.replay" />
		<Run Job="AnimationsJob" />
		<Run Job="MeshesJob" />
		<Run Job="AlembicJob" />
		%2
		<Run Job="XmlJob" />
		<Run Job="LuaJob" />
		<Run Job="CharactersJob" />
		<!-- Code Modification - ENV Packaging: Retain both XML presets and binary animation envelopes in their original format. -->
		<Job Input="*.env" CopyOnly="1" />
		<!-- End of Code Modification - ENV Packaging -->
		<Job Input="${AllExtensions}" CopyOnly="1" />
	</GameAssetsConversion>
	<Run Job="GameAssetsConversion" />
	<Run Job="CleanJob" />
	<CleanJob>
		<Job Input="" TargetRoot="${TempPath}" Clean_TargetRoot="1" />
	</CleanJob>
</RCJobs>
)").arg(gameFolder.toHtmlEscaped(), textureJobs);

	QString tempRcDir = m_params.projectDir + "/rc_out_PC_pure";
	if (!QDir().mkpath(tempRcDir))
		throw std::runtime_error("Could not create the RC output directory.");
	
	m_prepareXmlPath = tempRcDir + "/run_job_asset_preparing.xml";
	WriteFile(m_prepareXmlPath, prepareXml.toUtf8());
	return m_prepareXmlPath;
}

// -------------------------------------------------------------------------
// Code Modification - Project Packager Log: Keep per-file RC traces on disk and give the panel one consistent format.
void CPackagingWorker::RunRC(const QStringList& arguments, const QString& workingDir,
	const QString& logPrefix, const QString& stage, float baseProgress, float maxStepProgress, int estimatedFiles)
{
	const QString rcPath = m_params.engineDir + "/tools/RC/rc.exe";
	if (!QFile::exists(rcPath))
		throw std::runtime_error(QString("rc.exe not found at %1").arg(rcPath).toStdString());

	const QString detailedLog = QDir::toNativeSeparators(m_params.projectDir + "/rc_out_PC_pure/"
		+ QFileInfo(logPrefix).fileName() + "rc_log.log");
	Log(QString("[RC] %1 started. Detailed log: %2").arg(stage, detailedLog));

	QProcess process;
	process.setProgram(rcPath);
	process.setArguments(arguments + QStringList{ "/logprefix=" + logPrefix });
	process.setWorkingDirectory(workingDir);
	process.setProcessChannelMode(QProcess::MergedChannels);

	process.start();
	if (!process.waitForStarted(10000))
		throw std::runtime_error(QString("%1 could not start rc.exe: %2").arg(stage, process.errorString()).toStdString());

	const QRegularExpression prefix(R"(^(?:\[([WE])\]:\s*)?(?:\d+>\s+\d+:\d+\s*)?)");
	int inputs = 0;
	int warnings = 0;
	int errors = 0;
	int lastPercent = -1;
	const auto reportLine = [&](const QByteArray& rawLine)
	{
		const QString line = QString::fromLocal8Bit(rawLine).trimmed();
		const auto match = prefix.match(line);
		const QString message = line.mid(match.capturedLength()).trimmed();
		if (message.isEmpty())
			return;

		const QString severity = match.captured(1);
		if (severity == "E" || severity == "W")
		{
			const bool isError = severity == "E";
			if (isError)
				++errors;
			else
				++warnings;
			Log(QString("[RC] %1: %2").arg(isError ? "Error" : "Warning", message));
		}
		else if (message.startsWith("File="))
		{
			++inputs;
			const int percent = int(baseProgress + maxStepProgress * qMin(float(inputs) / qMax(estimatedFiles, 1), 0.99f));
			if (percent != lastPercent)
			{
				Progress(percent, stage + "...");
				lastPercent = percent;
			}
		}
	};

	while (process.state() != QProcess::NotRunning)
	{
		process.waitForFinished(50);
		if (IsCancelled())
		{
			process.kill();
			process.waitForFinished();
			CheckCancel();
		}

		while (process.canReadLine())
			reportLine(process.readLine());
	}
	// Drain the final batch with the same filtering, including a line with no trailing newline.
	for (const QByteArray& line : process.readAll().split('\n'))
		reportLine(line);
	CheckCancel();

	const bool succeeded = process.exitStatus() == QProcess::NormalExit && process.exitCode() == 0;
	Log(QString("[RC] %1 %2 (%3 inputs, %4 warnings, %5 errors).")
		.arg(stage, succeeded ? "finished" : "failed").arg(inputs).arg(warnings).arg(errors));
	if (!succeeded)
		throw std::runtime_error(QString("%1 failed (RC exit code %2). See %3.")
			.arg(stage).arg(process.exitCode()).arg(detailedLog).toStdString());
}
// End of Code Modification - Project Packager Log

void CPackagingWorker::StageTextureQuarantine(float baseProgress, float stepWeight)
{
	int reduceLevel = m_params.textureReduceLevel;

	Log(QString("[Textures] Reduction level %1").arg(reduceLevel));

	QString gameFolder = GetGameFolderName();
	QString gameDir = m_params.projectDir + "/" + gameFolder;
	QString tempTexDir = m_params.projectDir + "/rc_temp_textures";
	QString rcOutTexDir = m_params.projectDir + "/rc_out_PC_pure/" + gameFolder + "_Assets";

	QDir().mkpath(tempTexDir);
	QDir().mkpath(rcOutTexDir);

	// Collect TIFs and DDSs
	QStringList allTifs;
	QStringList allDds;
	
	QDirIterator itTif(gameDir, QStringList{"*.tif"}, QDir::Files, QDirIterator::Subdirectories);
	while (itTif.hasNext()) allTifs.append(itTif.next());

	QDirIterator itDds(gameDir, QStringList{"*.dds*"}, QDir::Files, QDirIterator::Subdirectories);
	while (itDds.hasNext())
	{
		QString f = itDds.next();
		if (!f.endsWith(".cryasset", Qt::CaseInsensitive))
			allDds.append(f);
	}

	QSet<QString> tifNames;
	for (const QString& t : allTifs)
	{
		QString rel = t.mid(gameDir.length() + 1);
		tifNames.insert(rel.left(rel.length() - 4).toLower()); // strip .tif
	}

	Log(QString("[Textures] Preparing %1 source TIFF files.").arg(allTifs.size()));
	Progress((int)baseProgress, "Texture Quarantine: Copying TIFs...");

	for (const QString& tif : allTifs)
	{
		CheckCancel();
		QString relPath = tif.mid(gameDir.length() + 1);
		QString target = tempTexDir + "/" + relPath;
		QDir().mkpath(QFileInfo(target).absolutePath());
		CopyFileReplacing(tif, target);

		if (QFile::exists(tif + ".cryasset"))
			CopyFileReplacing(tif + ".cryasset", target + ".cryasset");
	}

	// Code Modification - Project Packager Log: Apply the same filtering to texture reduction, including the final output batch.
	if (!allTifs.isEmpty())
	{
		const CResourceCompilerPath rcProject(m_params.projectDir);
		const QStringList arguments = { "*.tif", "/p=PC", QString("/reduce=%1").arg(reduceLevel), "/streaming=1", "/refresh", "/skipmissing" };
		RunRC(arguments, rcProject.GetPath() + "/rc_temp_textures",
			rcProject.GetPath() + "/rc_out_PC_pure/textures_", "Texture reduction",
			baseProgress + stepWeight * 0.2f, stepWeight * 0.4f, allTifs.size());
	}
	// End of Code Modification - Project Packager Log

	Progress((int)(baseProgress + stepWeight * 0.6f), "Texture Quarantine: Merging orphan DDS...");

	int orphanCount = 0;
	for (const QString& dds : allDds)
	{
		CheckCancel();
		QString relative = dds.mid(gameDir.length() + 1);
		QString baseName = relative;
		int ddsIdx = relative.lastIndexOf(".dds", -1, Qt::CaseInsensitive);
		if (ddsIdx > 0) baseName = relative.left(ddsIdx);

		if (!tifNames.contains(baseName.toLower()))
		{
			QString target = rcOutTexDir + "/" + relative;
			QDir().mkpath(QFileInfo(target).absolutePath());
			CopyFileReplacing(dds, target);
			orphanCount++;
		}
	}

	Progress((int)(baseProgress + stepWeight * 0.8f), "Texture Quarantine: Injecting...");

	int reducedCount = 0;
	QDirIterator itTemp(tempTexDir, QStringList{"*.dds*"}, QDir::Files, QDirIterator::Subdirectories);
	while (itTemp.hasNext())
	{
		CheckCancel();
		QString genFile = itTemp.next();
		if (genFile.endsWith(".cryasset", Qt::CaseInsensitive) || genFile.endsWith(".tif", Qt::CaseInsensitive))
			continue;

		QString relative = genFile.mid(tempTexDir.length() + 1);
		QString target = rcOutTexDir + "/" + relative;
		QDir().mkpath(QFileInfo(target).absolutePath());
		CopyFileReplacing(genFile, target);
		reducedCount++;
	}

	RemoveOutputDirectory(tempTexDir);
	
	Progress((int)(baseProgress + stepWeight), "Texture Quarantine: Done.");
	Log(QString("[Textures] Staged %1 reduced DDS files and %2 DDS files without a TIFF source.").arg(reducedCount).arg(orphanCount));
}

// -------------------------------------------------------------------------
// Code Modification - Project Packager: Carry loose runtime files and existing PAKs alongside generated ones.
void CPackagingWorker::StagePack()
{
	Log("======================================");
	Log("[Packing] Starting Native C++ Packing (No XML)...");
	Log("======================================");

	QString gameFolder = GetGameFolderName();
	QString tempAssetsDir = m_params.projectDir + "/rc_out_PC_pure/" + gameFolder + "_Assets";
	QString gameDir = m_params.projectDir + "/" + gameFolder;
	QString outputGameDir = m_params.projectDir + "/pak_PC/" + gameFolder;
	RemoveOutputDirectory(m_params.projectDir + "/pak_PC");
	QDir().mkpath(outputGameDir);

	SFileMap allFiles = CPakCreator::CollectFilesFromDir(gameDir);
	SFileMap tempFiles = CPakCreator::CollectFilesFromDir(tempAssetsDir);
	for (auto it = tempFiles.constBegin(); it != tempFiles.constEnd(); ++it)
		allFiles.insert(it.key(), it.value());

	SFileMap textureFiles = m_params.textureReduceLevel > 0 ? tempFiles : allFiles;

	auto getComp = [](bool c) { return c ? CPakCreator::ECompression::Optimal : CPakCreator::ECompression::NoCompression; };
	auto compAnim = getComp(m_params.compressAnimations);
	auto compAud  = getComp(m_params.compressAudio);
	auto compData = getComp(m_params.compressGameData);
	auto compGeom = getComp(m_params.compressGeomCaches);
	auto compObj  = getComp(m_params.compressObjects);
	auto compTex  = getComp(m_params.compressTextures);
	auto compVid  = getComp(m_params.compressVideos);

	QList<CPakCreator::SPakJob> pakJobs = {
		{ outputGameDir + "/Animations.pak", &allFiles, 
		  // Code Modification - ENV Packaging: GameData excludes the Animations tree, so keep its envelopes here.
		  {"*.animevents","*.animsettings","*.anm","*.fxl","*.comb","*.bspace","*.dba","*.caf","*.img","Animations/*.xml","Animations/*.json","Animations/*.env","*.chr","*.adb","*.chrparams","*.cdf"},
		  {"*.cgf","Levels/*","*.cryasset","*.png"}, compAnim, "Animations.pak" },
		{ outputGameDir + "/Audio.pak", &allFiles, 
		  {"audio/*"}, {"*.cryasset","*.png","audio/wwise_project/*"}, compAud, "Audio.pak" },
		{ outputGameDir + "/GameData.pak", &allFiles, 
		  // Code Modification - ENV Packaging: Include envelopes outside the usual game data folders.
		  {"Difficulty/*","Entities/*","Libs/*","Materials/*","Prefabs/*","Scripts/*","config/*","Fonts/*","Particles/*","*.mtl","*.cfg","*.xml","*.env"},
		  {"*.cryasset","Localization/*","localization/*","animations/*","audio/wwise_project/*"}, compData, "GameData.pak" },
		{ outputGameDir + "/GeomCaches.pak", &allFiles, 
		  {"*/geomcaches/*","geomcaches/*"}, {"*.cryasset","*.png","*.mtl"}, compGeom, "GeomCaches.pak" },
		{ outputGameDir + "/GameShaders.pak", &allFiles,
		  {"GameShaders/*"}, {"*.cryasset","*.bak"}, compData, "GameShaders.pak" },
		{ outputGameDir + "/Videos.pak", &allFiles, 
		  {"*.webm"}, {"*.cryasset","*.png"}, compVid, "Videos.pak" }
	};

	float baseProgress = m_currentPct;
	float stepWeight = (35.f / m_totalWeight) * 100.f;

	int totalPaks = pakJobs.size();
	int completedPaks = 0;

	for (const auto& job : pakJobs)
	{
		CheckCancel();
		Log(QString("[Packing] Creating %1...").arg(job.label));
		CPakCreator::CreateSplitPaks(outputGameDir, QFileInfo(job.outputPakPath).completeBaseName(),
			*job.pSources, job.includePatterns, job.excludePatterns, job.compression, &m_cancelFlag,
			[this](const QString& message) { Log(message); }, nullptr, 0, 0);
		completedPaks++;
		int pct = (int)(baseProgress + ((float)completedPaks / totalPaks) * stepWeight * 0.6f);
		Progress(pct, "Packed: " + job.label);
	}

	Log("[Packing] Packing Textures (size-split at 1.9GB)...");
	CPakCreator::CreateSplitPaks(outputGameDir, "Textures", textureFiles, {"*.dds", "*.dds.*"}, {"*.cryasset"}, compTex, &m_cancelFlag,
		[this](const QString& msg){ Log(msg); },
		[this](int pct, const QString& status){ Progress(pct, status); },
		baseProgress + stepWeight * 0.6f, stepWeight * 0.2f);

	Log("[Packing] Packing Objects (size-split at 1.9GB)...");
	CPakCreator::CreateSplitPaks(outputGameDir, "Objects", allFiles, {"*.cgf", "*.skin", "*.cga"}, {"*.cryasset", "*.png"}, compObj, &m_cancelFlag,
		[this](const QString& msg){ Log(msg); },
		[this](int pct, const QString& status){ Progress(pct, status); },
		baseProgress + stepWeight * 0.8f, stepWeight * 0.2f);

	Log("[Packing] Processing Localization...");
	for (const QString& name : QDir(gameDir).entryList({ "*.pak" }, QDir::Files))
	{
		if (!name.endsWith(".cryasset.pak", Qt::CaseInsensitive) && !QFile::exists(outputGameDir + "/" + name))
			CopyFileReplacing(gameDir + "/" + name, outputGameDir + "/" + name);
	}
	const QString gameConfig = gameDir + "/game.cfg";
	if (QFile::exists(gameConfig))
		CopyFileReplacing(gameConfig, outputGameDir + "/game.cfg");

	QString locSrcDir = gameDir + "/localization";
	QString locOutDir = outputGameDir + "/localization";
	if (QDir(locSrcDir).exists())
	{
		QDir().mkpath(locOutDir);
		QDir locDir(locSrcDir);
		QStringList locFolders = locDir.entryList(QDir::Dirs | QDir::NoDotAndDotDot);
		QStringList locPaks = locDir.entryList(QStringList{"*.pak"}, QDir::Files);

		if (!locFolders.isEmpty())
		{
			for (const QString& lang : locFolders)
			{
				CheckCancel();
				if (lang.endsWith("_xml", Qt::CaseInsensitive)) continue;
				
				QString langDir = locSrcDir + "/" + lang;
				SFileMap langFiles = CPakCreator::CollectFilesFromDir(langDir);
				SFileMap prefixed;
				for (auto it = langFiles.constBegin(); it != langFiles.constEnd(); ++it)
					prefixed.insert(lang + "/" + it.key(), it.value());

				CPakCreator::CreateSplitPaks(locOutDir, lang, prefixed, {"*"}, {"*.cryasset"}, CPakCreator::ECompression::NoCompression, &m_cancelFlag, nullptr, nullptr, 0, 0);
				Log(QString("[Localization] Packed %1.").arg(lang));

				QString xmlLangDir = langDir + "_xml";
				if (QDir(xmlLangDir).exists())
				{
					SFileMap xmlFiles = CPakCreator::CollectFilesFromDir(xmlLangDir);
					SFileMap prefixedXml;
					for (auto it = xmlFiles.constBegin(); it != xmlFiles.constEnd(); ++it)
						prefixedXml.insert(lang + "_xml/" + it.key(), it.value());
					CPakCreator::CreateSplitPaks(locOutDir, lang + "_xml", prefixedXml, {"*"}, {"*.cryasset"}, CPakCreator::ECompression::NoCompression, &m_cancelFlag, nullptr, nullptr, 0, 0);
					Log(QString("[Localization] Packed %1_xml.").arg(lang));
				}
			}
		}
		else if (!locPaks.isEmpty())
		{
			Log("[Localization] No folders found — copying pre-existing .pak files directly.");
			for (const QString& pak : locPaks)
			{
				CheckCancel();
				CopyFileReplacing(locSrcDir + "/" + pak, locOutDir + "/" + pak);
				Log(QString("[Localization] Copied %1").arg(pak));
			}
		}
		else
		{
			Log("[Localization] No folders or .pak files found — skipping.");
		}
	}

	QString engineOutDir = m_params.projectDir + "/pak_PC/engine";
	QString engineSrcDir = m_params.engineDir + "/engine";
	if (QDir(engineSrcDir).exists())
	{
		QDir().mkpath(engineOutDir);
		QDir engDir(engineSrcDir);
		QStringList subFolders = engDir.entryList(QDir::Dirs | QDir::NoDotAndDotDot);
		QStringList loosePaks = engDir.entryList(QStringList{"*.pak"}, QDir::Files);

		if (!subFolders.isEmpty())
		{
			Log("[Engine] Packing engine subfolders...");
			for (const QString& f : subFolders)
			{
				CheckCancel();
				SFileMap fFiles = CPakCreator::CollectFilesFromDir(engineSrcDir + "/" + f);
				SFileMap prefixed;
				for (auto it = fFiles.constBegin(); it != fFiles.constEnd(); ++it)
					prefixed.insert(f + "/" + it.key(), it.value());
				
				if (!prefixed.isEmpty())
					CPakCreator::CreateSplitPaks(engineOutDir, f, prefixed, {"*"}, {"*.cryasset"}, CPakCreator::ECompression::NoCompression, &m_cancelFlag, nullptr, nullptr, 0, 0);
			}
		}
		if (!loosePaks.isEmpty())
		{
			Log("[Engine] Copying pre-existing .pak files directly.");
			for (const QString& pak : loosePaks)
			{
				CheckCancel();
				if (!QFile::exists(engineOutDir + "/" + pak))
					CopyFileReplacing(engineSrcDir + "/" + pak, engineOutDir + "/" + pak);
			}
		}
	}

	if (!m_params.checkedLevels.isEmpty())
	{
		Log("[Packing] Copying Level paks...");
		for (const QString& levelName : m_params.checkedLevels)
		{
			CheckCancel();
			QString levelSrcDir = gameDir + "/Levels/" + levelName;
			QString levelOutDir = outputGameDir + "/Levels/" + levelName;
			QDir().mkpath(levelOutDir);

			for (const QString& pakName : QDir(levelSrcDir).entryList({ "*.pak" }, QDir::Files))
			{
				if (QFile::exists(levelSrcDir + "/" + pakName))
				{
					CopyFileReplacing(levelSrcDir + "/" + pakName, levelOutDir + "/" + pakName);
					Log(QString("[Packing] Copied %1/%2").arg(levelName).arg(pakName));
				}
			}
		}
	}
}

// -------------------------------------------------------------------------
// End of Code Modification - Project Packager
void CPackagingWorker::StageCopyPaksUnencrypted()
{
	Log("======================================");
	Log("[Copy] Copying paks to _RELEASE_ (unencrypted)...");
	Log("======================================");

	QString releaseDir = m_params.projectDir + "/_RELEASE_";
	if (m_params.doPack)
	{
		RemoveOutputDirectory(releaseDir + "/" + GetGameFolderName());
		RemoveOutputDirectory(releaseDir + "/Engine");
		const QString gameConfig = m_params.projectDir + "/pak_PC/" + GetGameFolderName() + "/game.cfg";
		if (QFile::exists(gameConfig))
			CopyFileReplacing(gameConfig, releaseDir + "/" + GetGameFolderName() + "/game.cfg");
	}
	QDir().mkpath(releaseDir);

	QString gameFolder = GetGameFolderName();
	QString pakPcDir = m_params.projectDir + "/pak_PC";

	QList<QPair<QString, QString>> jobs;

	if (QDir(pakPcDir).exists())
	{
		QDirIterator it(pakPcDir, QStringList{"*.pak"}, QDir::Files, QDirIterator::Subdirectories);
		while (it.hasNext())
		{
			QString srcFile = it.next();
			QString rel = srcFile.mid(pakPcDir.length() + 1);
			if (rel.startsWith("engine/", Qt::CaseInsensitive) || rel.startsWith("engine\\", Qt::CaseInsensitive))
				rel = "Engine/" + rel.mid(7);
			jobs.append(qMakePair(rel, srcFile));
		}
	}

	QString origLocDir = m_params.projectDir + "/" + gameFolder + "/localization";
	if (QDir(origLocDir).exists())
	{
		QDirIterator it(origLocDir, QStringList{"*.pak"}, QDir::Files, QDirIterator::Subdirectories);
		while (it.hasNext())
		{
			QString srcFile = it.next();
			QString rel = srcFile.mid(m_params.projectDir.length() + 1);
			bool found = false;
			for (const auto& j : jobs) { if (j.first.compare(rel, Qt::CaseInsensitive) == 0) { found = true; break; } }
			if (!found) jobs.append(qMakePair(rel, srcFile));
		}
	}

	int total = jobs.size();
	int processed = 0;
	int lastPct = -1;

	float baseProgress = m_currentPct;
	float stepWeight = (10.f / m_totalWeight) * 100.f;

	for (const auto& job : jobs)
	{
		CheckCancel();
		QString targetFile = releaseDir + "/" + job.first;
		QDir().mkpath(QFileInfo(targetFile).absolutePath());

		int pct = (int)(baseProgress + ((float)processed / (total > 0 ? total : 1)) * stepWeight);
		if (pct != lastPct) { Progress(pct, "Copying: " + QFileInfo(job.second).fileName()); lastPct = pct; }

		CopyFileReplacing(job.second, targetFile);
		Log(QString("[Copy] %1").arg(job.first));
		processed++;
	}
}

// -------------------------------------------------------------------------
void CPackagingWorker::StageEncrypt()
{
	Log("======================================");
	Log("[Encryption] Starting Dynamic Encryption...");
	Log("======================================");

	// Code Modification - Pak Encryption Tool Discovery: Resolve the same supported layout used by key detection.
	const QString encryptWorkingDir = ResolvePakEncryptDirectory(m_params.engineDir);
	if (encryptWorkingDir.isEmpty())
		throw std::runtime_error("PakEncrypt.exe and key.dat were not found in Tools\\PakEncrypt or Tools\\PakEncrypt\\win_x86.");
	// End of Code Modification - Pak Encryption Tool Discovery

	QString releaseDir = m_params.projectDir + "/_RELEASE_";
	if (m_params.doPack)
	{
		RemoveOutputDirectory(releaseDir + "/" + GetGameFolderName());
		RemoveOutputDirectory(releaseDir + "/Engine");
		const QString gameConfig = m_params.projectDir + "/pak_PC/" + GetGameFolderName() + "/game.cfg";
		if (QFile::exists(gameConfig))
			CopyFileReplacing(gameConfig, releaseDir + "/" + GetGameFolderName() + "/game.cfg");
	}
	QDir().mkpath(releaseDir);

	QMap<QString, QString> jobs;
	QString gameFolder = GetGameFolderName();

	if (!m_params.checkedLevels.isEmpty())
	{
		for (const QString& levelName : m_params.checkedLevels)
		{
			QString relLevel = gameFolder + "/Levels/" + levelName + "/level.pak";
			QString relTerrain = gameFolder + "/Levels/" + levelName + "/terraintexture.pak";
			if (!jobs.contains(relLevel)) jobs[relLevel] = m_params.projectDir + "/" + relLevel;
			if (QFile::exists(m_params.projectDir + "/" + relTerrain) && !jobs.contains(relTerrain)) jobs[relTerrain] = m_params.projectDir + "/" + relTerrain;
		}
	}

	QString pakPcDir = m_params.projectDir + "/pak_PC";
	if (QDir(pakPcDir).exists())
	{
		QDirIterator it(pakPcDir, QStringList{"*.pak"}, QDir::Files, QDirIterator::Subdirectories);
		while (it.hasNext())
		{
			QString srcFile = it.next();
			QString rel = srcFile.mid(pakPcDir.length() + 1);
			jobs[rel] = srcFile;
		}
	}

	QString origLocDir = m_params.projectDir + "/" + gameFolder + "/localization";
	if (QDir(origLocDir).exists())
	{
		QDirIterator it(origLocDir, QStringList{"*.pak"}, QDir::Files, QDirIterator::Subdirectories);
		while (it.hasNext())
		{
			QString srcFile = it.next();
			QString rel = srcFile.mid(m_params.projectDir.length() + 1);
			if (!jobs.contains(rel)) jobs[rel] = srcFile;
		}
	}

	int totalFiles = jobs.size();
	int processed = 0;
	int lastPct = -1;

	float baseProgress = m_currentPct;
	float stepWeight = (20.f / m_totalWeight) * 100.f;

	for (auto it = jobs.begin(); it != jobs.end(); ++it)
	{
		CheckCancel();
		QString relTarget = it.key();
		QString srcFile = it.value();

		if (relTarget.startsWith("engine/", Qt::CaseInsensitive) || relTarget.startsWith("engine\\", Qt::CaseInsensitive))
			relTarget = "Engine/" + relTarget.mid(7);

		QString targetFile = releaseDir + "/" + relTarget;
		QDir().mkpath(QFileInfo(targetFile).absolutePath());

		int pct = (int)(baseProgress + ((float)processed / (totalFiles > 0 ? totalFiles : 1)) * stepWeight);
		if (pct != lastPct) { Progress(pct, "Encrypting: " + QFileInfo(srcFile).fileName()); lastPct = pct; }

		RunPakEncrypt(srcFile, targetFile);
		processed++;
	}
}

// -------------------------------------------------------------------------
void CPackagingWorker::RunPakEncrypt(const QString& srcPak, const QString& dstPak)
{
	// Code Modification - Pak Encryption Tool Discovery: PakEncrypt loads key.dat from its working directory.
	const QString encryptWorkingDir = ResolvePakEncryptDirectory(m_params.engineDir);
	if (encryptWorkingDir.isEmpty())
		throw std::runtime_error("PakEncrypt.exe and key.dat were not found in a supported tools directory.");
	const QString encryptTool = encryptWorkingDir + "/PakEncrypt.exe";
	// End of Code Modification - Pak Encryption Tool Discovery

	QTemporaryDir output(QFileInfo(dstPak).absolutePath() + "/.encrypt-XXXXXX");
	if (!output.isValid())
		throw std::runtime_error("Could not stage the encrypted PAK.");
	const QString encrypted = output.filePath(QFileInfo(dstPak).fileName());
	const QStringList arguments = { srcPak, encrypted };
	QProcess process;
	process.setProgram(encryptTool);
	process.setArguments(arguments);
	process.setWorkingDirectory(encryptWorkingDir);
	process.setProcessChannelMode(QProcess::MergedChannels);

	process.start();
	if (!process.waitForStarted(10000))
		throw std::runtime_error("Failed to start PakEncrypt.exe");

	while (!process.waitForFinished(100))
	{
		if (IsCancelled())
		{
			process.kill();
			process.waitForFinished();
			CheckCancel();
		}
		process.setReadChannel(QProcess::StandardOutput);
		while (process.canReadLine())
		{
			QString line = QString::fromLocal8Bit(process.readLine()).trimmed();
			if (!line.isEmpty()) Log("  [PakEncrypt] " + line);
		}
	}
	const QByteArray rem = process.readAll();
	if (!rem.isEmpty()) Log("  [PakEncrypt] " + QString::fromLocal8Bit(rem).trimmed());

	// Code Modification - Pak Encryption Validation: Never report a successful package when the encryption tool failed.
	if (process.exitStatus() != QProcess::NormalExit || process.exitCode() != 0 || QFileInfo(encrypted).size() <= 0)
	{
		throw std::runtime_error(QString("PakEncrypt.exe failed for %1 (exit code %2).")
		                         .arg(QFileInfo(srcPak).fileName())
		                         .arg(process.exitCode())
		                         .toStdString());
	}
	CopyFileReplacing(encrypted, dstPak);
	// End of Code Modification - Pak Encryption Validation
}

// -------------------------------------------------------------------------
// Code Modification - Project Packager: Deploy the selected Win64 runtime and keep the project metadata in config.pak.
void CPackagingWorker::StageCopyBinaries()
{
	const bool release = m_params.binaryConfiguration == EPackagingBinaryConfiguration::Release;
	const QString binName = release ? "win_x64_release" : "win_x64";
	const QString root = m_params.projectDir + "/_RELEASE_";
	const QString targetBin = root + "/Bin";
	const QDir engineBin(m_params.engineDir + "/bin/" + binName);
	const QDir profileBin(m_params.engineDir + "/bin/win_x64");
	const QDir project(m_params.projectDir);
	const QStringList projectBins = {
		"bin/" + binName, release ? "bin/Release" : "bin/win_x64_profile",
		release ? "Release" : "bin/Profile", release ? "bin/Release" : "Profile"
	};

	const QString gameFolder = GetGameFolderName();
	const QStringList projectFiles = project.entryList({ "*.cryproject" }, QDir::Files);
	const QString projectPath = m_params.projectFile.isEmpty()
		? project.absoluteFilePath(projectFiles.value(0)) : m_params.projectFile;
	if (m_params.projectFile.isEmpty() && projectFiles.size() != 1)
		throw std::runtime_error("Select a folder containing a single .cryproject, or use the current Sandbox project.");

	QFile projectFile(projectPath);
	if (!projectFile.open(QIODevice::ReadOnly))
		throw std::runtime_error("Could not open the project descriptor.");
	QJsonObject descriptor = QJsonDocument::fromJson(projectFile.readAll()).object();
	if (descriptor.isEmpty())
		throw std::runtime_error("Invalid .cryproject JSON.");
	descriptor["version"] = 4;

	QFile config(project.absoluteFilePath("system.cfg"));
	if (!config.exists())
		config.setFileName(m_params.engineDir + "/system.cfg");
	QByteArray settings;
	if (config.exists())
	{
		if (!config.open(QIODevice::ReadOnly))
			throw std::runtime_error("Could not read system.cfg.");
		settings = config.readAll();
	}

	const auto readSetting = [&](const QString& name, const QString& fallback)
	{
		QString value = fallback;
		const QRegularExpression pattern(
			"^\\s*" + QRegularExpression::escape(name) + "\\s*=\\s*\"?([^;\\r\\n\"]+)",
			QRegularExpression::CaseInsensitiveOption | QRegularExpression::MultilineOption);
		auto matches = pattern.globalMatch(QString::fromUtf8(settings));
		while (matches.hasNext())
			value = matches.next().captured(1).trimmed();
		const QJsonValue overrideValue = descriptor.value("console_variables").toObject().value(name);
		return overrideValue.isString() ? overrideValue.toString() : value;
	};

	const QString renderer = readSetting("r_Driver", "DX11").toUpper();
	const QString rendererModule = renderer.contains("12") ? "CryRenderD3D12.dll"
		: renderer.contains("VULKAN") ? "CryRenderVulkan.dll" : "CryRenderD3D11.dll";
	const QString audio = readSetting("s_ImplName", "CryAudioImplSDLMixer");
	const QStringList required = { "GameLauncher.exe", "CrySystem.dll", "Cry3DEngine.dll", "CryEntitySystem.dll",
		"CryAnimation.dll", "CryPhysics.dll", "CryAudioSystem.dll", rendererModule, audio + ".dll" };
	for (const QString& name : required)
	{
		if (!QFileInfo(engineBin.absoluteFilePath(name)).isFile())
			throw std::runtime_error(QString("Missing %1 runtime file: %2").arg(binName, name).toStdString());
	}

	// Code Modification - Packaged Module Preflight: Leave an existing Bin intact when a required module cannot be resolved.
	const auto resolveBinary = [&](const QString& path)
	{
		// Code Modification - Packaged Module Paths: Keep manifest subdirectories and
		// remap project build folders to the selected configuration before deploying.
		QString binaryPath = QDir::cleanPath(QDir::fromNativeSeparators(path));
		if (!binaryPath.endsWith(".dll", Qt::CaseInsensitive))
			binaryPath += ".dll";

		const QString name = QFileInfo(binaryPath).fileName();
		const QString projectPath = QDir::cleanPath(project.absoluteFilePath(binaryPath));
		const QString relativePath = project.relativeFilePath(projectPath);
		const QStringList buildDirectories = {
			"bin/win_x64", "bin/win_x64_profile", "bin/win_x64_release",
			"bin/Profile", "bin/Release", "Profile", "Release"
		};
		for (const QString& directory : buildDirectories)
		{
			const QString prefix = directory + "/";
			if (!relativePath.startsWith(prefix, Qt::CaseInsensitive))
				continue;

			const QString modulePath = relativePath.mid(prefix.size());
			for (const QString& selected : projectBins)
			{
				const QString candidate = project.absoluteFilePath(selected + "/" + modulePath);
				if (QFileInfo(candidate).isFile())
					return candidate;
			}
			throw std::runtime_error(QString("Missing %1 project module: %2").arg(binName, path).toStdString());
		}

		if (binaryPath.contains('/'))
		{
			if (QFileInfo(projectPath).isFile())
				return projectPath;
			// A descriptor produced by this packager refers to siblings of the exported launcher.
			if (binaryPath.compare("Bin/" + name, Qt::CaseInsensitive) != 0)
				throw std::runtime_error(QString("Project module path does not exist: %1").arg(projectPath).toStdString());
		}
		// End of Code Modification - Packaged Module Paths

		for (const QString& directory : projectBins)
		{
			const QString candidate = project.absoluteFilePath(directory + "/" + name);
			if (QFileInfo(candidate).isFile())
				return candidate;
		}

		const QString engineFile = engineBin.absoluteFilePath(name);
		if (QFileInfo(engineFile).isFile())
			return engineFile;
		throw std::runtime_error(QString("Missing %1 project module: %2").arg(binName, path).toStdString());
	};

	QJsonObject requirements = descriptor.value("require").toObject();
	QJsonArray plugins;
	// Code Modification - Packaged Module Names: Detect manifest entries that would overwrite each other.
	QHash<QString, QString> pluginSources;
	QList<QPair<QString, QString>> manifestBinaries;
	// End of Code Modification - Packaged Module Names
	bool usesMono = false;
	for (const QJsonValue& value : requirements.value("plugins").toArray())
	{
		QJsonObject plugin = value.toObject();
		const QJsonArray platforms = plugin.value("platforms").toArray();
		if (!platforms.isEmpty() && !platforms.contains(QJsonValue(QString("Windows"))))
			continue;

		const QString path = plugin.value("path").toString();
		if (path.isEmpty())
			throw std::runtime_error("A project plugin requires a resolved binary path in the .cryproject.");
		const QString source = resolveBinary(path);
		const QString name = QFileInfo(source).fileName();
		// Code Modification - Packaged Module Names: The launcher resolves deployed DLLs by filename in Bin.
		const QString key = name.toCaseFolded();
		const QString canonicalSource = QFileInfo(source).canonicalFilePath();
		const auto previous = pluginSources.constFind(key);
		if (previous != pluginSources.constEnd() && previous.value().compare(canonicalSource, Qt::CaseInsensitive) != 0)
			throw std::runtime_error(QString("Two project plugins would deploy to Bin/%1: %2 and %3").arg(name, previous.value(), source).toStdString());
		pluginSources.insert(key, canonicalSource);
		// End of Code Modification - Packaged Module Names
		manifestBinaries.append(qMakePair(source, "Bin/" + name));
		usesMono |= plugin.value("type").toString().contains("Managed", Qt::CaseInsensitive);
		plugin.remove("guid");
		plugin["path"] = "Bin/" + name;
		plugins.append(plugin);
	}
	requirements["plugins"] = plugins;
	descriptor["require"] = requirements;

	QJsonObject content = descriptor.value("content").toObject();
	QJsonArray libraries = content.value("libs").toArray();
	if (!libraries.isEmpty())
	{
		QJsonObject library = libraries.at(0).toObject();
		QJsonObject shared = library.value("shared").toObject();
		QString path = shared.value("any").toString();
		if (path.isEmpty())
			path = shared.value("win_x64").toString();
		if (!path.isEmpty())
		{
			const QString source = resolveBinary(path);
			const QString name = QFileInfo(source).fileName();
			manifestBinaries.append(qMakePair(source, "Bin/" + name));
			shared["any"] = "Bin/" + name;
			shared["win_x64"] = "Bin/" + name;
			library["shared"] = shared;
			libraries[0] = library;
		}
	}
	content["code"] = QJsonArray{};
	content["libs"] = libraries;
	descriptor["content"] = content;
	// End of Code Modification - Packaged Module Preflight

	// Code Modification - Project Shader Cache Deployment: A packaged project loads its own User folder next to the launcher.
	QJsonObject consoleVariables = descriptor.value("console_variables").toObject();
	for (const QString& name : consoleVariables.keys())
	{
		if (name.compare("sys_user_folder", Qt::CaseInsensitive) == 0)
			consoleVariables.remove(name);
	}
	descriptor["console_variables"] = consoleVariables;

	RemoveOutputDirectory(targetBin);
	if (!QDir().mkpath(targetBin))
		throw std::runtime_error("Could not create the runtime binary directory.");
	if (!QDir().mkpath(root + "/Engine") || !QDir().mkpath(root + "/" + gameFolder))
		throw std::runtime_error("Could not create runtime asset directories.");

	const auto deploy = [&](const QString& source, const QString& relativePath)
	{
		CheckCancel();
		CopyFileReplacing(source, root + "/" + relativePath);
		Log(QString("[Runtime] %1 <= %2").arg(relativePath, source));
	};

	// Only redistributables can come from the shared Profile SDK deployment.
	const QStringList sharedLibraries = { "amd_ags_x64.dll", "d3dcompiler_47.dll", "SDL2.dll", "SDL2_mixer.dll",
		"dbgcore.dll", "dbghelp.dll", "fmod.dll", "fmodstudio.dll", "glew32.dll", "mpg123.dll",
		"openvr_api.dll", "portaudio_x64.dll", "libsndfile-1.dll", "qpOASES.dll", "steam_api64.dll",
		"discord_game_sdk.dll", "WinPixEventRuntime.dll", "ProfilerCore64.dll", "msvcp140.dll",
		"vcruntime140.dll", "vcruntime140_1.dll" };
	for (const QString& name : sharedLibraries)
	{
		const QString selected = engineBin.absoluteFilePath(name);
		const QString source = QFile::exists(selected) ? selected : profileBin.absoluteFilePath(name);
		if (QFile::exists(source))
			deploy(source, "Bin/" + name);
	}

	const auto isRuntimeModule = [](const QString& name)
	{
		return name.startsWith("Cry", Qt::CaseInsensitive)
			&& !name.startsWith("CryQt", Qt::CaseInsensitive)
			&& !name.startsWith("CryEditor", Qt::CaseInsensitive);
	};
	for (const QString& name : engineBin.entryList({ "*.dll" }, QDir::Files))
	{
		if (isRuntimeModule(name))
			deploy(engineBin.absoluteFilePath(name), "Bin/" + name);
	}
	deploy(engineBin.absoluteFilePath("GameLauncher.exe"), "Bin/GameLauncher.exe");

	// Project-local dependencies sit beside their selected project build.
	for (const QString& directory : projectBins)
	{
		const QDir source(project.absoluteFilePath(directory));
		for (const QString& name : source.entryList({ "*.dll" }, QDir::Files))
		{
			if (!QFile::exists(targetBin + "/" + name))
				deploy(source.absoluteFilePath(name), "Bin/" + name);
		}
	}

	// Code Modification - Packaged Module Preflight: Deploy the manifest entries resolved before clearing Bin.
	for (const auto& module : manifestBinaries)
		deploy(module.first, module.second);
	// End of Code Modification - Packaged Module Preflight

	if (usesMono)
	{
		const QString monoRoot = m_params.engineDir + "/bin/common";
		if (!QDir(monoRoot).exists() || !QFile::exists(targetBin + "/CryMonoBridge.dll"))
			throw std::runtime_error("The selected runtime is missing Mono support.");
		QDirIterator files(monoRoot, QDir::Files, QDirIterator::Subdirectories);
		while (files.hasNext())
		{
			const QString source = files.next();
			deploy(source, "Bin/common/" + QDir(monoRoot).relativeFilePath(source));
		}
	}

	// Code Modification - Project Shader Cache Deployment: Keep the writable cache and deploy the verified cache in the read-only engine location.
	const QString userRoot = m_params.shaderUserRoot.isEmpty() ? m_params.projectDir + "/user" : m_params.shaderUserRoot;
	const QString shaderRoot = userRoot + "/shaders";
	const QString shaderOutput = root + "/user/shaders";
	RemoveOutputDirectory(shaderOutput);
	QDirIterator shaders(shaderRoot, QDir::Files, QDirIterator::Subdirectories);
	while (shaders.hasNext())
	{
		const QString source = shaders.next();
		deploy(source, "user/shaders/" + QDir(shaderRoot).relativeFilePath(source));
	}

	const QString relativeCache = "Engine/Shaders/Cache/D3D11";
	const QDir globalCache(m_params.engineDir + "/" + relativeCache);
	const QString manifestName = "GlobalShaderCacheManifest.txt";
	QFile cacheManifest(globalCache.filePath(manifestName));
	const bool hasValidatedCache = cacheManifest.open(QIODevice::ReadOnly | QIODevice::Text)
		&& cacheManifest.readLine().trimmed() == "format=CRYENGINE-5.7.1-D3D11";
	if (hasValidatedCache || QFileInfo::exists(root + "/" + relativeCache + "/" + manifestName))
		RemoveOutputDirectory(root + "/" + relativeCache);
	if (hasValidatedCache)
	{
		QDirIterator files(globalCache.absolutePath(), QDir::Files, QDirIterator::Subdirectories);
		while (files.hasNext())
		{
			const QString source = files.next();
			const QString relativePath = globalCache.relativeFilePath(source);
			if (relativePath != manifestName)
				deploy(source, relativeCache + "/" + relativePath);
		}
		// A failed copy must not leave the completion marker for a partial cache.
		deploy(globalCache.filePath(manifestName), relativeCache + "/" + manifestName);
	}
	// End of Code Modification - Project Shader Cache Deployment

	// The stock runtime reads game.cryproject from config.pak before it mounts the game PAKs.
	QTemporaryDir configSource;
	if (!configSource.isValid())
		throw std::runtime_error("Could not create a descriptor staging directory.");
	const QString descriptorPath = configSource.filePath("game.cryproject");
	WriteFile(descriptorPath, QJsonDocument(descriptor).toJson(QJsonDocument::Compact));
	const SFileMap configFiles = { { "game.cryproject", descriptorPath } };
	CPakCreator::CreatePakFile(root + "/config.pak", configFiles, { "*" }, {},
		CPakCreator::ECompression::NoCompression, &m_cancelFlag);

	QString configText = QString::fromUtf8(settings);
	configText.remove(QRegularExpression(
		"^\\s*(?:sys_project|sys_game_folder|sys_dll_game|sys_build_folder|sys_user_folder)\\s*=[^\\r\\n]*",
		QRegularExpression::CaseInsensitiveOption | QRegularExpression::MultilineOption));
	configText += "\nsys_project=game.cryproject\n";
	WriteFile(root + "/system.cfg", configText.toUtf8());
}
// End of Code Modification - Project Packager
