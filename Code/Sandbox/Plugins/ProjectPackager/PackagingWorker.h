// Copyright 2026 Mazabodo. Custom addition to CRYENGINE 5.7.1, shared with the CRYENGINE community.
// Anyone interested is welcome to use and improve it.
// ProjectPackager — Background Packaging Worker
//
// Runs the full packaging pipeline on a QThread to keep the Sandbox UI
// responsive. Communicates with the main thread exclusively via Qt signals.

#pragma once

#include <QObject>
#include <QString>
#include <QStringList>
#include <QAtomicInt>

// Code Modification - Binary Configuration Selection: Keep deployment configuration explicit across the UI and worker.
enum class EPackagingBinaryConfiguration
{
	Profile = 0,
	Release
};
// End of Code Modification - Binary Configuration Selection

// -------------------------------------------------------------------------
// SPackagingParams — all settings needed to run a build
// -------------------------------------------------------------------------
struct SPackagingParams
{
	QString     projectDir;
	// Code Modification - Project Packager: Preserve the active descriptor in folders with multiple projects.
	QString     projectFile;
	QString     engineDir;
	// Code Modification - Project Shader Cache Deployment: The active editor may use a custom or per-instance user root.
	QString     shaderUserRoot;
	EPackagingBinaryConfiguration binaryConfiguration = EPackagingBinaryConfiguration::Profile;

	// Stage toggles
	bool        doClean       = true;
	bool        doPrepare     = true;
	bool        doPack        = true;
	bool        doEncrypt     = false;
	bool        doBuild       = true;
	// Texture reduction (0 = none, 1-3 = reduce level)
	int         textureReduceLevel = 0;

	// Per-category compression flags
	bool        compressTextures   = false;
	bool        compressGameData   = false;
	bool        compressObjects    = false;
	bool        compressAnimations = false;
	bool        compressAudio      = false;
	bool        compressGeomCaches = false;
	bool        compressVideos     = false;

	// Level list (relative paths inside <game>/Levels/)
	QStringList checkedLevels;
};

// -------------------------------------------------------------------------
// CPackagingWorker — QObject worker, moved onto a QThread by the window
// -------------------------------------------------------------------------
class CPackagingWorker : public QObject
{
	Q_OBJECT

public:
	explicit CPackagingWorker(QObject* pParent = nullptr);
	virtual ~CPackagingWorker() {}

	// Called from the main thread before starting the thread
	void SetParams(const SPackagingParams& params);

	// Request cancellation from any thread
	void RequestCancel();

public slots:
	// Entry point — called when the QThread starts
	void Run();

signals:
	void LogMessage(const QString& msg);
	void ProgressChanged(int percent, const QString& status);
	void Finished(bool success);

private:
	// ---- Pipeline stages ----
	void StageClean();
	// Code Modification - Project Packager Log: Keep the RC and texture steps within their assigned progress ranges.
	void StageTextureQuarantine(float baseProgress, float stepWeight);
	void StagePack();
	void StageCopyPaksUnencrypted();
	void StageEncrypt();
	void StageCopyBinaries();

	// ---- RC.exe launcher ----
	void RunRC(const QStringList& arguments, const QString& workingDir,
		const QString& logPrefix, const QString& stage, float baseProgress, float maxStepProgress, int estimatedFiles);

	// ---- PakEncrypt.exe launcher ----
	void RunPakEncrypt(const QString& srcPak, const QString& dstPak);

	// ---- Helpers ----
	QString GetGameFolderName() const;
	int     EstimateTotalFiles() const;
	bool    IsCancelled() const;
	void    Log(const QString& msg);
	void    Progress(int pct, const QString& status);
	void    CheckCancel(); // Throws if cancelled

	// Generate the RC XML job file and return its path
	QString GeneratePrepareXML();

	// ---- Progress accounting ----
	// totalWeight is computed from active stages, used to convert step weights → percent
	int  m_totalWeight  = 0;
	float m_currentPct = 0.f;

	// ---- State ----
	SPackagingParams m_params;
	QAtomicInt       m_cancelFlag;   // 0 = running, 1 = cancel requested
	QString          m_prepareXmlPath;
};

// Code Modification - Project Packager: Use the same key and executable lookup in the UI and worker.
QString ResolveProjectPackagerEncryptionDirectory(const QString& engineDir);
