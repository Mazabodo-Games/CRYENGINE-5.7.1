// Copyright 2026 Mazabodo. Custom addition to CRYENGINE 5.7.1, shared with the CRYENGINE community.
// Anyone interested is welcome to use and improve it.
#pragma once

#include <QObject>
#include <QAtomicInt>
#include <QString>
#include <QStringList>

struct SGlobalShaderCacheBuildParams
{
	QString engineRoot;
	QString projectRoot;
	QString projectFile;
	QString userRoot;
	QString profileName;
	QString scopeName;
	QString engineBuild;
	QString coverageOriginsPath;
	QString cookSignature;
	QString sourceShaderListPath; // optional complete list from another target; merged so incremental sessions stay complete
	QString renderTarget = "D3D11"; // "D3D11" or "D3D12"; selects the cache folder and the ShaderCacheGen renderer
	QStringList failedCoverageAssets;
	int     sysSpec = 0;
	int     coverageAssetCount = 0;
	int     coverageRenderedAssetProfiles = 0;
	int     coverageSkippedAssetProfiles = 0;
	int     coverageRenderedFeatureProfiles = 0;
	int     coverageSkippedFeatureProfiles = 0;
	int     coverageBatchSize = 0;
	int     coverageLevelCount = 0;
	int     coveragePassCount = 0;
	int     coverageFrameCount = 0;
	int     initialCombinationCount = 0;
	int     finalCombinationCount = 0;
};

// Code Modification - Global Shader Cache Builder: File promotion and child-process work run off the UI thread because a full shader list may take hours.
class CGlobalShaderCacheBuilderWorker final : public QObject
{
	Q_OBJECT

public:
	explicit CGlobalShaderCacheBuilderWorker(const SGlobalShaderCacheBuildParams& params);

public slots:
	void Build();
	void Verify();
	void RequestCancel();

signals:
	void Log(const QString& message);
	void Progress(int percent, const QString& status);
	void Finished(bool success, const QString& reportPath);

private:
	bool RunShaderCacheGen(bool disableCompilation, bool useReadOnlyCache, QString& output);
	bool RunCacheVerification(bool useReadOnlyCache, QString& output, QStringList& misses, QString& error);
	bool CopyDirectory(const QString& sourcePath, const QString& destinationPath);
	bool ValidateCache(const QString& cachePath, QStringList& errors, int& fileCount, qint64& byteCount) const;
	void AnalyzeShaderList(const QString& path, int& totalCount, int& uniqueCount, int& duplicateCount, int& invalidCount, QStringList& invalidEntries) const;
	// Code Modification - Shader Cache Builder: Verification checks the promoted cache against its own recorded permutations.
	bool DeduplicateShaderList(int& removedCount, QString& error, bool verifyInstalled = false) const;
	bool CanReuseEngineShaderList() const;
	bool PromoteCache(const QString& buildingPath, const QString& finalPath, QString& backupPath);
	QString WriteReport(const QString& operation, bool success, const QStringList& details) const;
	QString ShaderListPath() const;
	QString CanonicalShaderListPath() const;
	QString EngineShaderListPath() const;
	QString ShaderCacheMissPath() const;
	QString CookUserRoot() const;
	QString CacheFolderName() const;
	QString RendererArgument() const;
	QString UserCachePath() const;
	QString EngineCachePath() const;
	QString BuildingCachePath() const;
	bool IsCancelled() const;

	SGlobalShaderCacheBuildParams m_params;
	QAtomicInt m_cancelRequested;
};
// End of Code Modification - Global Shader Cache Builder
