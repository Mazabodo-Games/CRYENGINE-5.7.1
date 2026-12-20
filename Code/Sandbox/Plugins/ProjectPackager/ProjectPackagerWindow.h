// Copyright 2026 Mazabodo. Custom addition to CRYENGINE 5.7.1, shared with the CRYENGINE community.
// Anyone interested is welcome to use and improve it.
// ProjectPackager — Sandbox Qt Window
//
// Dockable Sandbox panel for independent project packaging stages.
// Settings are persisted via QSettings(IniFormat) to:
//   %AppData%\Crytek\CRYENGINE\ProjectPackager.ini
// (Qt resolves this automatically when Organisation="Crytek", App="CRYENGINE".)

#pragma once

#include "EditorFramework/Editor.h"
#include "PackagingWorker.h"

#include <QWidget>
#include <QList>
#include <QString>
#include <QStringList>
#include <QTimer>
#include <QThread>

class QLineEdit;
class QCheckBox;
class QComboBox;
class QListWidget;
class QPushButton;
class QProgressBar;
class QLabel;
class QPlainTextEdit;
class QTabWidget;

// -------------------------------------------------------------------------
// CProjectPackagerWindow
// CDockableEditor-derived main panel, registered via
//   REGISTER_VIEWPANE_FACTORY_AND_MENU in ProjectPackagerPlugin.cpp
// -------------------------------------------------------------------------
class CProjectPackagerWindow : public CDockableEditor
{
	Q_OBJECT

public:
	explicit CProjectPackagerWindow(QWidget* pParent = nullptr);
	virtual ~CProjectPackagerWindow();

	// CDockableEditor interface
	virtual const char* GetEditorName() const override { return "Project Packager"; }
	// Code Modification - UI Menu Bar: Honor the Sandbox classic-menu setting for this pane.
	QMenu* GetPaneMenu() const override;
	virtual IViewPaneClass::EDockingDirection GetDockingDirection() const override
	{
		return IViewPaneClass::DOCK_FLOAT;
	}

private slots:
	// UI actions
	void OnBrowseProjectFolder();
	void OnBrowseEngineFolder();
	void OnRefreshLevels();
	void OnRunClicked();
	void OnCancelClicked();

	// Worker signals
	void OnWorkerLog(const QString& msg);
	void OnWorkerProgress(int percent, const QString& status);
	void OnWorkerFinished(bool success);

	// Live key.h monitor
	void OnKeyMonitorTick();

	// Auto-save on any control change
	void OnSettingChanged();

private:
	// ---- UI setup ----
	void BuildUI();
	void ApplyLogStyle();
	// Code Modification - Project Packager: Reflect checklist state in the tab bar.
	void UpdateSelectionCounts();
	QTabWidget* m_settingsTabs = nullptr;
	// End of Code Modification - Project Packager

	// ---- Settings ----
	void SaveSettings();
	void LoadSettings();

	// ---- Levels list ----
	void PopulateLevelsList();
	QString GetGameFolderName(const QString& projDir) const;

	// ---- Encryption key detection ----
	void CheckEncryptionKey();

	// ---- Logging ----
	void Log(const QString& msg);

	// ---- Worker / thread lifecycle ----
	void StartWorker(const SPackagingParams& params);
	void SetUIRunning(bool running);

	// ---- UI lock (prevents SaveSettings during LoadSettings) ----
	bool m_updatingUI = false;

	// ---- Last key.h state (-1=unknown, 0=missing, 1=found) ----
	int m_lastKeyStatus = -1;

	// ---- Widgets ----
	QLineEdit*     m_projectPath  = nullptr;
	QLineEdit*     m_enginePath   = nullptr;

	QCheckBox*     m_chkClean        = nullptr;
	QCheckBox*     m_chkPrepare      = nullptr;
	QCheckBox*     m_chkPack         = nullptr;
	QCheckBox*     m_chkEncrypt      = nullptr;
	QCheckBox*     m_chkBuild        = nullptr;

	QComboBox*     m_cmbTexReduce = nullptr;
	// Code Modification - Project Packager Binary Configuration: Keep the chosen Profile or
	// Release output explicit so packaging copies binaries from the configuration it actually built.
	QComboBox*     m_cmbBinaryConfiguration = nullptr;
	// End of Code Modification - Project Packager Binary Configuration

	// Code Modification - Project Packager Compression: Keep each row associated with its runtime flag.
	struct SCompressionOption
	{
		QCheckBox* checkBox;
		bool SPackagingParams::*flag;
	};
	QList<SCompressionOption> m_compressionOptions;
	// End of Code Modification - Project Packager Compression

	// Detected levels (checkable)
	QListWidget*   m_lstLevels    = nullptr;
	QPushButton*   m_btnRefresh   = nullptr;

	QPushButton*   m_btnRun       = nullptr;
	QPushButton*   m_btnCancel    = nullptr;

	QLabel*        m_lblStatus    = nullptr;
	QProgressBar*  m_progressBar  = nullptr;

	QPlainTextEdit* m_logConsole  = nullptr;

	// ---- Background worker ----
	QThread*           m_workerThread = nullptr;
	CPackagingWorker*  m_worker       = nullptr;

	// ---- key.h live monitor ----
	QTimer* m_keyMonitor = nullptr;
};
