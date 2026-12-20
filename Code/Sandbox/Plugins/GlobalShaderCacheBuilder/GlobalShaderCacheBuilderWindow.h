// Copyright 2026 Mazabodo. Custom addition to CRYENGINE 5.7.1, shared with the CRYENGINE community.
// Anyone interested is welcome to use and improve it.
#pragma once

#include "EditorFramework/Editor.h"
#include "GlobalShaderCacheBuilderWorker.h"
#include "AssetSystem/Asset.h"

#include <CryMath/Cry_Math.h>
#include <CryEntitySystem/IEntityBasicTypes.h>
#include <CryExtension/CryGUID.h>

#include <QStringList>
#include <QHash>
#include <QSet>
#include <QVector>

#include <atomic>
#include <memory>

class QCheckBox;
class QComboBox;
class QLabel;
class QLineEdit;
class QListWidget;
class QPlainTextEdit;
class QProgressBar;
class QPushButton;
class QSpinBox;
class QThread;
class QTimer;

// Code Modification - Global Shader Cache Builder: The dockable Qt tool owns render-based discovery while the worker owns blocking compilation and promotion.
class CGlobalShaderCacheBuilderWindow final : public CDockableEditor
{
	Q_OBJECT

public:
	explicit CGlobalShaderCacheBuilderWindow(QWidget* pParent = nullptr);
	virtual ~CGlobalShaderCacheBuilderWindow();

	virtual const char* GetEditorName() const override { return "Shader Cache Builder"; }
	// Code Modification - Shader Cache Builder Layout: Start compact and keep a usable resize limit.
	QRect GetPaneRect() override { return QRect(0, 0, 760, 560); }
	QSize GetMinSize() override { return QSize(600, 400); }
	QMenu* GetPaneMenu() const override;
	// End of Code Modification - Shader Cache Builder Layout
	virtual IViewPaneClass::EDockingDirection GetDockingDirection() const override
	{
		return IViewPaneClass::DOCK_FLOAT;
	}

private slots:
	void OnBrowseScopeFolder();
	void OnChooseAssets();
	void OnChooseLevels();
	void OnBuildClicked();
	void OnVerifyClicked();
	void OnCancelClicked();
	void OnClearTemporaryClicked();
	void OnOpenReportClicked();
	void OnWorkerLog(const QString& message);
	void OnWorkerProgress(int percent, const QString& status);
	void OnWorkerFinished(bool success, const QString& reportPath);
	void RefreshIdleStatus();
	void StartLevelCoverage();
	void LoadNextCoverageLevel();
	void ProcessLevelCoverageScenario();
	void FinishLevelCoverage();

private:
	struct SCoveragePass
	{
		int renderPass = 0;
		bool fog = false;
		bool underwater = false;
		float distance = 15.0f;
		float yawDegrees = 0.0f;
		int frameCount = 1;
		QString label;
	};

	void BuildUI();
	void RefreshPaths();
	// Code Modification - Shader Cache Builder Defaults: Seed the level list for projects without a saved selection.
	void PopulateLevelList(bool selectDefaults = false);
	void SyncSelectedLevelsFromList();
	void SetAllAdditionalLevelsChecked(bool checked);
	// Code Modification - Shader Cache Builder: Release verification can run without a discovery scene.
	bool ValidateConfiguration(QString& error, bool verifyRelease = false) const;
	void StartCoverage();
	void StartNextCoverageSpec();
	void StartNextCoverageBatch();
	void ProcessNextCoverageBatchFrame();
	void FinishCoverageBatch();
	std::vector<CAssetPtr> CollectCoverageAssets() const;
	bool IsCoverageAssetSupported(const CAsset& asset) const;
	bool SpawnCoverageBatch();
	bool SpawnCoverageAsset(const CAsset& asset, int batchSlot, int batchCount, EntityId& entityId);
	void DestroyCoverageBatch();
	void ApplyCoverageBatchLayout(const SCoveragePass& pass);
	void ValidateCoverageBatchVisibility();
	QVector<int> CollectDirtyAssetIndices(int spec);
	Matrix34 BuildStageViewTM(bool underwater) const;
	QString BuildCoverageStateKey(const CAsset& asset, int spec) const;
	QString BuildCoverageStateSignature(const CAsset& asset) const;
	QString BuildFeatureStateKey(const QString& levelPath, int spec) const;
	QString BuildFeatureStateSignature(const QString& levelPath) const;
	QString BuildGlobalCookSignature() const;
	bool HasUsableIncrementalCache() const;
	// Code Modification - Shader Cache Builder Render Targets: The active renderer is always built; the other one is optional.
	QString ActiveRenderTarget() const;
	QString OtherRenderTarget() const;
	void BuildTargetQueue();
	// End of Code Modification - Shader Cache Builder Render Targets
	void LoadCoverageState();
	void SaveCoverageState() const;
	void CaptureNewShaderOrigins(const QString& assetMetadata, const QString& passLabel);
	void FinishCoverage(bool success);
	void StartWorker(bool verify);
	void SetRunning(bool running);
	void SaveSettings();
	void LoadSettings();
	void Log(const QString& message);
	int CountShaderListLines() const;
	QString GetScopeFolder() const;
	QString GetUserRoot() const;
	SGlobalShaderCacheBuildParams BuildWorkerParams() const;
	void RestoreRuntimeSettings();

	QLineEdit* m_projectPath = nullptr;
	QLineEdit* m_enginePath = nullptr;
	QComboBox* m_scopeMode = nullptr;
	QLineEdit* m_scopeFolder = nullptr;
	QPushButton* m_browseScope = nullptr;
	QPushButton* m_chooseAssets = nullptr;
	QCheckBox* m_includeAssetSweep = nullptr;
	QSpinBox* m_batchSize = nullptr;
	QCheckBox* m_includeLevels = nullptr;
	QListWidget* m_levelList = nullptr;
	QPushButton* m_chooseLevels = nullptr;
	QPushButton* m_selectAllLevels = nullptr;
	QPushButton* m_clearLevels = nullptr;
	QCheckBox* m_alsoOtherTarget = nullptr;
	QCheckBox* m_profileCurrent = nullptr;
	QCheckBox* m_profileHigh = nullptr;
	QCheckBox* m_profileVeryHigh = nullptr;
	QLabel* m_assetCount = nullptr;
	QLabel* m_shaderCount = nullptr;
	QLabel* m_currentOperation = nullptr;
	QProgressBar* m_progress = nullptr;
	QPushButton* m_build = nullptr;
	QPushButton* m_verify = nullptr;
	QPushButton* m_cancel = nullptr;
	QPushButton* m_clearTemporary = nullptr;
	QPushButton* m_openReport = nullptr;
	QPlainTextEdit* m_log = nullptr;
	QTimer* m_idleStatusTimer = nullptr;

	QVector<SCoveragePass> m_coveragePasses;
	std::vector<CAssetPtr> m_coverageAssets;
	QVector<int> m_pendingAssetIndices;
	QVector<int> m_currentBatchAssetIndices;
	QVector<EntityId> m_stageEntityIds;
	QVector<int> m_stageAssetIndices;
	QSet<int> m_currentBatchVisibilityFailures;
	QSet<int> m_visibilityRetryAssets;
	QStringList m_selectedAssetMetadata;
	QStringList m_selectedLevelFiles;
	QStringList m_levelCoverageFiles;
	QStringList m_failedAssetMetadata;
	QVector<int> m_selectedSpecs;
	int m_coverageIndex = 0;
	int m_coverageAssetIndex = 0;
	int m_assetCoverageSpecIndex = 0;
	int m_currentAssetPassIndex = 0;
	int m_currentBatchFrameIndex = 0;
	int m_renderedAssetProfiles = 0;
	int m_renderedFeatureProfiles = 0;
	int m_failedAssetRenders = 0;
	int m_skippedUnchangedAssets = 0;
	int m_skippedUnchangedFeatureProfiles = 0;
	int m_levelCoverageIndex = 0;
	int m_levelScenarioIndex = 0;
	int m_levelSpecIndex = 0;
	int m_levelFrameIndex = 0;
	int m_initialShaderCount = 0;
	int m_originalSpec = 0;
	int m_originalCapture = 0;
	int m_originalSandboxAsync = 0;
	int m_originalShadersAsync = 0;
	int m_originalCookRenderPass = 0;
	int m_originalFog = 0;
	bool m_runtimeSettingsSaved = false;
	bool m_levelCoverageStarted = false;
	bool m_cancelRequested = false;
	bool m_running = false;
	bool m_currentWorkerVerify = false;
	QStringList m_targetQueue;
	QString m_currentTarget;
	QString m_primaryTarget;
	int m_targetIndex = 0;
	int m_targetCount = 1;
	bool m_updatingLevelList = false;
	// Code Modification - Shader Cache Builder Defaults: Restore controls without saving partially loaded preferences.
	bool m_loadingSettings = false;
	QString m_lastReportPath;
	QString m_coverageOriginsPath;
	QString m_coverageStatePath;
	QString m_globalCookSignature;
	QString m_originalLevelFile;
	Matrix34 m_originalViewTM = IDENTITY;
	Matrix34 m_loadedLevelViewTM = IDENTITY;
	Matrix34 m_stageViewTM = IDENTITY;
	bool m_originalViewTMSaved = false;
	bool m_detachedCameraObject = false;
	CryGUID m_originalCameraObjectId = CryGUID::Null();
	qint64 m_shaderListReadOffset = 0;
	qint64 m_totalCoverageFrames = 0;
	qint64 m_completedCoverageFrames = 0;
	QHash<QString, QString> m_coverageState;
	std::shared_ptr<std::atomic_bool> m_coverageCancelToken;

	QThread* m_workerThread = nullptr;
	CGlobalShaderCacheBuilderWorker* m_worker = nullptr;
};
// End of Code Modification - Global Shader Cache Builder
