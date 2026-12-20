// Copyright 2026 Mazabodo. Custom addition to CRYENGINE 5.7.1, shared with the CRYENGINE community.
// Anyone interested is welcome to use and improve it.

// Code Modification - Texture Toolkit Window: Dockable editor with the Converter, Link and DDS to TIF tabs.
#pragma once

#include "ConvertPipeline.h"
#include "MaterialLinker.h"

#include <EditorFramework/Editor.h>

#include <QImage>
#include <QStringList>

class QCheckBox;
class QComboBox;
class CMaterial;
class QDoubleSpinBox;
class QHBoxLayout;
class QLabel;
class QLineEdit;
class QPlainTextEdit;
class QProgressBar;
class QPushButton;
class QTabWidget;
class QTimer;
class QTreeWidget;

namespace TextureToolkit
{
//! Owns the single job slot for one scope. The window and the Python commands share it so that a
//! nested event loop can never start a second job over a running one.
class CJobScope
{
public:
	CJobScope();
	~CJobScope();
	CJobScope(const CJobScope&) = delete;
	CJobScope& operator=(const CJobScope&) = delete;

	bool IsOwner() const { return m_owner; }

private:
	const bool m_owner;
};

//! The last conversion report, from the window or from Python, so that it can be exported afterwards.
void                  SetLastReport(const SConvertReport& report);
const SConvertReport& GetLastReport();
}

class CTextureToolkitWindow final : public CDockableEditor
{
	Q_OBJECT

public:
	explicit CTextureToolkitWindow(QWidget* pParent = nullptr);
	virtual ~CTextureToolkitWindow();

	virtual const char* GetEditorName() const override { return "Texture Toolkit"; }

	// Code Modification - Texture Toolkit Menu: Respect ed_HideHamburgerMenus; the pane menu only holds the default Toolbars and Help entries, so with classic UI it is hidden instead of shown as a hamburger button.
	virtual QMenu* GetPaneMenu() const override { return IsSandboxClassicUiEnabled() ? nullptr : CDockableEditor::GetPaneMenu(); }
	// End of Code Modification - Texture Toolkit Menu

	static CTextureToolkitWindow* GetInstance();

protected:
	virtual void closeEvent(QCloseEvent* pEvent) override;
	virtual bool CanQuit(std::vector<string>& unsavedChanges) override;
	virtual void dragEnterEvent(QDragEnterEvent* pEvent) override;
	virtual void dropEvent(QDropEvent* pEvent) override;

private:
	QWidget* BuildConvertTab();
	QWidget* BuildLinkTab();
	QWidget* BuildDdsTab();
	void     AddPathField(QHBoxLayout* pRow, QLineEdit*& pEdit, const QString& placeholder, bool browse);
	void     OnCancel();
	void     UseMaterial(CMaterial* pMaterial, const QString& error);
	void     UseCurrentMaterial();
	void     UseSelectionMaterial();

	void LoadSettings();
	void SaveSettings() const;
	void UpdateBusyState();
	void SetStatus(const QString& text, bool isError = false);
	void ExportTable(const QTreeWidget* pTree);

	TextureToolkit::SConvertOptions ReadConvertOptions() const;
	bool PlanSets(TextureToolkit::SConvertReport& report, const TextureToolkit::SConvertOptions& options);
	bool ConfirmConversion(const TextureToolkit::SConvertReport& report, const TextureToolkit::SConvertOptions& options);
	void ShowReport(const TextureToolkit::SConvertReport& report);
	void OnAnalyze();
	void OnConvert();
	void OnRestoreLast();
	void OnExportConvertCsv();
	void OnSetSelected();
	void LoadPreview(const QString& path);
	void RefreshPreview();

	void OnFindTextures();
	void OnApplyLinks();
	void OnPreviewLinks();
	int  ReadCheckedProposals();
	void ShowLinks();

	void AddDdsPaths(const QStringList& paths);
	void OnExportDds();

	QTabWidget*     m_pTabs = nullptr;
	QProgressBar*   m_pProgress = nullptr;
	QPushButton*    m_pCancel = nullptr;
	QPushButton*    m_pDdsCancel = nullptr;
	std::vector<QLabel*>  m_statusLabels;    //!< One per tab, all showing the same text.
	std::vector<QWidget*> m_lockedWhileBusy; //!< Inputs and actions of all tabs.
	QTimer*         m_pTimer = nullptr;

	QLineEdit*      m_pSourceFolder = nullptr;
	QLineEdit*      m_pDestinationFolder = nullptr;
	QComboBox*      m_pNaming = nullptr;
	QCheckBox*      m_pRecursive = nullptr;
	QCheckBox*      m_pMetalRough = nullptr;
	QCheckBox*      m_pLinearPhysical = nullptr;
	QDoubleSpinBox* m_pDielectric = nullptr;
	QCheckBox*      m_pOcclusion = nullptr;
	QCheckBox*      m_pOpacity = nullptr;
	QComboBox*      m_pGreenFlip = nullptr;
	QCheckBox*      m_pRoughnessSrgb = nullptr;
	QCheckBox*      m_pResize = nullptr;
	QDoubleSpinBox* m_pDefaultGloss = nullptr;
	QCheckBox*      m_pNormalAsDdn = nullptr;
	// Code Modification - Texture Toolkit Normal From Height
	QCheckBox*      m_pNormalFromHeight = nullptr;
	QDoubleSpinBox* m_pNormalFromHeightStrength = nullptr;
	// End of Code Modification - Texture Toolkit Normal From Height
	QComboBox*      m_pExisting = nullptr;
	QComboBox*      m_pSourcePolicy = nullptr;
	QCheckBox*      m_pTestCompiler = nullptr;
	QTreeWidget*    m_pSetTree = nullptr;
	QComboBox*      m_pPreviewFile = nullptr;
	QComboBox*      m_pPreviewChannel = nullptr;
	QLabel*         m_pPreview = nullptr;
	QLabel*         m_pPreviewInfo = nullptr;
	QPlainTextEdit* m_pConvertLog = nullptr;

	QLineEdit*      m_pMaterialPath = nullptr;
	QLineEdit*      m_pSearchFolder = nullptr;
	QDoubleSpinBox* m_pMinConfidence = nullptr;
	QCheckBox*      m_pNonStandard = nullptr;
	QCheckBox*      m_pAdjustMaterial = nullptr;
	QCheckBox*      m_pHeightFeature = nullptr;
	QTreeWidget*    m_pLinkTree = nullptr;
	QPushButton*    m_pApplyLinks = nullptr;
	QPushButton*    m_pPreviewLinks = nullptr;
	QPlainTextEdit* m_pLinkLog = nullptr;

	QLineEdit*      m_pDdsGamePath = nullptr;
	QLineEdit*      m_pDdsOutput = nullptr;
	QCheckBox*      m_pSplitChannels = nullptr;
	QCheckBox*      m_pDdsOverwrite = nullptr;
	QTreeWidget*    m_pDdsTree = nullptr;

	TextureToolkit::SConvertReport m_shownReport; //!< What the set table shows, used by the CSV export.
	TextureToolkit::SLinkResult    m_linkResult;
	TextureToolkit::SLinkOptions   m_linkOptions;  //!< The options the proposals were made with.
	QImage                         m_previewImage; //!< Reduced copy of the previewed file with its alpha.
	bool                           m_previewHasAlpha = false;
};
// End of Code Modification - Texture Toolkit Window
