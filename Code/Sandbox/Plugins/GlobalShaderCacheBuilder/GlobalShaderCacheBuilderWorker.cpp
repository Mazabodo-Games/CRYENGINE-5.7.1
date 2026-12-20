// Copyright 2026 Mazabodo. Custom addition to CRYENGINE 5.7.1, shared with the CRYENGINE community.
// Anyone interested is welcome to use and improve it.
#include "StdAfx.h"
#include "GlobalShaderCacheBuilderWorker.h"

#include <QDateTime>
#include <QDir>
#include <QDirIterator>
#include <QFile>
#include <QFileInfo>
#include <QProcess>
#include <QRegularExpression>
#include <QSaveFile>
#include <QSet>
#include <QTextStream>

// Code Modification - Global Shader Cache Builder Worker Contract: The worker consumes
// the shader list captured by the editor, deduplicates it, runs ShaderCacheGen in an
// isolated user root, validates the complete temporary cache, and only then promotes it
// to Engine/Shaders/Cache. Promotion keeps the previous cache recoverable until the new
// directory is known-good; cancellation or any failed validation leaves the last valid
// engine cache untouched. All progress is reported through queued Qt signals because this
// object never accesses editor entities, viewports, or other main-thread-only state.
// End of Code Modification - Global Shader Cache Builder Worker Contract

namespace
{
QString NormalizedPath(const QString& path)
{
	return QDir::cleanPath(QDir::fromNativeSeparators(path));
}

QString QuotedLogArgument(const QString& value)
{
	return value.contains(' ') ? QString("\"%1\"").arg(value) : value;
}
}

CGlobalShaderCacheBuilderWorker::CGlobalShaderCacheBuilderWorker(const SGlobalShaderCacheBuildParams& params)
	: m_params(params)
	, m_cancelRequested(0)
{
}

void CGlobalShaderCacheBuilderWorker::RequestCancel()
{
	m_cancelRequested.storeRelease(1);
}

bool CGlobalShaderCacheBuilderWorker::IsCancelled() const
{
	return m_cancelRequested.loadAcquire() != 0;
}

QString CGlobalShaderCacheBuilderWorker::ShaderListPath() const
{
	return NormalizedPath(m_params.userRoot + "/shaders/shaderlist.txt");
}

QString CGlobalShaderCacheBuilderWorker::CanonicalShaderListPath() const
{
	return NormalizedPath(CookUserRoot() + "/shaders/shaderlist.txt");
}

QString CGlobalShaderCacheBuilderWorker::EngineShaderListPath() const
{
	return NormalizedPath(EngineCachePath() + "/GlobalShaderCacheShaderList.txt");
}

QString CGlobalShaderCacheBuilderWorker::ShaderCacheMissPath() const
{
	// ShaderCacheGen receives CookUserRoot as %USER%, so verification misses must be read from the same isolated folder.
	return NormalizedPath(CookUserRoot() + "/shaders/ShaderCacheMisses.txt");
}

QString CGlobalShaderCacheBuilderWorker::CookUserRoot() const
{
	return NormalizedPath(m_params.userRoot + "/GlobalShaderCacheCook");
}

// Code Modification - Shader Cache Builder Render Targets: Each renderer owns its own cache folder, so DX11 and DX12 builds never overwrite each other.
QString CGlobalShaderCacheBuilderWorker::CacheFolderName() const
{
	return m_params.renderTarget.compare("D3D12", Qt::CaseInsensitive) == 0 ? "D3D12" : "D3D11";
}

QString CGlobalShaderCacheBuilderWorker::RendererArgument() const
{
	return CacheFolderName() == "D3D12" ? "-dx12" : "-dx11";
}
// End of Code Modification - Shader Cache Builder Render Targets

QString CGlobalShaderCacheBuilderWorker::UserCachePath() const
{
	return NormalizedPath(CookUserRoot() + "/shaders/cache/" + CacheFolderName());
}

QString CGlobalShaderCacheBuilderWorker::EngineCachePath() const
{
	return NormalizedPath(m_params.engineRoot + "/Engine/Shaders/Cache/" + CacheFolderName());
}

QString CGlobalShaderCacheBuilderWorker::BuildingCachePath() const
{
	return NormalizedPath(m_params.engineRoot + "/Engine/Shaders/Cache/" + CacheFolderName() + ".building");
}

void CGlobalShaderCacheBuilderWorker::AnalyzeShaderList(
	const QString& path, int& totalCount, int& uniqueCount, int& duplicateCount, int& invalidCount, QStringList& invalidEntries) const
{
	totalCount = 0;
	uniqueCount = 0;
	duplicateCount = 0;
	invalidCount = 0;
	invalidEntries.clear();

	QFile file(path);
	if (!file.open(QIODevice::ReadOnly | QIODevice::Text))
		return;

	QSet<QString> uniqueEntries;
	const QRegularExpression validEntry(
		"^<\\d+>.+\\((VS|PS|GS|HS|DS|CS)\\)$",
		QRegularExpression::CaseInsensitiveOption);
	while (!file.atEnd())
	{
		const QString line = QString::fromUtf8(file.readLine()).trimmed();
		if (line.isEmpty() || line.startsWith("//"))
			continue;

		++totalCount;
		if (!validEntry.match(line).hasMatch())
		{
			++invalidCount;
			if (invalidEntries.size() < 200)
				invalidEntries.push_back(line);
			continue;
		}

		const int previousSize = uniqueEntries.size();
		uniqueEntries.insert(line);
		if (uniqueEntries.size() == previousSize)
			++duplicateCount;
	}
	uniqueCount = uniqueEntries.size();
}

bool CGlobalShaderCacheBuilderWorker::DeduplicateShaderList(int& removedCount, QString& error, bool verifyInstalled) const
{
	removedCount = 0;
	error.clear();

	QStringList sourcePaths;
	// Code Modification - Shader Cache Builder: Live captures may include later editor work that was never part of the installed cache.
	if (verifyInstalled)
	{
		if (QFileInfo::exists(EngineShaderListPath()))
			sourcePaths.push_back(EngineShaderListPath());
	}
	else
	{
		if (QFileInfo::exists(ShaderListPath()))
			sourcePaths.push_back(ShaderListPath());
		if (CanReuseEngineShaderList() && QFileInfo::exists(EngineShaderListPath()))
			sourcePaths.push_back(EngineShaderListPath());
		// Code Modification - Shader Cache Builder Render Targets: A secondary target compiles the primary target's full list.
		if (!m_params.sourceShaderListPath.isEmpty() && QFileInfo::exists(m_params.sourceShaderListPath))
			sourcePaths.push_back(NormalizedPath(m_params.sourceShaderListPath));
		// End of Code Modification - Shader Cache Builder Render Targets
	}
	if (sourcePaths.isEmpty())
	{
		error = verifyInstalled ? "The installed cache has no recorded shader list."
		                        : "No live or compatible persisted shader list is available for deterministic deduplication.";
		return false;
	}

	QSet<QString> seen;
	QStringList entries;
	for (const QString& sourcePath : sourcePaths)
	{
		QFile source(sourcePath);
		if (!source.open(QIODevice::ReadOnly | QIODevice::Text))
		{
			error = QString("Could not read shader list for deterministic deduplication: %1").arg(source.errorString());
			return false;
		}
		while (!source.atEnd())
		{
			const QString entry = QString::fromUtf8(source.readLine()).trimmed();
			if (entry.isEmpty() || entry.startsWith("//"))
				continue;
			if (seen.contains(entry))
			{
				++removedCount;
				continue;
			}
			seen.insert(entry);
			entries.push_back(entry);
		}
	}
	entries.sort(Qt::CaseInsensitive);

	// Code Modification - Full Project Shader Cook: ShaderCacheGen receives a private user folder because Sandbox keeps
	// its live shader list open. This preserves atomic canonicalization without racing renderer writes or truncating them.
	const QString expectedCookParent = NormalizedPath(m_params.userRoot) + "/";
	if (!CookUserRoot().startsWith(expectedCookParent, Qt::CaseInsensitive)
	    || QFileInfo(CookUserRoot()).fileName() != "GlobalShaderCacheCook")
	{
		error = QString("Safety check rejected the isolated shader cook workspace: %1").arg(CookUserRoot());
		return false;
	}
	QDir cookRoot(CookUserRoot());
	if (cookRoot.exists() && !cookRoot.removeRecursively())
	{
		error = QString("Could not clear the isolated shader cook workspace: %1").arg(CookUserRoot());
		return false;
	}
	if (!QDir().mkpath(QFileInfo(CanonicalShaderListPath()).absolutePath()))
	{
		error = QString("Could not create the isolated shader cook workspace: %1").arg(CookUserRoot());
		return false;
	}

	QSaveFile destination(CanonicalShaderListPath());
	if (!destination.open(QIODevice::WriteOnly | QIODevice::Text))
	{
		error = QString("Could not stage the canonical shader list: %1").arg(destination.errorString());
		return false;
	}
	QTextStream stream(&destination);
	stream << "// Full Project Shader Cook - exact " << CacheFolderName() << " permutations, sorted and deduplicated.\n";
	for (const QString& entry : entries)
		stream << entry << "\n";
	stream.flush();
	if (!destination.commit())
	{
		error = QString("Could not atomically replace the canonical shader list: %1").arg(destination.errorString());
		return false;
	}
	// End of Code Modification - Full Project Shader Cook
	return true;
}

bool CGlobalShaderCacheBuilderWorker::CanReuseEngineShaderList() const
{
	QFile manifest(NormalizedPath(EngineCachePath() + "/GlobalShaderCacheManifest.txt"));
	if (!manifest.open(QIODevice::ReadOnly | QIODevice::Text))
		return false;

	while (!manifest.atEnd())
	{
		const QString line = QString::fromUtf8(manifest.readLine()).trimmed();
		if (line.startsWith("cook_signature="))
			return line.mid(QString("cook_signature=").size()) == m_params.cookSignature;
	}
	return false;
}

bool CGlobalShaderCacheBuilderWorker::RunShaderCacheGen(bool disableCompilation, bool useReadOnlyCache, QString& output)
{
	const QString executable = NormalizedPath(m_params.engineRoot + "/bin/win_x64/ShaderCacheGen.exe");
	if (!QFileInfo::exists(executable))
	{
		Log(QString("ERROR: ShaderCacheGen.exe was not found at %1").arg(executable));
		return false;
	}

	// Code Modification - Shader Cache Builder: Load job settings before renderer initialization, including verification with compilation disabled.
	QSaveFile config(CookUserRoot() + "/shadercachegen.cfg");
	const QByteArray settings = QString(
		"sys_spec_full=%1\n"
		"r_ShaderTarget=%5\n"
		"r_ShadersEditing=0\n"
		"r_ShadersAllowCompilation=%2\n"
		"r_ShaderCacheGenUseReadOnly=%3\n"
		"r_ShadersLogCacheMisses=%4\n"
		"sys_UserAnalyticsCollect=0\n"
		"sys_UserAnalyticsLogging=0\n")
		.arg(m_params.sysSpec > 0 ? m_params.sysSpec : 4)
		.arg(disableCompilation ? 0 : 1)
		.arg(useReadOnlyCache ? 1 : 0)
		.arg(disableCompilation ? 2 : 0)
		.arg(CacheFolderName()).toUtf8();
	if (!config.open(QIODevice::WriteOnly) || config.write(settings) != settings.size() || !config.commit())
	{
		Log(QString("ERROR: Could not write ShaderCacheGen job configuration: %1").arg(config.errorString()));
		return false;
	}

	const QStringList arguments = {
		"-project", QDir::toNativeSeparators(m_params.projectFile),
		"-shadercachejob", QDir::toNativeSeparators(CookUserRoot()),
		"-logfile", QDir::toNativeSeparators(CookUserRoot() + "/ShaderCacheGen.log"),
		RendererArgument(), "-noprompt"
	};
	// End of Code Modification - Shader Cache Builder

	Log(QString("Starting: %1 %2").arg(executable, QuotedLogArgument(arguments.join(" "))));

	QProcess process;
	process.setWorkingDirectory(m_params.engineRoot);
	process.setProcessChannelMode(QProcess::MergedChannels);
	process.start(executable, arguments);
	if (!process.waitForStarted(30000))
	{
		Log(QString("ERROR: ShaderCacheGen failed to start: %1").arg(process.errorString()));
		return false;
	}

	while (process.state() != QProcess::NotRunning)
	{
		if (IsCancelled())
		{
			process.terminate();
			if (!process.waitForFinished(5000))
				process.kill();
			process.waitForFinished(5000);
			Log("Shader cache generation was cancelled.");
			return false;
		}

		process.waitForReadyRead(250);
		const QString chunk = QString::fromLocal8Bit(process.readAll());
		if (!chunk.isEmpty())
		{
			output += chunk;
			const QStringList lines = chunk.split('\n', QString::SkipEmptyParts);
			for (const QString& line : lines)
				Log(line.trimmed());
		}
	}

	output += QString::fromLocal8Bit(process.readAll());
	if (process.exitStatus() != QProcess::NormalExit || process.exitCode() != 0)
	{
		Log(QString("ERROR: ShaderCacheGen exited with code %1.").arg(process.exitCode()));
		return false;
	}
	// Code Modification - Shader Cache Builder: The console job can exit successfully even if a listed stage was never processed.
	if (!output.contains("All shaders combinations compiled", Qt::CaseInsensitive)
	    || output.contains("Shader cache coverage failure:", Qt::CaseInsensitive))
	{
		Log("ERROR: ShaderCacheGen did not process every requested shader stage.");
		return false;
	}
	return true;
}

bool CGlobalShaderCacheBuilderWorker::RunCacheVerification(
	bool useReadOnlyCache, QString& output, QStringList& misses, QString& error)
{
	output.clear();
	misses.clear();
	error.clear();

	// Code Modification - Global Shader Cache Builder: A read-only ShaderCacheGen pass can remove its writable user
	// cache while shutting down. Preserve the generated cache transactionally so verification cannot consume the build
	// that still needs to be staged and promoted.
	const QString verificationBackupRoot = NormalizedPath(CookUserRoot() + "/ShaderCacheVerificationBackup");
	const QString verificationBackupCache = NormalizedPath(verificationBackupRoot + "/" + CacheFolderName());
	if (!useReadOnlyCache)
	{
		QDir backupRoot(verificationBackupRoot);
		if (backupRoot.exists() && !backupRoot.removeRecursively())
		{
			error = QString("Could not clear the cache-verification backup: %1").arg(verificationBackupRoot);
			return false;
		}
		if (!CopyDirectory(UserCachePath(), verificationBackupCache))
		{
			error = QString("Could not preserve the generated cache before read-only verification: %1").arg(UserCachePath());
			return false;
		}
	}
	// End of Code Modification - Global Shader Cache Builder

	const QString missPath = ShaderCacheMissPath();
	if (!QDir().mkpath(QFileInfo(missPath).absolutePath()))
	{
		error = QString("Could not create the isolated cache-miss directory: %1").arg(QFileInfo(missPath).absolutePath());
		return false;
	}

	QFile clearFile(missPath);
	if (!clearFile.open(QIODevice::WriteOnly | QIODevice::Truncate))
	{
		error = QString("Could not clear the isolated cache-miss log: %1").arg(clearFile.errorString());
		return false;
	}
	clearFile.close();

	const bool processSuccess = RunShaderCacheGen(true, useReadOnlyCache, output);

	if (!useReadOnlyCache)
	{
		QDir generatedCache(UserCachePath());
		if (generatedCache.exists() && !generatedCache.removeRecursively())
		{
			error = QString("Could not replace the cache altered by read-only verification: %1").arg(UserCachePath());
			return false;
		}
		if (!CopyDirectory(verificationBackupCache, UserCachePath()))
		{
			error = QString("Could not restore the generated cache after read-only verification: %1").arg(UserCachePath());
			return false;
		}
		QDir(verificationBackupRoot).removeRecursively();
	}

	if (!processSuccess)
	{
		error = "ShaderCacheGen did not finish successfully during read-only verification.";
		return false;
	}

	QFile generatedMisses(missPath);
	if (!generatedMisses.open(QIODevice::ReadOnly | QIODevice::Text))
	{
		error = QString("Could not read the isolated cache-miss log: %1").arg(generatedMisses.errorString());
		return false;
	}
	while (!generatedMisses.atEnd())
	{
		const QString miss = QString::fromUtf8(generatedMisses.readLine()).trimmed();
		if (!miss.isEmpty())
			misses.push_back(miss);
	}
	generatedMisses.close();
	QFile::remove(missPath);
	return true;
}

bool CGlobalShaderCacheBuilderWorker::CopyDirectory(const QString& sourcePath, const QString& destinationPath)
{
	const QDir source(sourcePath);
	if (!source.exists())
		return false;

	if (!QDir().mkpath(destinationPath))
		return false;

	QDirIterator iterator(sourcePath, QDir::AllEntries | QDir::NoDotAndDotDot, QDirIterator::Subdirectories);
	while (iterator.hasNext())
	{
		if (IsCancelled())
			return false;

		const QString sourceEntry = iterator.next();
		const QString relativeEntry = source.relativeFilePath(sourceEntry);
		const QString destinationEntry = NormalizedPath(destinationPath + "/" + relativeEntry);
		const QFileInfo info(sourceEntry);
		if (info.isDir())
		{
			if (!QDir().mkpath(destinationEntry))
				return false;
		}
		else
		{
			QDir().mkpath(QFileInfo(destinationEntry).absolutePath());
			if (!QFile::copy(sourceEntry, destinationEntry))
				return false;
		}
	}
	return true;
}

bool CGlobalShaderCacheBuilderWorker::ValidateCache(const QString& cachePath, QStringList& errors, int& fileCount, qint64& byteCount) const
{
	fileCount = 0;
	byteCount = 0;
	int binaryFxCount = 0;
	int stageCacheCount = 0;
	int populatedStageCacheCount = 0;

	const QFileInfo lookupData(NormalizedPath(cachePath + "/lookupdata.bin"));
	if (!lookupData.exists() || lookupData.size() <= 0)
		errors << "lookupdata.bin is missing or empty.";

	QDirIterator iterator(cachePath, QDir::Files, QDirIterator::Subdirectories);
	while (iterator.hasNext())
	{
		const QFileInfo info(iterator.next());
		++fileCount;
		byteCount += info.size();
		const QString suffix = info.suffix().toLower();
		if (suffix == "cfxb" || suffix == "cfib")
			++binaryFxCount;
		const QString normalized = QDir::fromNativeSeparators(info.absoluteFilePath());
		if (normalized.contains("/CGPShaders/", Qt::CaseInsensitive)
		    || normalized.contains("/CGVShaders/", Qt::CaseInsensitive)
		    || normalized.contains("/CGGShaders/", Qt::CaseInsensitive)
		    || normalized.contains("/CGHShaders/", Qt::CaseInsensitive)
		    || normalized.contains("/CGDShaders/", Qt::CaseInsensitive)
		    || normalized.contains("/CGCShaders/", Qt::CaseInsensitive))
		{
			++stageCacheCount;
			if (info.size() > 16)
				++populatedStageCacheCount;
		}
	}

	if (binaryFxCount == 0)
		errors << "No parsed .cfxb/.cfib shader binaries were generated.";
	if (stageCacheCount == 0)
		errors << QString("No %1 stage-cache files were generated.").arg(CacheFolderName());
	else if (populatedStageCacheCount == 0)
		errors << QString("%1 stage-cache files contain no compiled shader entries.").arg(CacheFolderName());
	if (fileCount == 0)
		errors << "The cache directory is empty.";

	return errors.isEmpty();
}

bool CGlobalShaderCacheBuilderWorker::PromoteCache(const QString& buildingPath, const QString& finalPath, QString& backupPath)
{
	const QFileInfo buildingInfo(buildingPath);
	const QFileInfo finalInfo(finalPath);
	QDir parent(finalInfo.absolutePath());
	if (!parent.exists() && !QDir().mkpath(parent.absolutePath()))
		return false;

	if (finalInfo.exists())
	{
		backupPath = NormalizedPath(finalPath + ".backup-" + QDateTime::currentDateTime().toString("yyyyMMdd-hhmmss"));
		if (!parent.rename(finalInfo.fileName(), QFileInfo(backupPath).fileName()))
		{
			Log("ERROR: The active engine cache could not be moved to a timestamped backup. Restart Sandbox and retry.");
			return false;
		}
	}

	if (!parent.rename(buildingInfo.fileName(), finalInfo.fileName()))
	{
		Log("ERROR: The validated .building cache could not be promoted.");
		if (!backupPath.isEmpty())
			parent.rename(QFileInfo(backupPath).fileName(), finalInfo.fileName());
		return false;
	}
	return true;
}

QString CGlobalShaderCacheBuilderWorker::WriteReport(const QString& operation, bool success, const QStringList& details) const
{
	const QString reportPath = NormalizedPath(m_params.userRoot + "/shaders/GlobalShaderCacheBuilderReport.txt");
	QDir().mkpath(QFileInfo(reportPath).absolutePath());
	QFile report(reportPath);
	if (report.open(QIODevice::WriteOnly | QIODevice::Text))
	{
		QTextStream stream(&report);
		stream << "Full Project Shader Cook\n";
		stream << "Operation: " << operation << "\n";
		stream << "Result: " << (success ? "SUCCESS" : "FAILED") << "\n";
		stream << "Timestamp: " << QDateTime::currentDateTime().toString(Qt::ISODate) << "\n";
		stream << "Project: " << m_params.projectFile << "\n";
		stream << "Engine build: " << m_params.engineBuild << "\n";
		stream << "Render target: " << CacheFolderName() << "\n";
			stream << "Profile: " << m_params.profileName << "\n";
		stream << "Scope: " << m_params.scopeName << "\n";
		stream << "Coverage assets: " << m_params.coverageAssetCount << "\n";
		stream << "Rendered asset/profile entries: " << m_params.coverageRenderedAssetProfiles << "\n";
		stream << "Skipped unchanged asset/profile entries: " << m_params.coverageSkippedAssetProfiles << "\n";
		stream << "Rendered feature/level profiles: " << m_params.coverageRenderedFeatureProfiles << "\n";
		stream << "Skipped unchanged feature/level profiles: " << m_params.coverageSkippedFeatureProfiles << "\n";
		stream << "Assets per temporary batch: " << m_params.coverageBatchSize << "\n";
		stream << "Coverage levels: " << m_params.coverageLevelCount << "\n";
		stream << "Coverage passes: " << m_params.coveragePassCount << "\n";
		stream << "Coverage frames: " << m_params.coverageFrameCount << "\n";
		stream << "Combinations before discovery: " << m_params.initialCombinationCount << "\n";
		stream << "Combinations after discovery: " << m_params.finalCombinationCount << "\n";
		stream << "Temporary entity failures: " << m_params.failedCoverageAssets.size() << "\n";
		stream << "Cook signature: " << m_params.cookSignature << "\n";
		if (!m_params.coverageOriginsPath.isEmpty())
			stream << "Coverage origins: " << m_params.coverageOriginsPath << "\n";
		stream << "Engine cache: " << EngineCachePath() << "\n\n";
		for (const QString& failedAsset : m_params.failedCoverageAssets)
			stream << "TEMPORARY ENTITY FAILED: " << failedAsset << "\n";
		if (!m_params.failedCoverageAssets.isEmpty())
			stream << "\n";
		for (const QString& detail : details)
			stream << detail << "\n";
	}
	return reportPath;
}

void CGlobalShaderCacheBuilderWorker::Build()
{
	QStringList report;
	Progress(5, "Validating shader list");

	const QFileInfo shaderList(ShaderListPath());
	const QFileInfo persistedShaderList(EngineShaderListPath());
	if ((!shaderList.exists() || shaderList.size() <= 0)
	    && (!CanReuseEngineShaderList() || !persistedShaderList.exists() || persistedShaderList.size() <= 0))
	{
		report << QString("Both the live shader list and compatible persisted shader list are missing or empty.");
		report << QString("Live shader list: %1").arg(ShaderListPath());
		report << QString("Persisted shader list: %1").arg(EngineShaderListPath());
		const QString path = WriteReport("Build", false, report);
		Finished(false, path);
		return;
	}
	report << QString("Live shader list: %1 (%2 bytes)").arg(ShaderListPath()).arg(shaderList.exists() ? shaderList.size() : 0);
	if (CanReuseEngineShaderList() && persistedShaderList.exists())
		report << QString("Compatible persisted shader list: %1 (%2 bytes)").arg(EngineShaderListPath()).arg(persistedShaderList.size());

	int listTotal = 0;
	int listUnique = 0;
	int listDuplicates = 0;
	int listInvalid = 0;
	QStringList invalidEntries;
	if (shaderList.exists() && shaderList.size() > 0)
		AnalyzeShaderList(ShaderListPath(), listTotal, listUnique, listDuplicates, listInvalid, invalidEntries);
	report << QString("Shader-list entries: %1 total, %2 unique, %3 duplicates, %4 invalid.")
	          .arg(listTotal).arg(listUnique).arg(listDuplicates).arg(listInvalid);
	for (const QString& invalid : invalidEntries)
		report << QString("INVALID SHADER-LIST ENTRY: %1").arg(invalid);
	if (listInvalid > 0)
	{
		report << "ShaderCacheGen was not started because malformed list entries would make the result incomplete or unverifiable.";
		const QString path = WriteReport("Build", false, report);
		Finished(false, path);
		return;
	}

	int removedDuplicates = 0;
	QString deduplicationError;
	if (!DeduplicateShaderList(removedDuplicates, deduplicationError))
	{
		report << deduplicationError;
		const QString path = WriteReport("Build", false, report);
		Finished(false, path);
		return;
	}
	AnalyzeShaderList(CanonicalShaderListPath(), listTotal, listUnique, listDuplicates, listInvalid, invalidEntries);
	report << QString("Canonical shader list written atomically: %1 exact unique entries; %2 duplicate lines removed.")
	          .arg(listUnique)
	          .arg(removedDuplicates);
	report << QString("Isolated shader cook workspace: %1").arg(CookUserRoot());
	if (listTotal != listUnique || listDuplicates != 0 || listInvalid != 0)
	{
		report << "Canonical shader-list verification failed after deduplication.";
		const QString path = WriteReport("Build", false, report);
		Finished(false, path);
		return;
	}

	Progress(15, "Compiling shader permutations");
	QString compilerOutput;
	if (!RunShaderCacheGen(false, false, compilerOutput))
	{
		report << "ShaderCacheGen did not finish successfully.";
		const QString path = WriteReport("Build", false, report);
		Finished(false, path);
		return;
	}

	QStringList compilerFailures;
	const QStringList compilerLines = compilerOutput.split('\n', QString::SkipEmptyParts);
	int compileRequestCount = 0;
	int compilerFailureCount = 0;
	for (const QString& rawLine : compilerLines)
	{
		const QString line = rawLine.trimmed();
		// Code Modification - Shader Cache Builder: Renderer compiler messages include a worker number before "Compile".
		static const QRegularExpression compileMessage("^\\d+: Compile ", QRegularExpression::CaseInsensitiveOption);
		if (compileMessage.match(line).hasMatch())
			++compileRequestCount;
		if (line.contains("Couldn't compile HW shader", Qt::CaseInsensitive)
		    || line.contains("error X", Qt::CaseInsensitive))
		{
			++compilerFailureCount;
			if (compilerFailures.size() < 200)
				compilerFailures.push_back(line);
		}
	}
	report << QString("ShaderCacheGen compile requests reported: %1.").arg(compileRequestCount);
	report << QString("Shader compiler error lines: %1.").arg(compilerFailureCount);
	for (const QString& failure : compilerFailures)
		report << QString("COMPILER ERROR: %1").arg(failure);
	if (compilerFailureCount > 0)
	{
		report << "Global cache was not promoted because the compiler reported failed permutations.";
		const QString path = WriteReport("Build", false, report);
		Finished(false, path);
		return;
	}

	Progress(68, "Verifying generated cache coverage");
	QString verificationOutput;
	QStringList verificationMisses;
	QString verificationError;
	if (!RunCacheVerification(false, verificationOutput, verificationMisses, verificationError))
	{
		report << verificationError;
		report << "Global cache was not promoted because generated-cache verification could not complete.";
		const QString path = WriteReport("Build", false, report);
		Finished(false, path);
		return;
	}
	report << QString("Generated-cache verification misses: %1.").arg(verificationMisses.size());
	for (const QString& miss : verificationMisses.mid(0, 200))
		report << QString("GENERATED CACHE MISS: %1").arg(miss);
	if (!verificationMisses.isEmpty())
	{
		report << "Global cache was not promoted because the generated cache does not cover its canonical shader list.";
		const QString path = WriteReport("Build", false, report);
		Finished(false, path);
		return;
	}

	if (IsCancelled())
	{
		report << "Cancelled before staging.";
		const QString path = WriteReport("Build", false, report);
		Finished(false, path);
		return;
	}

	Progress(75, "Creating transactional staging cache");
	const QString buildingPath = BuildingCachePath();
	const QString expectedBuildingRoot = NormalizedPath(m_params.engineRoot + "/Engine/Shaders/Cache/");
	if (!NormalizedPath(buildingPath).startsWith(expectedBuildingRoot, Qt::CaseInsensitive))
	{
		report << "Safety check rejected the temporary cache path.";
		const QString path = WriteReport("Build", false, report);
		Finished(false, path);
		return;
	}

	QDir building(buildingPath);
	if (building.exists() && !building.removeRecursively())
	{
		report << QString("Could not clear old temporary cache: %1").arg(buildingPath);
		const QString path = WriteReport("Build", false, report);
		Finished(false, path);
		return;
	}

	if (!CopyDirectory(UserCachePath(), buildingPath))
	{
		report << QString("Could not copy user cache from %1 to staging.").arg(UserCachePath());
		const QString path = WriteReport("Build", false, report);
		Finished(false, path);
		return;
	}
	const QString stagedShaderList = NormalizedPath(buildingPath + "/GlobalShaderCacheShaderList.txt");
	QFile::remove(stagedShaderList);
	if (!QFile::copy(CanonicalShaderListPath(), stagedShaderList))
	{
		report << QString("Could not persist the canonical shader list in staging: %1").arg(stagedShaderList);
		const QString path = WriteReport("Build", false, report);
		Finished(false, path);
		return;
	}

	Progress(88, "Validating generated cache");
	QStringList validationErrors;
	int fileCount = 0;
	qint64 byteCount = 0;
	if (!ValidateCache(buildingPath, validationErrors, fileCount, byteCount))
	{
		report << validationErrors;
		report << QString("Staging cache retained for inspection: %1").arg(buildingPath);
		const QString path = WriteReport("Build", false, report);
		Finished(false, path);
		return;
	}

	QFile manifest(NormalizedPath(buildingPath + "/GlobalShaderCacheManifest.txt"));
	if (!manifest.open(QIODevice::WriteOnly | QIODevice::Text))
	{
		report << QString("Could not create the global cache manifest: %1").arg(manifest.fileName());
		const QString path = WriteReport("Build", false, report);
		Finished(false, path);
		return;
	}
	else
	{
		QTextStream stream(&manifest);
		// Code Modification - Shader Cache Builder: Mark the cache format for tools that deploy it.
		stream << "format=CRYENGINE-5.7.1-" << CacheFolderName() << "\n";
		stream << "created=" << QDateTime::currentDateTimeUtc().toString(Qt::ISODate) << "\n";
		stream << "engine_build=" << m_params.engineBuild << "\n";
		stream << "project=" << m_params.projectFile << "\n";
		stream << "render_target=" << CacheFolderName() << "\n";
		stream << "profile=" << m_params.profileName << "\n";
		stream << "scope=" << m_params.scopeName << "\n";
		stream << "cook_signature=" << m_params.cookSignature << "\n";
		stream << "coverage_assets=" << m_params.coverageAssetCount << "\n";
		stream << "coverage_rendered_asset_profiles=" << m_params.coverageRenderedAssetProfiles << "\n";
		stream << "coverage_skipped_asset_profiles=" << m_params.coverageSkippedAssetProfiles << "\n";
		stream << "coverage_rendered_feature_profiles=" << m_params.coverageRenderedFeatureProfiles << "\n";
		stream << "coverage_skipped_feature_profiles=" << m_params.coverageSkippedFeatureProfiles << "\n";
		stream << "coverage_batch_size=" << m_params.coverageBatchSize << "\n";
		stream << "coverage_levels=" << m_params.coverageLevelCount << "\n";
		stream << "coverage_passes=" << m_params.coveragePassCount << "\n";
		stream << "coverage_frames=" << m_params.coverageFrameCount << "\n";
		stream << "shader_list_total=" << listTotal << "\n";
		stream << "shader_list_unique=" << listUnique << "\n";
		stream << "shader_list_invalid=" << listInvalid << "\n";
		stream << "files=" << fileCount << "\n";
		stream << "bytes=" << byteCount << "\n";
		stream.flush();
		manifest.flush();
		manifest.close();
	}

	Progress(95, "Promoting validated engine cache");
	QString backupPath;
	if (!PromoteCache(buildingPath, EngineCachePath(), backupPath))
	{
		report << "Transactional promotion failed; the prior cache was preserved or restored.";
		report << QString("Validated staging cache: %1").arg(buildingPath);
		const QString path = WriteReport("Build", false, report);
		Finished(false, path);
		return;
	}

	report << QString("Promoted %1 files (%2 bytes).").arg(fileCount).arg(byteCount);
	report << QString("Engine cache: %1").arg(EngineCachePath());
	if (!backupPath.isEmpty())
		report << QString("Previous cache backup: %1").arg(backupPath);
	report << "Restart Sandbox before release verification so no prior cache objects remain resident.";

	const QString path = WriteReport("Build", true, report);
	Progress(100, QString("Global %1 shader cache built").arg(CacheFolderName()));
	Finished(true, path);
}

void CGlobalShaderCacheBuilderWorker::Verify()
{
	QStringList report;
	Progress(5, "Staging canonical shader list");

	int removedDuplicates = 0;
	QString deduplicationError;
	if (!DeduplicateShaderList(removedDuplicates, deduplicationError, true))
	{
		report << deduplicationError;
		const QString path = WriteReport("Verify Release Cache", false, report);
		Finished(false, path);
		return;
	}
	report << QString("Verification shader list staged with %1 duplicate lines removed.").arg(removedDuplicates);

	Progress(15, "Validating engine cache structure");

	QStringList validationErrors;
	int fileCount = 0;
	qint64 byteCount = 0;
	if (!ValidateCache(EngineCachePath(), validationErrors, fileCount, byteCount))
	{
		report << validationErrors;
		const QString path = WriteReport("Verify Release Cache", false, report);
		Finished(false, path);
		return;
	}

	Progress(35, "Running read-only release verification");
	QString verifierOutput;
	QStringList misses;
	QString verificationError;
	const bool processSuccess = RunCacheVerification(true, verifierOutput, misses, verificationError);
	const bool success = processSuccess && misses.isEmpty();
	if (!verificationError.isEmpty())
		report << verificationError;
	report << QString("Validated %1 cache files (%2 bytes).").arg(fileCount).arg(byteCount);
	report << QString("Runtime compilation: disabled during verifier process.");
	report << QString("Read-only engine cache policy: enabled during verifier process.");
	report << QString("Cache misses: %1").arg(misses.size());
	for (const QString& miss : misses.mid(0, 200))
		report << QString("MISS: %1").arg(miss.trimmed());
	if (misses.size() > 200)
		report << QString("... %1 additional misses omitted from this report.").arg(misses.size() - 200);

	const QString path = WriteReport("Verify Release Cache", success, report);
	Progress(100, success ? "Release cache verified" : "Release verification found missing permutations");
	Finished(success, path);
}
