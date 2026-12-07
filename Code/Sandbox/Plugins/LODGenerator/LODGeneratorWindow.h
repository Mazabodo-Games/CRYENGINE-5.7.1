// Code Modification - LOD Generator: Define the complete Qt authoring shell and its non-destructive source/preview state.
#pragma once

#include <QtViewPane.h>
#include <CryCore/smartptr.h>

#include <QString>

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
struct IStatObj;

class CLODGeneratorWindow final : public CDockableWidget
{
	Q_OBJECT

public:
	explicit CLODGeneratorWindow(QWidget* pParent = nullptr);
	virtual ~CLODGeneratorWindow();

	virtual const char* GetPaneTitle() const override { return "LOD Generator"; }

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
};
// End of Code Modification - LOD Generator
