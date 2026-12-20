// Copyright 2026 Mazabodo. Custom addition to CRYENGINE 5.7.1, shared with the CRYENGINE community.
// Anyone interested is welcome to use and improve it.

// Code Modification - LOD Generator: Define the complete Qt authoring shell and its non-destructive source/preview state.
#pragma once

#include <QtViewPane.h>
#include <CryCore/smartptr.h>

#include <QString>
// Code Modification - LOD Generator Batch: Settings snapshots and path lists for the batch queue.
#include <QStringList>
#include <QVariantMap>

#include <functional>
// End of Code Modification - LOD Generator Batch

class CLODPreviewWidget;
class QCheckBox;
class QComboBox;
class QDoubleSpinBox;
class QGroupBox;
class QLabel;
class QLineEdit;
class QListWidget;
class QProgressBar;
class QPushButton;
class QSpinBox;
class QTabWidget;
class QToolButton;
class QTreeWidget;
class QTreeWidgetItem;
class QListWidgetItem; // Code Modification - LOD Generator Batch: queue entries.
class QTimer; // Code Modification - LOD Generator Background Tasks: progress polling timer.
struct IStatObj;

class CLODGeneratorWindow final : public CDockableWidget
{
	Q_OBJECT

public:
	explicit CLODGeneratorWindow(QWidget* pParent = nullptr);
	virtual ~CLODGeneratorWindow();

	virtual const char* GetPaneTitle() const override { return "LOD Generator"; }

	// Code Modification - LOD Generator Scripting: Entry points shared by the UI and the lodgen Python
	// commands. Each one returns when its work is finished; the editor keeps running meanwhile.
	static CLODGeneratorWindow* GetActiveInstance();
	bool    LoadSourceFile(const QString& sourcePath);
	bool    LoadSelectedObject();
	bool    ApplyPreset(const QString& presetName);
	bool    SetSetting(const QString& key, const QString& value, QString& error);
	bool    SetLodSetting(int lod, const QString& key, const QString& value, QString& error);
	bool    RunPreviewChain();
	bool    RunGenerateAll();
	bool    ExportGeneratedLods();
	void    RequestCancel();
	bool    SelectLod(int lod);
	bool    CaptureLod(int lod, const QString& imagePath, int width, int height);
	void    SetPreviewStudioLighting(bool enable); // Code Modification - LOD Generator Preview Lighting: lodgen toggle.
	bool    IsBusy() const { return m_jobDepth > 0; }
	QString GetStatusJson() const;
	int     AddBatchPaths(const QStringList& paths);
	int     AddBatchFolder(const QString& folder);
	void    ClearBatch();
	int     AssignBatchPreset(const QString& presetName, bool selectedOnly);
	bool    RunBatch(bool retryFailedOnly);
	void    SetBatchPaused(bool paused);
	bool    ExportBatchReport(const QString& reportPath);
	// End of Code Modification - LOD Generator Scripting

private slots:
	void OnBrowseSource();
	void OnUseSelected();
	void OnReloadSource();
	void OnValidateSource();
	void OnLodSelectionChanged();
	void OnWireframeToggled(bool enabled);
	void OnNormalsToggled(bool enabled);
	void OnFitCamera();
	void OnAddLod();
	void OnRemoveLod();
	void OnAutoDistribute();
	void OnGeometryMethodChanged(int index);
	void OnProcessingModeChanged(int index);
	void OnGenerationSettingsChanged();
	void OnGenerateRequested();
	void OnGenerateAllRequested();
	void OnExportRequested();
	void OnLodCountChanged(int count);
	// Code Modification - LOD Generator Cancel and Batch: Button handlers.
	void OnCancelRequested();
	void OnPresetChanged(int index);
	void OnBatchAddSelected();
	void OnBatchAddFiles();
	void OnBatchAddFolder();
	void OnBatchRemove();
	void OnBatchAssignPreset();
	void OnBatchProcess();
	void OnBatchPauseToggled();
	void OnBatchRetryFailed();
	void OnBatchExportReport();
	// End of Code Modification - LOD Generator Cancel and Batch

private:
	void BuildInterface();
	QWidget* BuildSourceBar();
	QWidget* BuildSettingsPanel();
	QWidget* BuildPreviewPanel();
	QWidget* BuildLodChainPanel();
	QWidget* BuildTaskPanel();
	QWidget* BuildActionBar();
	QWidget* BuildGeometryTab();
	QWidget* BuildAttributesTab();
	QWidget* BuildMaterialBakeTab();
	QWidget* BuildExportTab();
	QWidget* BuildBatchTab();

	void LoadSource(const QString& sourcePath);
	void RefreshSourceInformation();
	void RefreshLodChain();
	void RefreshSelectedLodInformation();
	void RefreshLodRowAppearance();
	void InvalidateGeneratedGeometry(const QString& reason);
	bool GeneratePreviewLod(QTreeWidgetItem* pItem);
	bool BakeMaterialChain();
	void ApplyAutomaticLodSettings();
	void ConfigureLodRow(QTreeWidgetItem* pItem, int lod, float ratio);
	void SetStatus(const QString& text, bool isError = false);
	QString GetSelectedObjectGeometryPath() const;
	void AddPlannedLodRow(int lod, float ratio);
	int GetSelectedLod() const;
	QString ResolveSourcePath() const;
	// Code Modification - LOD Generator Background Tasks: Job scope, UI locking and progress mapping.
	friend struct SLODGeneratorJobScope;
	void    BeginJob();
	void    EndJob();
	void    SetInteractionLocked(bool locked);
	bool    RunHeavyStep(const std::function<bool()>& step, int progressStart, int progressEnd);
	void    OnProgressTimer();
	void    WaitWhileBatchPaused();
	// End of Code Modification - LOD Generator Background Tasks
	// Code Modification - LOD Generator Batch: Settings snapshots and queue presentation.
	QVariantMap CaptureSettings() const;
	void        ApplySettings(const QVariantMap& settings);
	void        RefreshBatchItem(QListWidgetItem* pItem);
	void        UpdateBatchButtons();
	QString     MakeAbsoluteSourcePath(const QString& sourcePath) const;
	QString     DescribeGeneratedLods() const;
	// End of Code Modification - LOD Generator Batch

private:
	QLineEdit* m_pSourcePathEdit;
	QLineEdit* m_pMaterialPathEdit;
	QLineEdit* m_pReferencePathEdit;
	QLabel* m_pSourceSummaryLabel;
	QLabel* m_pPreviewStatsLabel;
	QLabel* m_pStatusLabel;
	QProgressBar* m_pProgressBar;
	QTabWidget* m_pSettingsTabs;
	CLODPreviewWidget* m_pPreview;
	QTreeWidget* m_pLodTree;
	QComboBox* m_pGeometryMethodCombo;
	QComboBox* m_pVoxelSurfaceModeCombo;
	QComboBox* m_pPresetCombo;
	QSpinBox* m_pLodCountSpin;
	QSpinBox* m_pVoxelResolutionSpin;
	QSpinBox* m_pVoxelMergeDistanceSpin;
	QSpinBox* m_pVoxelShellThicknessSpin;
	QSpinBox* m_pVoxelSmoothingSpin;
	QDoubleSpinBox* m_pMaximumErrorSpin;
	QDoubleSpinBox* m_pNormalWeightSpin;
	QDoubleSpinBox* m_pUvWeightSpin;
	QCheckBox* m_pProtectBordersCheck;
	QCheckBox* m_pPermissiveCheck;
	QCheckBox* m_pRegularizeCheck;
	QCheckBox* m_pPruneComponentsCheck;
	QCheckBox* m_pTransferLod0NormalsCheck;
	QComboBox* m_pProcessingModeCombo;
	QSpinBox* m_pAtlasPaddingSpin;
	// Code Modification - LOD Generator Billboard LOD: Last-LOD representation and its plane parameters.
	QComboBox*      m_pLastLodModeCombo = nullptr;
	QSpinBox*       m_pBillboardPlaneSpin = nullptr;
	QDoubleSpinBox* m_pBillboardFidelitySpin = nullptr;
	QSpinBox*       m_pBillboardCrossSpin = nullptr;
	QComboBox*      m_pBillboardResolutionCombo = nullptr;
	QComboBox*      m_pBillboardBandsCombo = nullptr;
	QComboBox*      m_pImpostorCoverageCombo = nullptr;
	QSpinBox*       m_pImpostorColumnsSpin = nullptr;
	QSpinBox*       m_pImpostorRowsSpin = nullptr;
	QLabel*         m_pImpostorCostLabel = nullptr;
	void            UpdateImpostorCost();
	bool            LastLodUsesBillboard() const;
	bool            IsLastLodRow(int row) const;
	void            RefreshLastLodControls();
	bool            GenerateBillboardLod(QTreeWidgetItem* pItem, int lod, bool bake);
	// End of Code Modification - LOD Generator Billboard LOD
	QLineEdit* m_pTextureFolderEdit;
	QGroupBox* m_pVisualChangeGroup;
	QGroupBox* m_pModernGroup;
	QGroupBox* m_pVoxelGroup;
	QGroupBox* m_pBakeOptionsGroup;
	QGroupBox* m_pBakeMapsGroup;
	QGroupBox* m_pBakeOutputGroup;
	QPushButton* m_pGenerateButton;
	QPushButton* m_pGenerateAllButton;
	QString m_loadedSourcePath;
	_smart_ptr<IStatObj> m_pVoxelCanonicalObject;
	int m_existingMaxLod;
	int m_sourceTextureResolution;
	bool m_sourceValid;
	bool m_hasGeneratedPreview;
	bool m_updatingLodConfiguration;
	// Code Modification - LOD Generator Cancel and Batch: Job, cancel and batch state.
	QWidget*            m_pSourceBar;
	QWidget*            m_pLodChainPanel;
	QWidget*            m_pActionBar;
	QPushButton*        m_pCancelButton;
	QToolButton*        m_pStudioLightingButton = nullptr; // Code Modification - LOD Generator Preview Lighting: rig toggle.
	QTimer*             m_pProgressTimer;
	QListWidget*        m_pBatchQueue;
	QPushButton*        m_pBatchPauseButton;
	QPushButton*        m_pBatchCancelButton;
	QList<QPushButton*> m_batchEditButtons;
	int                 m_jobDepth;
	int                 m_stepProgressStart;
	int                 m_stepProgressEnd;
	bool                m_applyingSettings;
	bool                m_batchRunning;
	bool                m_batchPaused;
	bool                m_lastStatusIsError;
	QString             m_lastStatus;
	// End of Code Modification - LOD Generator Cancel and Batch
};
// End of Code Modification - LOD Generator
