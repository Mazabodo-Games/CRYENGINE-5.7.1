// Copyright 2026 Mazabodo. Custom addition to CRYENGINE 5.7.1, shared with the CRYENGINE community.
// Anyone interested is welcome to use and improve it.
#include "StdAfx.h"
#include "GlobalShaderCacheBuilderWindow.h"

#include "AssetSystem/AssetManager.h"
#include "AssetSystem/Asset.h"
#include "AssetSystem/AssetType.h"
#include "AssetSystem/Browser/AssetBrowserDialog.h"
#include "QtUtil.h"
#include "CryEdit.h"
#include "CryEditDoc.h"
#include "Material/MaterialManager.h"
#include "Objects/ObjectManager.h"
#include "PathUtils.h"
#include "RenderViewport.h"
#include "ViewManager.h"
#include "Viewport.h"

#include <CryEntitySystem/IEntitySystem.h>
#include <CryString/CryPath.h>
#include <CrySystem/CryVersion.h>
#include <CrySystem/File/ICryPak.h>
#include <CrySystem/IConsole.h>
#include <CrySystem/IProjectManager.h>

#include <QBoxLayout>
#include <QCheckBox>
#include <QComboBox>
#include <QCryptographicHash>
#include <QDateTime>
#include <QDesktopServices>
#include <QDir>
#include <QDirIterator>
#include <QFile>
#include <QFileDialog>
#include <QFileInfo>
#include <QGroupBox>
#include <QGridLayout>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QMessageBox>
#include <QPlainTextEdit>
#include <QProgressBar>
#include <QPushButton>
#include <QRegularExpression>
#include <QScopedValueRollback>
#include <QSettings>
#include <QSpinBox>
#include <QStyle>
#include <QSaveFile>
#include <QScrollArea>
#include <QTextStream>
#include <QThread>
#include <QTimer>
#include <QUrl>

// Code Modification - Global Shader Cache Builder UI Contract: This class owns the
// editor-thread coverage state machine only. It renders selected assets and levels through
// real engine views, records the resulting shader permutations, persists incremental
// signatures, restores every temporary CVar/camera/level change, and then hands immutable
// paths and policy flags to the worker thread. File promotion and cache validation never
// run from the UI callbacks, while entity spawning and viewport rendering never run from
// the worker. Cancellation converges through the same restoration path as failure.
// End of Code Modification - Global Shader Cache Builder UI Contract

namespace
{
constexpr const char* kSettingsOrganization = "Crytek";
constexpr const char* kSettingsApplication = "CRYENGINE";
constexpr const char* kSettingsGroup = "GlobalShaderCacheBuilder";
constexpr const char* kCoverageStateVersion = "coverage-v4-adaptive-perspective-batches";
constexpr int kLevelCoverageViewCount = 8;
constexpr int kLevelCoverageFramesPerView = 2;

// Code Modification - Shader Cache Builder Defaults: Classify folder components, keeping names such as Temple eligible.
bool IsTemporaryLevel(const QString& relativePath)
{
	static const QRegularExpression temporaryFolder(
		QStringLiteral("(?:^|[^\\p{L}\\p{N}])(?:temp(?:orary|or[aá]ri[oa])?|tmp|tests?)(?:maps|levels)?[0-9]*(?=$|[^\\p{L}\\p{N}])"),
		QRegularExpression::CaseInsensitiveOption);
	const auto folders = QDir::fromNativeSeparators(relativePath).section('/', 0, -2).split('/');
	for (const QString& folder : folders)
	{
		if (temporaryFolder.match(folder).hasMatch())
			return true;
	}
	return false;
}

QString ProjectLevelSelectionKey(const QString& projectFile)
{
	const QByteArray path = QDir::cleanPath(QDir::fromNativeSeparators(projectFile)).toCaseFolded().toUtf8();
	return QStringLiteral("ProjectLevels/") + QString::fromLatin1(QCryptographicHash::hash(path, QCryptographicHash::Sha1).toHex());
}
// End of Code Modification - Shader Cache Builder Defaults

// Code Modification - Shader Cache Builder: Editor documents can store an asset-folder-relative path while the level picker enumerates absolute paths.
QString OpenLevelPath()
{
	const auto* document = GetIEditor()->GetDocument();
	if (!document || document->GetPathName().empty())
		return {};

	const auto* project = gEnv->pSystem->GetIProjectManager();
	const QDir root(QString::fromUtf8(project->GetCurrentProjectDirectoryAbsolute()));
	return QDir::cleanPath(root.absoluteFilePath(QString::fromUtf8(document->GetPathName().c_str())));
}
// End of Code Modification - Shader Cache Builder

struct SStageCoverageDefinition
{
	int renderPass;
	bool fog;
	bool underwater;
	float distance;
	float yawDegrees;
	int frameCount;
	const char* name;
};

// Code Modification - Full Project Shader Cook: Every batch remains visible in the real Perspective viewport while the
// 3DEngine executes each material-bearing scene path. Multiple stabilization frames are reserved only for streaming-heavy
// main, far-LOD, and underwater views so the cook remains bounded.
const SStageCoverageDefinition kCoverageDefinitions[] =
{
	{ 0, false, false, 15.0f,   0.0f, 2, "Main / GBuffer / depth / shadows" },
	{ 0, true,  false, 15.0f,  45.0f, 1, "Fogged main camera" },
	{ 1, false, false, 15.0f,  90.0f, 1, "Forward-minimal scene" },
	{ 2, true,  false, 15.0f, 135.0f, 1, "Secondary viewport" },
	{ 3, true,  false, 15.0f, 180.0f, 1, "Planar reflection" },
	{ 4, true,  false, 15.0f, 225.0f, 1, "Water-volume planar reflection" },
	{ 0, false, false, 45.0f, 270.0f, 2, "Far LOD / tessellation distance" },
	{ 0, true,  true,  15.0f, 315.0f, 2, "Underwater / after-water camera" }
};
// End of Code Modification - Full Project Shader Cook

bool IsCharacterCoverageType(const QString& typeName)
{
	return typeName.compare("SkinnedMesh", Qt::CaseInsensitive) == 0
		|| typeName.compare("Skeleton", Qt::CaseInsensitive) == 0
		|| typeName.compare("Character", Qt::CaseInsensitive) == 0
		|| typeName.compare("AnimatedMesh", Qt::CaseInsensitive) == 0;
}

bool IsSupportedCoverageType(const char* typeName)
{
	static const char* supportedTypes[] =
	{
		"Mesh",
		"Material",
		"SkinnedMesh",
		"Skeleton",
		"Character",
		"AnimatedMesh",
		"Particles"
	};

	for (const char* supportedType : supportedTypes)
	{
		if (stricmp(typeName, supportedType) == 0)
			return true;
	}
	return false;
}
}

CGlobalShaderCacheBuilderWindow::CGlobalShaderCacheBuilderWindow(QWidget* pParent)
	: CDockableEditor(pParent)
{
	BuildUI();
	RefreshPaths();
	LoadSettings();
	m_coverageCancelToken = std::make_shared<std::atomic_bool>(false);
	m_idleStatusTimer = new QTimer(this);
	m_idleStatusTimer->setInterval(1000);
	connect(m_idleStatusTimer, &QTimer::timeout, this, &CGlobalShaderCacheBuilderWindow::RefreshIdleStatus);
	m_idleStatusTimer->start();
}

CGlobalShaderCacheBuilderWindow::~CGlobalShaderCacheBuilderWindow()
{
	DestroyCoverageBatch();
	RestoreRuntimeSettings();
	if (m_coverageCancelToken)
		m_coverageCancelToken->store(true);
	if (m_worker)
		m_worker->RequestCancel();
	if (m_workerThread && m_workerThread->isRunning())
	{
		m_workerThread->quit();
		m_workerThread->wait(5000);
	}
}

// Code Modification - Shader Cache Builder Menu: The docking framework hides the hamburger when classic menus are enabled.
QMenu* CGlobalShaderCacheBuilderWindow::GetPaneMenu() const
{
	return IsSandboxClassicUiEnabled() ? nullptr : CDockableEditor::GetPaneMenu();
}
// End of Code Modification - Shader Cache Builder Menu

void CGlobalShaderCacheBuilderWindow::BuildUI()
{
	QWidget* root = new QWidget(this);
	QVBoxLayout* layout = new QVBoxLayout(root);
	layout->setContentsMargins(8, 8, 8, 8);
	layout->setSpacing(7);

	// Code Modification - Shader Cache Builder Layout: Keep paths and run controls visible as discovery options scroll.
	QGroupBox* paths = new QGroupBox("Paths", root);
	QGridLayout* pathsLayout = new QGridLayout(paths);
	pathsLayout->setColumnStretch(1, 1);
	pathsLayout->addWidget(new QLabel("Project:", paths), 0, 0);
	m_projectPath = new QLineEdit(paths);
	m_projectPath->setReadOnly(true);
	pathsLayout->addWidget(m_projectPath, 0, 1, 1, 2);
	pathsLayout->addWidget(new QLabel("Engine:", paths), 1, 0);
	m_enginePath = new QLineEdit(paths);
	m_enginePath->setReadOnly(true);
	pathsLayout->addWidget(m_enginePath, 1, 1, 1, 2);
	layout->addWidget(paths);

	auto* discoveryScroll = new QScrollArea(root);
	discoveryScroll->setWidgetResizable(true);
	discoveryScroll->setFrameShape(QFrame::NoFrame);
	discoveryScroll->setMinimumHeight(104);
	QGroupBox* discovery = new QGroupBox("Permutation Discovery");
	discoveryScroll->setWidget(discovery);
	QGridLayout* discoveryLayout = new QGridLayout(discovery);
	discoveryLayout->setColumnStretch(1, 1);
	discoveryLayout->setRowStretch(8, 1);
	m_includeAssetSweep = new QCheckBox("Discover project assets", discovery);
	m_includeAssetSweep->setToolTip(
		"Render assets in temporary Perspective batches to capture shader permutations. "
		"Temporary entities are removed after each batch. The level is not saved.");
	m_includeAssetSweep->setChecked(true);
	discoveryLayout->addWidget(m_includeAssetSweep, 0, 0, 1, 3);
	discoveryLayout->addWidget(new QLabel("Asset scope:", discovery), 1, 0);
	m_scopeMode = new QComboBox(discovery);
	m_scopeMode->addItem("Entire project asset database", 0);
	m_scopeMode->addItem("Selected asset folder", 1);
	m_scopeMode->addItem("Selected assets", 2);
	m_scopeMode->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
	discoveryLayout->addWidget(m_scopeMode, 1, 1);
	m_scopeFolder = new QLineEdit(discovery);
	m_scopeFolder->setPlaceholderText("Relative folder inside the project asset root");
	discoveryLayout->addWidget(m_scopeFolder, 2, 1);
	m_browseScope = new QPushButton("Browse...", discovery);
	discoveryLayout->addWidget(m_browseScope, 2, 2);
	m_chooseAssets = new QPushButton("Choose Assets...", discovery);
	m_chooseAssets->setVisible(false);
	discoveryLayout->addWidget(m_chooseAssets, 2, 2);

	discoveryLayout->addWidget(new QLabel("Assets per batch:", discovery), 3, 0);
	m_batchSize = new QSpinBox(discovery);
	m_batchSize->setRange(1, 32);
	m_batchSize->setValue(m_batchSize->maximum());
	m_batchSize->setToolTip("Larger batches reduce viewport frames but increase streaming and memory pressure.");
	discoveryLayout->addWidget(m_batchSize, 3, 1);

	discoveryLayout->addWidget(new QLabel("Quality profiles:", discovery), 4, 0);
	QHBoxLayout* profileLayout = new QHBoxLayout();
	m_profileCurrent = new QCheckBox("Current", discovery);
	m_profileCurrent->setChecked(true);
	m_profileHigh = new QCheckBox("High", discovery);
	m_profileHigh->setToolTip("sys_spec_full 3");
	m_profileHigh->setChecked(true);
	m_profileVeryHigh = new QCheckBox("Very High", discovery);
	m_profileVeryHigh->setToolTip("sys_spec_full 4");
	m_profileVeryHigh->setChecked(true);
	profileLayout->addWidget(m_profileCurrent);
	profileLayout->addWidget(m_profileHigh);
	profileLayout->addWidget(m_profileVeryHigh);
	profileLayout->addStretch(1);
	// Code Modification - Shader Cache Builder Render Targets: Offer the second renderer's cache from the same captured permutation list.
	profileLayout->addSpacing(24);
	m_alsoOtherTarget = new QCheckBox(QString("Also build %1 cache").arg(OtherRenderTarget() == "D3D12" ? "DX12" : "DX11"), discovery);
	m_alsoOtherTarget->setToolTip(
		"The active renderer's cache is always built from live discovery. When checked, the other renderer's cache is "
		"compiled afterwards from the same permutation list with ShaderCacheGen and is verified with compilation disabled. "
		"Missing permutations make that build fail instead of shipping an incomplete cache.");
	m_alsoOtherTarget->setChecked(true);
	profileLayout->addWidget(m_alsoOtherTarget);
	// End of Code Modification - Shader Cache Builder Render Targets
	discoveryLayout->addLayout(profileLayout, 4, 1, 1, 2);

	m_includeLevels = new QCheckBox("Include additional levels", discovery);
	m_includeLevels->setToolTip("Discover permutations from the checked levels after processing the asset batches.");
	m_includeLevels->setChecked(false);
	discoveryLayout->addWidget(m_includeLevels, 5, 0, 1, 3);
	auto* levelsLabel = new QLabel("Additional levels:", discovery);
	discoveryLayout->addWidget(levelsLabel, 6, 0, Qt::AlignTop);
	m_levelList = new QListWidget(discovery);
	m_levelList->setMinimumHeight(72);
	m_levelList->setMaximumHeight(118);
	m_levelList->setTextElideMode(Qt::ElideNone);
	m_levelList->setToolTip("Check every additional level that should run after project-asset coverage. The currently open level is already included automatically.");
	discoveryLayout->addWidget(m_levelList, 6, 1, 1, 2);
	QHBoxLayout* levelButtons = new QHBoxLayout();
	m_selectAllLevels = new QPushButton("Select Regular Levels", discovery);
	m_selectAllLevels->setToolTip("Select all levels outside temporary and test folders. Those levels can be checked manually.");
	m_clearLevels = new QPushButton("Clear", discovery);
	m_chooseLevels = new QPushButton("Refresh List", discovery);
	levelButtons->addWidget(m_selectAllLevels);
	levelButtons->addWidget(m_clearLevels);
	levelButtons->addWidget(m_chooseLevels);
	levelButtons->addStretch(1);
	discoveryLayout->addLayout(levelButtons, 7, 1, 1, 2);

	const auto setLevelsVisible = [this, levelsLabel](bool visible)
	{
		levelsLabel->setVisible(visible);
		m_levelList->setVisible(visible);
		m_selectAllLevels->setVisible(visible);
		m_clearLevels->setVisible(visible);
		m_chooseLevels->setVisible(visible);
	};
	connect(m_includeLevels, &QCheckBox::toggled, this, setLevelsVisible);
	setLevelsVisible(false);
	layout->addWidget(discoveryScroll, 2);

	QGroupBox* status = new QGroupBox("Status", root);
	QGridLayout* statusLayout = new QGridLayout(status);
	statusLayout->addWidget(new QLabel("Assets:", status), 0, 0);
	m_assetCount = new QLabel("0", status);
	statusLayout->addWidget(m_assetCount, 0, 1);
	statusLayout->addWidget(new QLabel("Shader-list entries:", status), 0, 2);
	m_shaderCount = new QLabel("0", status);
	statusLayout->addWidget(m_shaderCount, 0, 3);
	m_currentOperation = new QLabel("Idle", status);
	m_currentOperation->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
	statusLayout->addWidget(m_currentOperation, 1, 0, 1, 4);
	m_progress = new QProgressBar(status);
	m_progress->setRange(0, 100);
	statusLayout->addWidget(m_progress, 2, 0, 1, 4);
	layout->addWidget(status);

	QHBoxLayout* primaryButtons = new QHBoxLayout();
	m_build = new QPushButton("Build Global Cache", root);
	m_build->setToolTip("Compile the discovered permutations for the active renderer (and optionally the other one), validate the result and promote the global cache.");
	QFont buildFont = m_build->font();
	buildFont.setBold(true);
	m_build->setFont(buildFont);
	m_verify = new QPushButton("Verify Release Cache", root);
	m_verify->setToolTip("Check the installed cache with shader compilation disabled.");
	m_cancel = new QPushButton("Cancel", root);
	m_cancel->setEnabled(false);
	primaryButtons->addWidget(m_build, 2);
	primaryButtons->addWidget(m_verify, 1);
	primaryButtons->addWidget(m_cancel);
	layout->addLayout(primaryButtons);

	QHBoxLayout* utilityButtons = new QHBoxLayout();
	m_clearTemporary = new QPushButton("Clear Temporary Build Data", root);
	m_openReport = new QPushButton("Open Last Report", root);
	m_openReport->setEnabled(false);
	utilityButtons->addWidget(m_clearTemporary);
	utilityButtons->addWidget(m_openReport);
	utilityButtons->addStretch(1);
	layout->addLayout(utilityButtons);

	m_log = new QPlainTextEdit(root);
	m_log->setReadOnly(true);
	m_log->setMaximumBlockCount(10000);
	m_log->setMinimumHeight(76);
	layout->addWidget(m_log, 1);
	// End of Code Modification - Shader Cache Builder Layout

	// Code Modification - Shader Cache Builder Labels: The Sandbox stylesheet reports a stock button width even for longer text.
	for (auto* button : root->findChildren<QPushButton*>())
	{
		button->ensurePolished();
		const int labelWidth = button->fontMetrics().horizontalAdvance(button->text());
		button->setMinimumWidth(qMax(button->sizeHint().width(), labelWidth + 24));
	}
	for (auto* checkBox : root->findChildren<QCheckBox*>())
	{
		checkBox->ensurePolished();
		const int labelWidth = checkBox->fontMetrics().horizontalAdvance(checkBox->text());
		const int indicatorWidth = checkBox->style()->pixelMetric(QStyle::PM_IndicatorWidth, nullptr, checkBox);
		const int labelSpacing = checkBox->style()->pixelMetric(QStyle::PM_CheckBoxLabelSpacing, nullptr, checkBox);
		checkBox->setMinimumWidth(qMax(checkBox->sizeHint().width(), labelWidth + indicatorWidth + labelSpacing + 12));
	}
	// End of Code Modification - Shader Cache Builder Labels

	SetContent(root);
	// Code Modification - Shader Cache Builder Layout: Floating frames also derive their resize bounds from the Qt widget.
	setMinimumSize(GetMinSize());

	connect(m_browseScope, &QPushButton::clicked, this, &CGlobalShaderCacheBuilderWindow::OnBrowseScopeFolder);
	connect(m_chooseAssets, &QPushButton::clicked, this, &CGlobalShaderCacheBuilderWindow::OnChooseAssets);
	connect(m_chooseLevels, &QPushButton::clicked, this, &CGlobalShaderCacheBuilderWindow::OnChooseLevels);
	connect(m_selectAllLevels, &QPushButton::clicked, [this]() { SetAllAdditionalLevelsChecked(true); });
	connect(m_clearLevels, &QPushButton::clicked, [this]() { SetAllAdditionalLevelsChecked(false); });
	connect(m_levelList, &QListWidget::itemChanged, [this](QListWidgetItem*)
	{
		if (m_updatingLevelList)
			return;
		SyncSelectedLevelsFromList();
		SaveSettings();
	});
	connect(m_build, &QPushButton::clicked, this, &CGlobalShaderCacheBuilderWindow::OnBuildClicked);
	connect(m_verify, &QPushButton::clicked, this, &CGlobalShaderCacheBuilderWindow::OnVerifyClicked);
	connect(m_cancel, &QPushButton::clicked, this, &CGlobalShaderCacheBuilderWindow::OnCancelClicked);
	connect(m_clearTemporary, &QPushButton::clicked, this, &CGlobalShaderCacheBuilderWindow::OnClearTemporaryClicked);
	connect(m_openReport, &QPushButton::clicked, this, &CGlobalShaderCacheBuilderWindow::OnOpenReportClicked);
	connect(m_scopeMode, static_cast<void(QComboBox::*)(int)>(&QComboBox::currentIndexChanged), [this](int index)
	{
		const int scope = m_scopeMode->itemData(index).toInt();
		const bool folderMode = scope == 1;
		const bool assetMode = scope == 2;
		m_scopeFolder->setEnabled(folderMode);
		m_browseScope->setEnabled(folderMode);
		m_browseScope->setVisible(!assetMode);
		m_chooseAssets->setVisible(assetMode);
		m_scopeFolder->setPlaceholderText(assetMode
			? QString("%1 assets selected").arg(m_selectedAssetMetadata.size())
			: "Relative folder inside the project asset root");
		SaveSettings();
	});
	connect(m_scopeFolder, &QLineEdit::textChanged, [this]() { SaveSettings(); });
	connect(m_includeAssetSweep, &QCheckBox::stateChanged, [this](int)
	{
		const bool enabled = m_includeAssetSweep->isChecked();
		m_scopeMode->setEnabled(enabled);
		const int scope = m_scopeMode->currentData().toInt();
		m_scopeFolder->setEnabled(enabled && scope == 1);
		m_browseScope->setEnabled(enabled && scope == 1);
		m_chooseAssets->setEnabled(enabled && scope == 2);
		SaveSettings();
	});
	connect(m_alsoOtherTarget, &QCheckBox::stateChanged, [this]() { SaveSettings(); });
	connect(m_profileCurrent, &QCheckBox::stateChanged, [this]() { SaveSettings(); });
	connect(m_profileHigh, &QCheckBox::stateChanged, [this]() { SaveSettings(); });
	connect(m_profileVeryHigh, &QCheckBox::stateChanged, [this]() { SaveSettings(); });
	connect(m_batchSize, static_cast<void(QSpinBox::*)(int)>(&QSpinBox::valueChanged), [this](int) { SaveSettings(); });
	connect(m_includeLevels, &QCheckBox::stateChanged, [this](int)
	{
		const bool enabled = m_includeLevels->isChecked();
		m_levelList->setEnabled(enabled);
		m_chooseLevels->setEnabled(enabled);
		m_selectAllLevels->setEnabled(enabled);
		m_clearLevels->setEnabled(enabled);
		SaveSettings();
	});
	SetRunning(false);
}

void CGlobalShaderCacheBuilderWindow::RefreshPaths()
{
	if (!gEnv || !gEnv->pSystem || !gEnv->pSystem->GetIProjectManager())
		return;

	const auto* projectManager = gEnv->pSystem->GetIProjectManager();
	m_projectPath->setText(QDir::toNativeSeparators(QString::fromLocal8Bit(projectManager->GetProjectFilePath())));
	m_enginePath->setText(QDir::toNativeSeparators(QString::fromLocal8Bit(PathUtil::GetEnginePath().c_str())));
	m_shaderCount->setText(QString::number(CountShaderListLines()));
}

QString CGlobalShaderCacheBuilderWindow::GetUserRoot() const
{
	// Code Modification - Shader Cache Builder: The renderer writes into the active CryPak alias, including per-instance and custom roots.
	const char* userPath = gEnv && gEnv->pCryPak ? gEnv->pCryPak->GetAlias("%USER%") : nullptr;
	return userPath && *userPath ? QDir::cleanPath(QString::fromUtf8(userPath)) : QString();
}

void CGlobalShaderCacheBuilderWindow::RefreshIdleStatus()
{
	if (!m_running)
		m_shaderCount->setText(QString::number(CountShaderListLines()));
}

QString CGlobalShaderCacheBuilderWindow::GetScopeFolder() const
{
	return m_scopeMode->currentData().toInt() == 1 ? QDir::fromNativeSeparators(m_scopeFolder->text()).trimmed() : QString();
}

int CGlobalShaderCacheBuilderWindow::CountShaderListLines() const
{
	QFile file(QDir::cleanPath(GetUserRoot() + "/shaders/shaderlist.txt"));
	if (!file.open(QIODevice::ReadOnly | QIODevice::Text))
		return 0;

	int count = 0;
	while (!file.atEnd())
	{
		const QByteArray line = file.readLine().trimmed();
		if (!line.isEmpty() && !line.startsWith("//"))
			++count;
	}
	return count;
}

bool CGlobalShaderCacheBuilderWindow::ValidateConfiguration(QString& error, bool verifyRelease) const
{
	if (!gEnv || !gEnv->pSystem || !gEnv->pSystem->GetIProjectManager())
	{
		error = "No active CRYENGINE project is available.";
		return false;
	}
	// Code Modification - Shader Cache Builder: Permutations are captured by the active renderer, which must be DX11 or DX12.
	if (!gEnv->pRenderer
	    || (gEnv->pRenderer->GetRenderType() != ERenderType::Direct3D11 && gEnv->pRenderer->GetRenderType() != ERenderType::Direct3D12)
	    || GetUserRoot().isEmpty())
	{
		error = "Open the project in the DX11 or DX12 Sandbox with an active user folder.";
		return false;
	}
	// End of Code Modification - Shader Cache Builder
	if (!QFileInfo::exists(QDir::cleanPath(m_enginePath->text() + "/bin/win_x64/ShaderCacheGen.exe")))
	{
		error = "ShaderCacheGen.exe is missing from bin/win_x64.";
		return false;
	}
	// Code Modification - Shader Cache Builder: The offline verifier uses the installed cache's shader list.
	if (verifyRelease)
		return true;
	if (!m_profileCurrent->isChecked() && !m_profileHigh->isChecked() && !m_profileVeryHigh->isChecked())
	{
		error = "Select at least one quality profile.";
		return false;
	}
	if (!m_includeAssetSweep->isChecked() && !m_includeLevels->isChecked())
	{
		error = "Enable the Perspective asset stage, additional level coverage, or both.";
		return false;
	}
	if (m_includeAssetSweep->isChecked()
	    && m_scopeMode->currentData().toInt() == 1
	    && m_scopeFolder->text().trimmed().isEmpty())
	{
		error = "Select an asset folder or use the entire project scope.";
		return false;
	}
	if (m_includeAssetSweep->isChecked()
	    && m_scopeMode->currentData().toInt() == 2
	    && m_selectedAssetMetadata.isEmpty())
	{
		error = "Choose one or more shader-bearing assets for the selected-assets scope.";
		return false;
	}
	CCryEditDoc* currentDocument = GetIEditor()->GetDocument();
	const bool hasOpenLevel = currentDocument && !currentDocument->GetPathName().empty();
	if (!hasOpenLevel)
	{
		error = "Open a saved level as the temporary Perspective cook host. The tool will not modify or save it.";
		return false;
	}
	if (CViewport* viewport = GetIEditor()->GetViewManager()->GetGameViewport())
	{
		if (viewport->IsRenderViewport() && static_cast<CRenderViewport*>(viewport)->IsSequenceCamera())
		{
			error = "Switch the Perspective viewport out of its sequence camera before cooking. The tool will not detach a live sequence delegate.";
			return false;
		}
	}
	// Code Modification - Shader Cache Builder Defaults: Projects with no eligible additional levels can still run asset discovery.
	if (!m_includeAssetSweep->isChecked() && m_includeLevels->isChecked() && m_selectedLevelFiles.isEmpty())
	{
		error = "Choose one or more additional levels, or disable additional level coverage.";
		return false;
	}
	// Code Modification - Full Project Shader Cook: Runtime batches are safe over an unsaved host, but loading another
	// level would discard editor state and therefore still requires an explicitly saved document.
	if (m_includeLevels->isChecked() && !m_selectedLevelFiles.isEmpty() && currentDocument->HasUnsavedLevelChanges())
	{
		error = "The current level has unsaved changes. Save or discard them before loading additional coverage levels.";
		return false;
	}
	// End of Code Modification - Full Project Shader Cook
	if (!gEnv->pConsole->GetCVar("r_ShaderCacheBuilderCapture"))
	{
		error = "The renderer does not expose r_ShaderCacheBuilderCapture. Rebuild the active renderer before using this tool.";
		return false;
	}
	if (!gEnv->pConsole->GetCVar("r_ShaderCacheBuilderRenderPass"))
	{
		error = "The renderer does not expose r_ShaderCacheBuilderRenderPass. Rebuild the active renderer before using this tool.";
		return false;
	}
	return true;
}

void CGlobalShaderCacheBuilderWindow::OnBrowseScopeFolder()
{
	const QString assetRoot = QString::fromLocal8Bit(PathUtil::GetGameProjectAssetsPath().c_str());
	const QString selected = QFileDialog::getExistingDirectory(this, "Select Asset Folder", assetRoot);
	if (selected.isEmpty())
		return;

	QDir root(assetRoot);
	const QString relative = QDir::fromNativeSeparators(root.relativeFilePath(selected));
	if (relative.startsWith("../"))
	{
		QMessageBox::warning(this, "Shader Cache Builder", "The selected folder must be inside the active project's asset root.");
		return;
	}
	m_scopeFolder->setText(relative == "." ? QString() : relative);
}

void CGlobalShaderCacheBuilderWindow::OnChooseAssets()
{
	const std::vector<string> supportedTypes =
	{
		"Mesh",
		"Material",
		"SkinnedMesh",
		"Skeleton",
		"Character",
		"AnimatedMesh",
		"Particles"
	};
	const std::vector<CAsset*> assets = CAssetBrowserDialog::OpenMultipleAssetsForTypes(supportedTypes);
	if (assets.empty())
		return;

	m_selectedAssetMetadata.clear();
	for (const CAsset* asset : assets)
	{
		if (asset)
			m_selectedAssetMetadata.push_back(QString::fromLocal8Bit(asset->GetMetadataFile()));
	}
	m_scopeFolder->setPlaceholderText(QString("%1 assets selected").arg(m_selectedAssetMetadata.size()));
	Log(QString("Selected %1 shader-bearing assets.").arg(m_selectedAssetMetadata.size()));
	SaveSettings();
}

void CGlobalShaderCacheBuilderWindow::OnChooseLevels()
{
	PopulateLevelList();
	SaveSettings();
}

void CGlobalShaderCacheBuilderWindow::PopulateLevelList(bool selectDefaults)
{
	const QString assetRoot = QString::fromUtf8(PathUtil::GetGameProjectAssetsPath().c_str());
	const QString cleanAssetRoot = QDir::cleanPath(QDir::fromNativeSeparators(assetRoot));
	const QString currentLevel = OpenLevelPath();

	QSet<QString> selectedPaths;
	for (const QString& selectedLevel : m_selectedLevelFiles)
		selectedPaths.insert(QDir::cleanPath(QDir::fromNativeSeparators(selectedLevel)).toLower());

	m_updatingLevelList = true;
	m_levelList->clear();
	QStringList levelFiles;
	QDirIterator iterator(cleanAssetRoot, QStringList() << "*.level", QDir::Files, QDirIterator::Subdirectories);
	while (iterator.hasNext())
		levelFiles.push_back(QDir::cleanPath(QDir::fromNativeSeparators(iterator.next())));
	levelFiles.sort(Qt::CaseInsensitive);

	for (const QString& path : levelFiles)
	{
		if (!currentLevel.isEmpty() && path.compare(currentLevel, Qt::CaseInsensitive) == 0)
			continue;

		const QString relativePath = QDir(cleanAssetRoot).relativeFilePath(path);
		QListWidgetItem* item = new QListWidgetItem(QDir::toNativeSeparators(relativePath), m_levelList);
		item->setData(Qt::UserRole, path);
		item->setFlags(item->flags() | Qt::ItemIsUserCheckable);
		// Code Modification - Shader Cache Builder Defaults: Temporary levels remain available for manual selection.
		const bool selected = selectDefaults ? !IsTemporaryLevel(relativePath) : selectedPaths.contains(path.toLower());
		item->setCheckState(selected ? Qt::Checked : Qt::Unchecked);
	}
	m_updatingLevelList = false;
	SyncSelectedLevelsFromList();
}

void CGlobalShaderCacheBuilderWindow::SyncSelectedLevelsFromList()
{
	m_selectedLevelFiles.clear();
	for (int index = 0; index < m_levelList->count(); ++index)
	{
		QListWidgetItem* item = m_levelList->item(index);
		if (item && item->checkState() == Qt::Checked)
			m_selectedLevelFiles.push_back(item->data(Qt::UserRole).toString());
	}
}

void CGlobalShaderCacheBuilderWindow::SetAllAdditionalLevelsChecked(bool checked)
{
	m_updatingLevelList = true;
	for (int index = 0; index < m_levelList->count(); ++index)
	{
		// Code Modification - Shader Cache Builder Defaults: The bulk action uses the same preset as first open.
		auto* item = m_levelList->item(index);
		item->setCheckState(checked && !IsTemporaryLevel(item->text()) ? Qt::Checked : Qt::Unchecked);
	}
	m_updatingLevelList = false;
	SyncSelectedLevelsFromList();
	SaveSettings();
}

void CGlobalShaderCacheBuilderWindow::OnBuildClicked()
{
	QString error;
	if (!ValidateConfiguration(error))
	{
		QMessageBox::warning(this, "Shader Cache Builder", error);
		return;
	}

	SaveSettings();
	m_log->clear();
	m_cancelRequested = false;
	BuildTargetQueue();
	SetRunning(true);
	StartCoverage();
}

void CGlobalShaderCacheBuilderWindow::StartCoverage()
{
	CAssetManager* assetManager = GetIEditor()->GetAssetManager();
	if (m_includeAssetSweep->isChecked() && !assetManager)
	{
		FinishCoverage(false);
		return;
	}

	m_coverageAssets = m_includeAssetSweep->isChecked() ? CollectCoverageAssets() : std::vector<CAssetPtr>();
	m_assetCount->setText(QString::number(m_coverageAssets.size()));
	if (m_includeAssetSweep->isChecked() && m_coverageAssets.empty())
	{
		Log("ERROR: No renderable shader-bearing assets were found in the selected scope.");
		FinishCoverage(false);
		return;
	}

	m_originalLevelFile = OpenLevelPath();
	m_levelCoverageFiles.clear();
	if (!m_originalLevelFile.isEmpty())
		m_levelCoverageFiles.push_back(m_originalLevelFile);
	if (m_includeLevels->isChecked())
	{
		for (const QString& selectedLevel : m_selectedLevelFiles)
		{
			const QString cleanLevel = QDir::cleanPath(QDir::fromNativeSeparators(selectedLevel));
			if (!m_levelCoverageFiles.contains(cleanLevel, Qt::CaseInsensitive))
				m_levelCoverageFiles.push_back(cleanLevel);
		}
	}

	m_initialShaderCount = CountShaderListLines();
	m_shaderCount->setText(QString::number(m_initialShaderCount));
	const QString shaderListPath = QDir::cleanPath(GetUserRoot() + "/shaders/shaderlist.txt");
	m_shaderListReadOffset = QFileInfo(shaderListPath).exists() ? QFileInfo(shaderListPath).size() : 0;
	const QString reportFolder = QDir::cleanPath(GetUserRoot() + "/shaders/reports");
	QDir().mkpath(reportFolder);
	m_coverageStatePath = QDir::cleanPath(reportFolder + "/GlobalShaderCacheCoverageState.tsv");
	LoadCoverageState();
	m_globalCookSignature = BuildGlobalCookSignature();
	m_coverageOriginsPath = QDir::cleanPath(
		reportFolder + "/GlobalShaderCacheCoverageOrigins-"
		+ QDateTime::currentDateTime().toString("yyyyMMdd-hhmmss") + ".tsv");
	QFile originsFile(m_coverageOriginsPath);
	if (originsFile.open(QIODevice::WriteOnly | QIODevice::Text))
	{
		QTextStream stream(&originsFile);
		stream << "asset_or_level\tpass\tshader_combination\n";
	}
	m_coveragePasses.clear();
	m_coverageIndex = 0;
	m_coverageAssetIndex = 0;
	m_assetCoverageSpecIndex = 0;
	m_currentAssetPassIndex = 0;
	m_currentBatchFrameIndex = 0;
	m_renderedAssetProfiles = 0;
	m_renderedFeatureProfiles = 0;
	m_totalCoverageFrames = 0;
	m_completedCoverageFrames = 0;
	m_pendingAssetIndices.clear();
	m_currentBatchAssetIndices.clear();
	m_currentBatchVisibilityFailures.clear();
	m_visibilityRetryAssets.clear();
	DestroyCoverageBatch();
	m_levelCoverageIndex = 0;
	m_levelScenarioIndex = 0;
	m_levelSpecIndex = 0;
	m_levelFrameIndex = 0;
	m_levelCoverageStarted = false;
	m_failedAssetRenders = 0;
	m_skippedUnchangedAssets = 0;
	m_skippedUnchangedFeatureProfiles = 0;
	m_failedAssetMetadata.clear();
	m_coverageCancelToken = std::make_shared<std::atomic_bool>(false);

	ICVar* specCVar = gEnv->pConsole->GetCVar("sys_spec_full");
	const int currentSpec = specCVar ? specCVar->GetIVal() : 4;
	m_selectedSpecs.clear();
	if (m_profileCurrent->isChecked())
		m_selectedSpecs.push_back(currentSpec);
	if (m_profileHigh->isChecked() && !m_selectedSpecs.contains(3))
		m_selectedSpecs.push_back(3);
	if (m_profileVeryHigh->isChecked() && !m_selectedSpecs.contains(4))
		m_selectedSpecs.push_back(4);

	m_coveragePasses.clear();
	if (m_includeAssetSweep->isChecked())
	{
		const float waterLevel = gEnv->p3DEngine ? gEnv->p3DEngine->GetWaterLevel() : WATER_LEVEL_UNKNOWN;
		int framesPerBatch = 0;
		for (const SStageCoverageDefinition& definition : kCoverageDefinitions)
		{
			if (definition.underwater && waterLevel <= WATER_LEVEL_UNKNOWN)
				continue;
			SCoveragePass pass;
			pass.renderPass = definition.renderPass;
			pass.fog = definition.fog;
			pass.underwater = definition.underwater;
			pass.distance = definition.distance;
			pass.yawDegrees = definition.yawDegrees;
			pass.frameCount = definition.frameCount;
			pass.label = definition.name;
			m_coveragePasses.push_back(pass);
			framesPerBatch += pass.frameCount;
		}

		const bool canSkipIncrementally = HasUsableIncrementalCache();
		for (int spec : m_selectedSpecs)
		{
			int dirtyAssets = 0;
			for (const CAssetPtr& asset : m_coverageAssets)
			{
				if (!asset)
					continue;
				const bool unchanged = canSkipIncrementally
					&& m_coverageState.value(BuildCoverageStateKey(*asset, spec)) == BuildCoverageStateSignature(*asset);
				if (!unchanged)
					++dirtyAssets;
			}
			const int batchCount = (dirtyAssets + m_batchSize->value() - 1) / m_batchSize->value();
			m_totalCoverageFrames += static_cast<qint64>(batchCount) * framesPerBatch;
		}
	}

	ICVar* capture = gEnv->pConsole->GetCVar("r_ShaderCacheBuilderCapture");
	ICVar* sandboxAsync = gEnv->pConsole->GetCVar("r_SandboxKeepShaderAsyncCompiling");
	ICVar* shadersAsync = gEnv->pConsole->GetCVar("r_ShadersAsyncCompiling");
	ICVar* cookRenderPass = gEnv->pConsole->GetCVar("r_ShaderCacheBuilderRenderPass");
	ICVar* fog = gEnv->pConsole->GetCVar("e_Fog");
	m_originalCapture = capture ? capture->GetIVal() : 0;
	m_originalSandboxAsync = sandboxAsync ? sandboxAsync->GetIVal() : 0;
	m_originalShadersAsync = shadersAsync ? shadersAsync->GetIVal() : 0;
	m_originalCookRenderPass = cookRenderPass ? cookRenderPass->GetIVal() : 0;
	m_originalFog = fog ? fog->GetIVal() : 1;
	m_originalSpec = currentSpec;
	m_originalViewTMSaved = false;
	m_detachedCameraObject = false;
	m_originalCameraObjectId = CryGUID::Null();
	if (CViewport* viewport = GetIEditor()->GetViewManager()->GetGameViewport())
	{
		m_originalViewTM = viewport->GetViewTM();
		m_originalViewTMSaved = true;
		if (viewport->IsRenderViewport())
		{
			CRenderViewport* renderViewport = static_cast<CRenderViewport*>(viewport);
			if (CBaseObject* cameraObject = renderViewport->GetCameraObject())
			{
				m_originalCameraObjectId = cameraObject->GetId();
				// Code Modification - Full Project Shader Cook: Detach from a level camera before moving the Perspective
				// stage so coverage can never alter a camera entity or create an undo record in the user's level.
				renderViewport->SetCameraObject(nullptr);
				renderViewport->SetViewTM(m_originalViewTM);
				m_detachedCameraObject = true;
				// End of Code Modification - Full Project Shader Cook
			}
		}
	}
	m_runtimeSettingsSaved = true;
	if (capture)
		capture->Set(1);
	if (sandboxAsync)
		sandboxAsync->Set(0);
	if (shadersAsync)
		shadersAsync->Set(0);
	if (cookRenderPass)
		cookRenderPass->Set(0);
	m_stageViewTM = BuildStageViewTM(false);

	if (m_includeAssetSweep->isChecked())
	{
		Log(QString("Starting Full Project Shader Cook for %1 assets in batches of %2 across %3 quality profile(s); %4 real Perspective frames are scheduled.")
		    .arg(m_coverageAssets.size()).arg(m_batchSize->value()).arg(m_selectedSpecs.size()).arg(m_totalCoverageFrames));
		StartNextCoverageSpec();
	}
	else
	{
		Log(QString("Skipping asset batches. Starting feature coverage for %1 level(s).")
		    .arg(m_levelCoverageFiles.size()));
		StartLevelCoverage();
	}
}

std::vector<CAssetPtr> CGlobalShaderCacheBuilderWindow::CollectCoverageAssets() const
{
	std::vector<CAssetPtr> result;
	CAssetManager* assetManager = GetIEditor()->GetAssetManager();
	if (!assetManager)
		return result;

	std::vector<CAssetPtr> candidates;
	if (m_scopeMode->currentData().toInt() == 2)
	{
		for (const QString& metadata : m_selectedAssetMetadata)
		{
			if (CAsset* asset = assetManager->FindAssetForMetadata(QtUtil::ToString(metadata)))
				candidates.emplace_back(asset);
		}
	}
	else
	{
		candidates = assetManager->GetAssetsFromDirectory(QtUtil::ToString(GetScopeFolder()));
	}

	QStringList seenMetadata;
	for (const CAssetPtr& asset : candidates)
	{
		if (!asset || !IsCoverageAssetSupported(*asset))
			continue;

		const QString metadata = QString::fromLocal8Bit(asset->GetMetadataFile()).toLower();
		if (seenMetadata.contains(metadata))
			continue;
		seenMetadata.push_back(metadata);
		result.push_back(asset);
	}
	return result;
}

bool CGlobalShaderCacheBuilderWindow::IsCoverageAssetSupported(const CAsset& asset) const
{
	return asset.GetType() && asset.GetFilesCount() > 0 && IsSupportedCoverageType(asset.GetType()->GetTypeName());
}

Matrix34 CGlobalShaderCacheBuilderWindow::BuildStageViewTM(bool underwater) const
{
	const float terrainSize = gEnv && gEnv->p3DEngine
		? static_cast<float>(max(1, gEnv->p3DEngine->GetTerrainSize()))
		: 1024.0f;
	const float waterLevel = gEnv && gEnv->p3DEngine
		? gEnv->p3DEngine->GetWaterLevel()
		: WATER_LEVEL_UNKNOWN;

	Vec3 position;
	Vec3 direction;
	if (underwater && waterLevel > WATER_LEVEL_UNKNOWN)
	{
		const float x = terrainSize * 0.08f;
		const float y = terrainSize * 0.08f;
		position = Vec3(x, y, waterLevel - 2.0f);
		direction = Vec3(0.0f, 1.0f, -0.04f).GetNormalized();
	}
	else
	{
		const float x = terrainSize * 0.5f;
		const float y = terrainSize * 0.5f;
		const float terrainHeight = gEnv && gEnv->p3DEngine
			? gEnv->p3DEngine->GetTerrainElevation(x, y)
			: 0.0f;
		const float referenceHeight = waterLevel > WATER_LEVEL_UNKNOWN
			? max(terrainHeight, waterLevel)
			: terrainHeight;
		position = Vec3(x, y, referenceHeight + 180.0f);
		direction = Vec3(0.0f, 1.0f, -0.10f).GetNormalized();
	}

	Matrix34 viewTM(Matrix33::CreateOrientation(direction, Vec3(0.0f, 0.0f, 1.0f), 0.0f), position);
	return viewTM;
}

bool CGlobalShaderCacheBuilderWindow::SpawnCoverageAsset(
	const CAsset& asset, int batchSlot, int batchCount, EntityId& entityId)
{
	(void)batchCount;
	entityId = INVALID_ENTITYID;
	if (!gEnv || !gEnv->pEntitySystem || !asset.GetType() || asset.GetFilesCount() == 0)
		return false;

	SEntitySpawnParams spawnParams;
	const QByteArray entityName = QString("ShaderCook_%1_%2")
		.arg(batchSlot)
		.arg(QString::fromLocal8Bit(asset.GetName())).toUtf8();
	spawnParams.sName = entityName.constData();
	spawnParams.nFlags = ENTITY_FLAG_CLIENT_ONLY | ENTITY_FLAG_NO_SAVE | ENTITY_FLAG_CASTSHADOW;
	spawnParams.bIgnoreLock = true;
	IEntity* entity = gEnv->pEntitySystem->SpawnEntity(spawnParams);
	if (!entity)
		return false;

	const QString typeName = QString::fromLocal8Bit(asset.GetType()->GetTypeName());
	const QString dataFile = QString::fromLocal8Bit(asset.GetFile(0));
	int loadedSlot = -1;
	if (typeName.compare("Material", Qt::CaseInsensitive) == 0)
	{
		loadedSlot = entity->LoadGeometry(-1, "%EDITOR%/Objects/mtlsphere.cgf");
		if (loadedSlot >= 0)
		{
			if (CMaterial* material = GetIEditor()->GetMaterialManager()->LoadMaterial(dataFile.toLocal8Bit().constData(), false))
			{
				material->LoadShader();
				if (material->GetMatInfo())
					material->GetMatInfo()->ForceTexturesLoading(512);
				entity->SetMaterial(material->GetMatInfo());
			}
			else
			{
				loadedSlot = -1;
			}
		}
	}
	else if (typeName.compare("Particles", Qt::CaseInsensitive) == 0)
	{
		IParticleEffect* effect = gEnv->pParticleManager
			? gEnv->pParticleManager->FindEffect(dataFile.toLocal8Bit().constData())
			: nullptr;
		if (!effect && gEnv->pParticleManager)
			effect = gEnv->pParticleManager->FindEffect(asset.GetName());
		if (effect)
		{
			SpawnParams particleParams;
			particleParams.bNowhere = false;
			loadedSlot = entity->LoadParticleEmitter(-1, effect, &particleParams, true);
		}
	}
	else if (IsCharacterCoverageType(typeName))
	{
		loadedSlot = entity->LoadCharacter(-1, dataFile.toLocal8Bit().constData());
	}
	else
	{
		loadedSlot = entity->LoadGeometry(-1, dataFile.toLocal8Bit().constData());
	}

	if (loadedSlot < 0)
	{
		gEnv->pEntitySystem->RemoveEntity(entity->GetId(), true);
		return false;
	}

	if (IRenderNode* renderNode = entity->GetRenderNode(loadedSlot))
	{
		renderNode->SetRndFlags(
			ERF_CASTSHADOWMAPS | ERF_HAS_CASTSHADOWMAPS | ERF_DYNAMIC_DISTANCESHADOWS,
			true);
	}
	entityId = entity->GetId();
	return true;
}

bool CGlobalShaderCacheBuilderWindow::SpawnCoverageBatch()
{
	DestroyCoverageBatch();
	for (int slot = 0; slot < m_currentBatchAssetIndices.size(); ++slot)
	{
		const int assetIndex = m_currentBatchAssetIndices[slot];
		if (assetIndex < 0 || assetIndex >= static_cast<int>(m_coverageAssets.size()))
			continue;

		const CAssetPtr& asset = m_coverageAssets[assetIndex];
		EntityId entityId = INVALID_ENTITYID;
		if (asset && SpawnCoverageAsset(*asset, slot, m_currentBatchAssetIndices.size(), entityId))
		{
			m_stageEntityIds.push_back(entityId);
			m_stageAssetIndices.push_back(assetIndex);
			continue;
		}

		++m_failedAssetRenders;
		const QString metadata = asset
			? QString::fromLocal8Bit(asset->GetMetadataFile())
			: QString("<invalid asset>");
		if (!m_failedAssetMetadata.contains(metadata))
			m_failedAssetMetadata.push_back(metadata);
	}
	return !m_stageEntityIds.isEmpty();
}

void CGlobalShaderCacheBuilderWindow::DestroyCoverageBatch()
{
	if (gEnv && gEnv->pEntitySystem)
	{
		for (EntityId entityId : m_stageEntityIds)
		{
			if (gEnv->pEntitySystem->GetEntity(entityId))
				gEnv->pEntitySystem->RemoveEntity(entityId, true);
		}
	}
	m_stageEntityIds.clear();
	m_stageAssetIndices.clear();
}

void CGlobalShaderCacheBuilderWindow::ApplyCoverageBatchLayout(const SCoveragePass& pass)
{
	CViewport* viewport = GetIEditor()->GetViewManager()->GetGameViewport();
	if (!viewport)
		return;

	Matrix34 viewTM = pass.underwater ? BuildStageViewTM(true) : m_stageViewTM;
	viewport->SetViewTM(viewTM);

	const Vec3 right = viewTM.GetColumn0().GetNormalized();
	const Vec3 forward = viewTM.GetColumn1().GetNormalized();
	const Vec3 up = viewTM.GetColumn2().GetNormalized();
	const int entityCount = m_stageEntityIds.size();
	const int columns = max(1, static_cast<int>(ceilf(sqrtf(static_cast<float>(entityCount)))));
	const int rows = max(1, (entityCount + columns - 1) / columns);
	// Every batch is fitted to the real Perspective frustum, while isolated retries receive more screen space.
	const float displayExtent = entityCount == 1 ? 3.0f : 1.8f;
	const float spacing = displayExtent * 1.35f;
	const float gridHalfWidth = static_cast<float>(columns - 1) * spacing * 0.5f + displayExtent * 0.6f;
	const float gridHalfHeight = static_cast<float>(rows - 1) * spacing * 0.5f + displayExtent * 0.6f;
	const float verticalFov = clamp_tpl(viewport->GetFOV(), DEG2RAD(20.0f), DEG2RAD(120.0f));
	const float aspectRatio = max(0.5f, viewport->GetAspectRatio());
	const float verticalHalfTangent = max(0.01f, tanf(verticalFov * 0.5f));
	const float horizontalHalfTangent = max(0.01f, verticalHalfTangent * aspectRatio);
	const float fitDistance = 1.15f * max(
		gridHalfHeight / verticalHalfTangent,
		gridHalfWidth / horizontalHalfTangent);
	const float stageDistance = max(pass.distance, fitDistance);
	const Vec3 gridCenter = viewTM.GetTranslation() + forward * stageDistance;

	for (int index = 0; index < entityCount; ++index)
	{
		IEntity* entity = gEnv->pEntitySystem->GetEntity(m_stageEntityIds[index]);
		if (!entity)
			continue;

		AABB bounds;
		entity->GetLocalBounds(bounds);
		const Vec3 size = bounds.IsReset() ? Vec3(1.0f) : bounds.GetSize();
		const float longestSide = max(0.01f, max(size.x, max(size.y, size.z)));
		const float scale = clamp_tpl(displayExtent / longestSide, 0.0001f, 10000.0f);
		const Vec3 localCenter = bounds.IsReset() ? Vec3(ZERO) : bounds.GetCenter();
		const Quat rotation = Quat::CreateRotationZ(DEG2RAD(pass.yawDegrees));
		entity->SetScale(Vec3(scale));

		const int column = index % columns;
		const int row = index / columns;
		const float horizontal = (static_cast<float>(column) - static_cast<float>(columns - 1) * 0.5f) * spacing;
		const float vertical = (static_cast<float>(rows - 1) * 0.5f - static_cast<float>(row)) * spacing;
		const Vec3 desiredBoundsCenter = gridCenter + right * horizontal + up * vertical;
		// Center the render bounds instead of the entity pivot because production assets commonly use remote pivots.
		entity->SetRotation(rotation);
		entity->SetPos(desiredBoundsCenter - rotation * (localCenter * scale));
	}
}

void CGlobalShaderCacheBuilderWindow::ValidateCoverageBatchVisibility()
{
	CViewport* viewport = GetIEditor()->GetViewManager()->GetGameViewport();
	if (!viewport)
		return;

	m_currentBatchVisibilityFailures.clear();
	int viewportWidth = 0;
	int viewportHeight = 0;
	viewport->GetDimensions(&viewportWidth, &viewportHeight);
	const int minimumProjectedPixels = 16;

	for (int index = 0; index < m_stageEntityIds.size(); ++index)
	{
		IEntity* entity = gEnv->pEntitySystem->GetEntity(m_stageEntityIds[index]);
		if (!entity || index >= m_stageAssetIndices.size())
			continue;

		AABB worldBounds;
		entity->GetWorldBounds(worldBounds);
		bool visible = !worldBounds.IsReset() && viewport->IsBoundsVisible(worldBounds);
		if (visible && viewportWidth > 0 && viewportHeight > 0)
		{
			int minX = viewportWidth;
			int minY = viewportHeight;
			int maxX = 0;
			int maxY = 0;
			for (int corner = 0; corner < 8; ++corner)
			{
				const Vec3 position(
					(corner & 1) ? worldBounds.max.x : worldBounds.min.x,
					(corner & 2) ? worldBounds.max.y : worldBounds.min.y,
					(corner & 4) ? worldBounds.max.z : worldBounds.min.z);
				const POINT projected = viewport->WorldToView(position);
				minX = min(minX, static_cast<int>(projected.x));
				minY = min(minY, static_cast<int>(projected.y));
				maxX = max(maxX, static_cast<int>(projected.x));
				maxY = max(maxY, static_cast<int>(projected.y));
			}
			const int projectedExtent = max(maxX - minX, maxY - minY);
			visible = projectedExtent >= minimumProjectedPixels;
		}

		if (visible)
			continue;

		const int assetIndex = m_stageAssetIndices[index];
		m_currentBatchVisibilityFailures.insert(assetIndex);
		if (m_currentBatchAssetIndices.size() > 1 && !m_visibilityRetryAssets.contains(assetIndex))
		{
			// A single isolated retry distinguishes a crowded layout failure from an asset that cannot render reliably.
			m_visibilityRetryAssets.insert(assetIndex);
			m_pendingAssetIndices.push_back(assetIndex);
			for (const SCoveragePass& pass : m_coveragePasses)
				m_totalCoverageFrames += pass.frameCount;
			Log(QString("Queued an isolated visibility retry for %1.")
			    .arg(QString::fromLocal8Bit(m_coverageAssets[assetIndex]->GetMetadataFile())));
		}
		else
		{
			++m_failedAssetRenders;
			const QString metadata = QString::fromLocal8Bit(m_coverageAssets[assetIndex]->GetMetadataFile());
			if (!m_failedAssetMetadata.contains(metadata))
				m_failedAssetMetadata.push_back(metadata);
			Log(QString("WARNING: The asset remained outside the reliable screen-space threshold: %1").arg(metadata));
		}
	}
}

QVector<int> CGlobalShaderCacheBuilderWindow::CollectDirtyAssetIndices(int spec)
{
	QVector<int> dirtyAssets;
	const bool canSkipIncrementally = HasUsableIncrementalCache();

	for (int index = 0; index < static_cast<int>(m_coverageAssets.size()); ++index)
	{
		const CAssetPtr& asset = m_coverageAssets[index];
		if (!asset)
			continue;
		const bool unchanged = canSkipIncrementally
			&& m_coverageState.value(BuildCoverageStateKey(*asset, spec)) == BuildCoverageStateSignature(*asset);
		if (unchanged)
			++m_skippedUnchangedAssets;
		else
			dirtyAssets.push_back(index);
	}
	return dirtyAssets;
}

QString CGlobalShaderCacheBuilderWindow::BuildCoverageStateKey(const CAsset& asset, int spec) const
{
	return QString("%1|spec=%2")
		.arg(QString::fromLocal8Bit(asset.GetMetadataFile()).toLower())
		.arg(spec);
}

QString CGlobalShaderCacheBuilderWindow::BuildFeatureStateKey(const QString& levelPath, int spec) const
{
	return QString("feature:%1|spec=%2")
		.arg(QDir::cleanPath(QDir::fromNativeSeparators(levelPath)).toLower())
		.arg(spec);
}

QString CGlobalShaderCacheBuilderWindow::BuildFeatureStateSignature(const QString& levelPath) const
{
	QByteArray source(kCoverageStateVersion);
	source += '|';
	source += m_globalCookSignature.toUtf8();

	const QStringList files =
	{
		QDir::cleanPath(QDir::fromNativeSeparators(levelPath)),
		QDir::cleanPath(QDir::fromNativeSeparators(
			QFileInfo(m_projectPath->text()).absolutePath() + "/system.cfg")),
		QDir::cleanPath(QDir::fromNativeSeparators(
			QFileInfo(m_projectPath->text()).absolutePath() + "/editor.cfg"))
	};
	for (const QString& path : files)
	{
		const QFileInfo info(path);
		source += '|';
		source += path.toLower().toUtf8();
		source += ':';
		source += QByteArray::number(info.exists() ? info.lastModified().toMSecsSinceEpoch() : 0);
		source += ':';
		source += QByteArray::number(info.exists() ? info.size() : 0);
	}
	return QString::fromLatin1(QCryptographicHash::hash(source, QCryptographicHash::Sha1).toHex());
}

QString CGlobalShaderCacheBuilderWindow::BuildCoverageStateSignature(const CAsset& asset) const
{
	QByteArray source;
	source += kCoverageStateVersion;
	source += '|';
	source += m_globalCookSignature.toUtf8();
	source += '|';
	source += QByteArray::number(asset.GetLastModifiedTime());

	const QString assetRoot = QDir::cleanPath(QString::fromLocal8Bit(PathUtil::GetGameProjectAssetsPath().c_str()));
	QStringList dependencyFingerprints;
	for (const SAssetDependencyInfo& dependency : asset.GetDependencies())
	{
		const QString dependencyPath = QDir::cleanPath(assetRoot + "/" + QString::fromLocal8Bit(dependency.path.c_str()));
		const QFileInfo info(dependencyPath);
		dependencyFingerprints.push_back(QString("%1:%2:%3")
		                                 .arg(QString::fromLocal8Bit(dependency.path.c_str()).toLower())
		                                 .arg(info.exists() ? info.lastModified().toMSecsSinceEpoch() : 0)
		                                 .arg(info.exists() ? info.size() : 0));
	}
	dependencyFingerprints.sort(Qt::CaseInsensitive);
	for (const QString& fingerprint : dependencyFingerprints)
	{
		source += '|';
		source += fingerprint.toUtf8();
	}

	for (const string& file : asset.GetFiles())
	{
		const QFileInfo info(QDir::cleanPath(assetRoot + "/" + QString::fromLocal8Bit(file.c_str())));
		source += '|';
		source += file.c_str();
		source += ':';
		source += QByteArray::number(info.exists() ? info.lastModified().toMSecsSinceEpoch() : 0);
		source += ':';
		source += QByteArray::number(info.exists() ? info.size() : 0);
	}
	return QString::fromLatin1(QCryptographicHash::hash(source, QCryptographicHash::Sha1).toHex());
}

QString CGlobalShaderCacheBuilderWindow::BuildGlobalCookSignature() const
{
	const QString shaderRoot = QDir::cleanPath(
		QDir::fromNativeSeparators(m_enginePath->text()) + "/Engine/Shaders/HWScripts");
	QStringList fingerprints;
	QDirIterator iterator(
		shaderRoot,
		QStringList() << "*.cfx" << "*.cfi" << "*.ext" << "*.csl" << "*.h",
		QDir::Files,
		QDirIterator::Subdirectories);
	const QDir root(shaderRoot);
	while (iterator.hasNext())
	{
		const QFileInfo info(iterator.next());
		fingerprints.push_back(QString("%1:%2:%3")
			.arg(root.relativeFilePath(info.filePath()).toLower())
			.arg(info.lastModified().toMSecsSinceEpoch())
			.arg(info.size()));
	}
	fingerprints.sort(Qt::CaseInsensitive);

	QByteArray source(kCoverageStateVersion);
	const QString engineRoot = QDir::cleanPath(QDir::fromNativeSeparators(m_enginePath->text()));
	const QStringList rendererBinaries =
	{
		engineRoot + "/bin/win_x64/CryRenderD3D11.dll",
		engineRoot + "/bin/win_x64/CryRenderD3D12.dll",
		engineRoot + "/bin/win_x64/Cry3DEngine.dll",
		engineRoot + "/bin/win_x64/Sandbox.exe",
		engineRoot + "/bin/win_x64/EditorPlugins/GlobalShaderCacheBuilder.dll"
	};
	for (const QString& binaryPath : rendererBinaries)
	{
		const QFileInfo info(binaryPath);
		source += '|';
		source += QFileInfo(binaryPath).fileName().toLower().toUtf8();
		source += ':';
		source += QByteArray::number(info.exists() ? info.lastModified().toMSecsSinceEpoch() : 0);
		source += ':';
		source += QByteArray::number(info.exists() ? info.size() : 0);
	}
	for (const QString& fingerprint : fingerprints)
	{
		source += '|';
		source += fingerprint.toUtf8();
	}
	return QString::fromLatin1(QCryptographicHash::hash(source, QCryptographicHash::Sha1).toHex());
}

// Code Modification - Shader Cache Builder Render Targets: Target selection follows the renderer that captured the permutations.
QString CGlobalShaderCacheBuilderWindow::ActiveRenderTarget() const
{
	return gEnv && gEnv->pRenderer && gEnv->pRenderer->GetRenderType() == ERenderType::Direct3D12 ? "D3D12" : "D3D11";
}

QString CGlobalShaderCacheBuilderWindow::OtherRenderTarget() const
{
	return ActiveRenderTarget() == "D3D12" ? "D3D11" : "D3D12";
}

void CGlobalShaderCacheBuilderWindow::BuildTargetQueue()
{
	m_primaryTarget = ActiveRenderTarget();
	m_targetQueue.clear();
	m_targetQueue.push_back(m_primaryTarget);
	if (m_alsoOtherTarget && m_alsoOtherTarget->isChecked())
		m_targetQueue.push_back(OtherRenderTarget());
	m_targetCount = m_targetQueue.size();
	m_targetIndex = 0;
}
// End of Code Modification - Shader Cache Builder Render Targets

bool CGlobalShaderCacheBuilderWindow::HasUsableIncrementalCache() const
{
	if (m_initialShaderCount <= 0 || m_globalCookSignature.isEmpty())
		return false;

	const QString cacheRoot = QDir::cleanPath(
		QDir::fromNativeSeparators(m_enginePath->text()) + "/Engine/Shaders/Cache/" + ActiveRenderTarget());
	const QFileInfo lookupData(cacheRoot + "/lookupdata.bin");
	if (!lookupData.exists() || lookupData.size() <= 0)
		return false;
	// Code Modification - Full Project Shader Cook: Incremental skipping is safe only when the promoted cache carries
	// the exact canonical list needed to retain permutations from unchanged assets in the next replacement build.
	const QFileInfo persistedShaderList(cacheRoot + "/GlobalShaderCacheShaderList.txt");
	if (!persistedShaderList.exists() || persistedShaderList.size() <= 0)
		return false;
	// End of Code Modification - Full Project Shader Cook

	QFile manifest(cacheRoot + "/GlobalShaderCacheManifest.txt");
	if (!manifest.open(QIODevice::ReadOnly | QIODevice::Text))
		return false;

	QString manifestSignature;
	while (!manifest.atEnd())
	{
		const QString line = QString::fromUtf8(manifest.readLine()).trimmed();
		if (line.startsWith("cook_signature="))
		{
			manifestSignature = line.mid(QString("cook_signature=").size());
			break;
		}
	}
	if (manifestSignature != m_globalCookSignature)
		return false;

	bool hasParsedShader = false;
	bool hasStageCache = false;
	QDirIterator iterator(cacheRoot, QDir::Files, QDirIterator::Subdirectories);
	while (iterator.hasNext() && (!hasParsedShader || !hasStageCache))
	{
		const QFileInfo info(iterator.next());
		const QString suffix = info.suffix().toLower();
		hasParsedShader |= suffix == "cfxb" || suffix == "cfib";
		const QString path = QDir::fromNativeSeparators(info.absoluteFilePath());
		hasStageCache |= path.contains("/CGPShaders/", Qt::CaseInsensitive)
			|| path.contains("/CGVShaders/", Qt::CaseInsensitive)
			|| path.contains("/CGGShaders/", Qt::CaseInsensitive)
			|| path.contains("/CGHShaders/", Qt::CaseInsensitive)
			|| path.contains("/CGDShaders/", Qt::CaseInsensitive)
			|| path.contains("/CGCShaders/", Qt::CaseInsensitive);
	}
	return hasParsedShader && hasStageCache;
}

void CGlobalShaderCacheBuilderWindow::LoadCoverageState()
{
	m_coverageState.clear();
	QFile stateFile(m_coverageStatePath);
	if (!stateFile.open(QIODevice::ReadOnly | QIODevice::Text))
		return;

	while (!stateFile.atEnd())
	{
		const QString line = QString::fromUtf8(stateFile.readLine()).trimmed();
		const int separator = line.indexOf('\t');
		if (separator > 0)
			m_coverageState.insert(line.left(separator), line.mid(separator + 1));
	}
}

void CGlobalShaderCacheBuilderWindow::SaveCoverageState() const
{
	QSaveFile stateFile(m_coverageStatePath);
	if (!stateFile.open(QIODevice::WriteOnly | QIODevice::Text))
		return;

	QTextStream stream(&stateFile);
	QStringList keys = m_coverageState.keys();
	keys.sort(Qt::CaseInsensitive);
	for (const QString& key : keys)
		stream << key << "\t" << m_coverageState.value(key) << "\n";
	stateFile.commit();
}

void CGlobalShaderCacheBuilderWindow::CaptureNewShaderOrigins(const QString& assetMetadata, const QString& passLabel)
{
	const QString shaderListPath = QDir::cleanPath(GetUserRoot() + "/shaders/shaderlist.txt");
	QFile shaderList(shaderListPath);
	if (!shaderList.open(QIODevice::ReadOnly | QIODevice::Text))
		return;

	if (m_shaderListReadOffset > shaderList.size())
		m_shaderListReadOffset = 0;
	if (!shaderList.seek(m_shaderListReadOffset))
		return;

	const QByteArray appendedData = shaderList.readAll();
	m_shaderListReadOffset = shaderList.size();
	if (appendedData.isEmpty())
		return;

	QFile origins(m_coverageOriginsPath);
	if (!origins.open(QIODevice::Append | QIODevice::Text))
		return;

	QTextStream stream(&origins);
	const QString safeOrigin = QString(assetMetadata).replace('\t', ' ');
	const QString safePass = QString(passLabel).replace('\t', ' ');
	const QStringList lines = QString::fromUtf8(appendedData).split('\n', QString::SkipEmptyParts);
	for (const QString& rawLine : lines)
	{
		const QString line = rawLine.trimmed();
		if (!line.isEmpty() && !line.startsWith("//"))
			stream << safeOrigin << "\t" << safePass << "\t" << line << "\n";
	}
}

void CGlobalShaderCacheBuilderWindow::StartNextCoverageSpec()
{
	if (m_cancelRequested)
	{
		FinishCoverage(false);
		return;
	}
	if (m_assetCoverageSpecIndex >= m_selectedSpecs.size())
	{
		if (!m_levelCoverageFiles.isEmpty() && !m_levelCoverageStarted)
			StartLevelCoverage();
		else
			FinishCoverage(true);
		return;
	}

	const int specValue = m_selectedSpecs[m_assetCoverageSpecIndex];
	if (ICVar* spec = gEnv->pConsole->GetCVar("sys_spec_full"))
		spec->Set(specValue);
	m_coverageAssetIndex = 0;
	m_visibilityRetryAssets.clear();
	m_pendingAssetIndices = CollectDirtyAssetIndices(specValue);

	const int discoveryBudget = m_includeAssetSweep->isChecked() ? 45 : 60;
	const int coveragePercent = m_totalCoverageFrames > 0
		? static_cast<int>(m_completedCoverageFrames * discoveryBudget / m_totalCoverageFrames)
		: 0;
	m_progress->setValue(coveragePercent);
	m_currentOperation->setText(QString("Starting sys_spec_full %1 asset batches").arg(specValue));
	Log(QString("Quality profile [%1/%2]: sys_spec_full %3; %4 dirty asset(s), %5 unchanged asset/profile entries skipped so far.")
	    .arg(m_assetCoverageSpecIndex + 1)
	    .arg(m_selectedSpecs.size())
	    .arg(specValue)
	    .arg(m_pendingAssetIndices.size())
	    .arg(m_skippedUnchangedAssets));
	QTimer::singleShot(0, this, &CGlobalShaderCacheBuilderWindow::StartNextCoverageBatch);
}

void CGlobalShaderCacheBuilderWindow::StartNextCoverageBatch()
{
	if (m_cancelRequested || (m_coverageCancelToken && m_coverageCancelToken->load()))
	{
		FinishCoverage(false);
		return;
	}
	if (m_coverageAssetIndex >= m_pendingAssetIndices.size())
	{
		++m_assetCoverageSpecIndex;
		const int currentShaderCount = CountShaderListLines();
		m_shaderCount->setText(QString::number(currentShaderCount));
		Log(QString("Profile completed. Rendered asset/profile entries: %1. Captured shader-list entries: %2 (+%3 in this build).")
		    .arg(m_renderedAssetProfiles)
		    .arg(currentShaderCount)
		    .arg(currentShaderCount - m_initialShaderCount));
		QTimer::singleShot(0, this, &CGlobalShaderCacheBuilderWindow::StartNextCoverageSpec);
		return;
	}

	m_currentBatchAssetIndices.clear();
	m_currentBatchVisibilityFailures.clear();
	const bool isolatedRetry = m_coverageAssetIndex < m_pendingAssetIndices.size()
		&& m_visibilityRetryAssets.contains(m_pendingAssetIndices[m_coverageAssetIndex]);
	int batchEnd = isolatedRetry
		? m_coverageAssetIndex + 1
		: min(m_pendingAssetIndices.size(), m_coverageAssetIndex + m_batchSize->value());
	if (!isolatedRetry)
	{
		// Stop a normal batch before appended retry entries so every retry remains a one-asset visibility test.
		for (int index = m_coverageAssetIndex + 1; index < batchEnd; ++index)
		{
			if (m_visibilityRetryAssets.contains(m_pendingAssetIndices[index]))
			{
				batchEnd = index;
				break;
			}
		}
	}
	for (int index = m_coverageAssetIndex; index < batchEnd; ++index)
		m_currentBatchAssetIndices.push_back(m_pendingAssetIndices[index]);

	m_currentAssetPassIndex = 0;
	m_currentBatchFrameIndex = 0;
	if (!SpawnCoverageBatch())
	{
		for (const SCoveragePass& pass : m_coveragePasses)
			m_completedCoverageFrames += pass.frameCount;
		FinishCoverageBatch();
		return;
	}

	const int batchNumber = (m_coverageAssetIndex / max(1, m_batchSize->value())) + 1;
	const int batchCount = (m_pendingAssetIndices.size() + m_batchSize->value() - 1) / m_batchSize->value();
	Log(QString("Spawned temporary batch %1/%2 with %3/%4 renderable asset(s).")
	    .arg(batchNumber)
	    .arg(batchCount)
	    .arg(m_stageEntityIds.size())
	    .arg(m_currentBatchAssetIndices.size()));
	QTimer::singleShot(0, this, &CGlobalShaderCacheBuilderWindow::ProcessNextCoverageBatchFrame);
}

void CGlobalShaderCacheBuilderWindow::ProcessNextCoverageBatchFrame()
{
	if (m_cancelRequested || (m_coverageCancelToken && m_coverageCancelToken->load()))
	{
		FinishCoverage(false);
		return;
	}
	if (m_currentAssetPassIndex >= m_coveragePasses.size())
	{
		FinishCoverageBatch();
		return;
	}

	const SCoveragePass& pass = m_coveragePasses[m_currentAssetPassIndex];
	if (m_currentBatchFrameIndex == 0)
	{
		// Code Modification - Shader Cache Builder: Record the active render pass so an interrupted cook can be diagnosed.
		Log(QString("Rendering discovery pass: %1").arg(pass.label));
		if (ICVar* cookPass = gEnv->pConsole->GetCVar("r_ShaderCacheBuilderRenderPass"))
			cookPass->Set(pass.renderPass);
		if (ICVar* fog = gEnv->pConsole->GetCVar("e_Fog"))
			fog->Set(pass.fog ? 1 : 0);
		ApplyCoverageBatchLayout(pass);
	}

	m_coverageIndex = m_currentAssetPassIndex;
	const int batchNumber = (m_coverageAssetIndex / max(1, m_batchSize->value())) + 1;
	const int batchCount = (m_pendingAssetIndices.size() + m_batchSize->value() - 1) / m_batchSize->value();
	m_currentOperation->setText(QString("Batch %1/%2, pass %3/%4, frame %5/%6: %7")
		.arg(batchNumber)
		.arg(batchCount)
		.arg(m_currentAssetPassIndex + 1)
		.arg(m_coveragePasses.size())
		.arg(m_currentBatchFrameIndex + 1)
		.arg(pass.frameCount)
		.arg(pass.label));
	GetIEditor()->GetViewManager()->UpdateViews();

	QTimer::singleShot(200, this, [this, pass]()
	{
		if (m_cancelRequested || (m_coverageCancelToken && m_coverageCancelToken->load()))
		{
			FinishCoverage(false);
			return;
		}
		if (gEnv->pRenderer)
			gEnv->pRenderer->FlushRTCommands(true, true, true);
		// Validate after one completed Perspective frame so streamed geometry and particle bounds can settle.
		if (m_currentAssetPassIndex == 0 && m_currentBatchFrameIndex == 0)
			ValidateCoverageBatchVisibility();

		QStringList origins;
		for (int assetIndex : m_stageAssetIndices)
		{
			if (assetIndex >= 0 && assetIndex < static_cast<int>(m_coverageAssets.size()) && m_coverageAssets[assetIndex])
				origins.push_back(QString::fromLocal8Bit(m_coverageAssets[assetIndex]->GetMetadataFile()));
		}
		CaptureNewShaderOrigins(QString("batch:%1").arg(origins.join(";")), pass.label);

		++m_currentBatchFrameIndex;
		++m_completedCoverageFrames;
		if (m_currentBatchFrameIndex >= pass.frameCount)
		{
			m_currentBatchFrameIndex = 0;
			++m_currentAssetPassIndex;
		}
		const int discoveryBudget = m_includeAssetSweep->isChecked() ? 45 : 60;
		m_progress->setValue(m_totalCoverageFrames > 0
			? static_cast<int>(m_completedCoverageFrames * discoveryBudget / m_totalCoverageFrames)
			: discoveryBudget);
		m_shaderCount->setText(QString::number(CountShaderListLines()));
		ProcessNextCoverageBatchFrame();
	});
}

void CGlobalShaderCacheBuilderWindow::FinishCoverageBatch()
{
	if (m_assetCoverageSpecIndex < m_selectedSpecs.size())
	{
		const int specValue = m_selectedSpecs[m_assetCoverageSpecIndex];
		for (int assetIndex : m_stageAssetIndices)
		{
			if (assetIndex < 0 || assetIndex >= static_cast<int>(m_coverageAssets.size()))
				continue;
			if (m_currentBatchVisibilityFailures.contains(assetIndex))
				continue;
			const CAssetPtr& asset = m_coverageAssets[assetIndex];
			if (!asset)
				continue;
			m_coverageState.insert(
				BuildCoverageStateKey(*asset, specValue),
				BuildCoverageStateSignature(*asset));
			++m_renderedAssetProfiles;
		}
	}
	DestroyCoverageBatch();
	m_coverageAssetIndex += m_currentBatchAssetIndices.size();
	const int discoveryBudget = m_includeAssetSweep->isChecked() ? 45 : 60;
	m_progress->setValue(m_totalCoverageFrames > 0
		? static_cast<int>(m_completedCoverageFrames * discoveryBudget / m_totalCoverageFrames)
		: 0);
	if ((m_coverageAssetIndex % 100) < m_batchSize->value()
	    || m_coverageAssetIndex >= m_pendingAssetIndices.size())
	{
		const int currentShaderCount = CountShaderListLines();
		m_shaderCount->setText(QString::number(currentShaderCount));
		Log(QString("Processed %1/%2 dirty assets for sys_spec_full %3; shader-list entries: %4 (+%5).")
		    .arg(min(m_coverageAssetIndex, m_pendingAssetIndices.size()))
		    .arg(m_pendingAssetIndices.size())
		    .arg(m_selectedSpecs[m_assetCoverageSpecIndex])
		    .arg(currentShaderCount).arg(currentShaderCount - m_initialShaderCount));
	}
	QTimer::singleShot(0, this, &CGlobalShaderCacheBuilderWindow::StartNextCoverageBatch);
}

void CGlobalShaderCacheBuilderWindow::StartLevelCoverage()
{
	m_levelCoverageStarted = true;
	m_levelCoverageIndex = 0;
	m_levelScenarioIndex = 0;
	m_levelSpecIndex = 0;
	m_levelFrameIndex = 0;
	Log(QString("Starting real Perspective warmup for %1 level(s), %2 quality profile(s), %3 views per level, and %4 frames per view.")
	    .arg(m_levelCoverageFiles.size()).arg(m_selectedSpecs.size())
	    .arg(kLevelCoverageViewCount).arg(kLevelCoverageFramesPerView));
	LoadNextCoverageLevel();
}

void CGlobalShaderCacheBuilderWindow::LoadNextCoverageLevel()
{
	if (m_cancelRequested)
	{
		FinishLevelCoverage();
		return;
	}
	if (m_levelCoverageIndex >= m_levelCoverageFiles.size())
	{
		FinishLevelCoverage();
		return;
	}

	const QString levelPath = m_levelCoverageFiles[m_levelCoverageIndex];
	m_currentOperation->setText(QString("Loading level %1/%2: %3")
	                            .arg(m_levelCoverageIndex + 1).arg(m_levelCoverageFiles.size())
	                            .arg(QFileInfo(levelPath).baseName()));
	const QString currentLevel = OpenLevelPath();
	if (currentLevel.compare(QDir::cleanPath(levelPath), Qt::CaseInsensitive) != 0)
	{
		Log(QString("Loading optional level coverage target: %1").arg(QDir::toNativeSeparators(levelPath)));
		CCryEditDoc* document = CCryEditApp::GetInstance()->LoadLevel(levelPath.toUtf8().constData());
		if (!document || !document->IsDocumentReady())
		{
			Log(QString("ERROR: Could not load level for coverage: %1").arg(QDir::toNativeSeparators(levelPath)));
			++m_levelCoverageIndex;
			QTimer::singleShot(0, this, &CGlobalShaderCacheBuilderWindow::LoadNextCoverageLevel);
			return;
		}
	}
	else
	{
		Log(QString("Using the currently open level as the feature-stage host without reloading or saving it: %1")
		    .arg(QDir::toNativeSeparators(levelPath)));
	}

	m_levelSpecIndex = 0;
	m_levelScenarioIndex = 0;
	m_levelFrameIndex = 0;
	if (CViewport* viewport = GetIEditor()->GetViewManager()->GetGameViewport())
	{
		const bool originalLevel = QDir::cleanPath(levelPath).compare(
			QDir::cleanPath(m_originalLevelFile), Qt::CaseInsensitive) == 0;
		m_loadedLevelViewTM = originalLevel && m_originalViewTMSaved
			? m_originalViewTM
			: viewport->GetViewTM();
		viewport->SetViewTM(m_loadedLevelViewTM);
	}
	QTimer::singleShot(1000, this, &CGlobalShaderCacheBuilderWindow::ProcessLevelCoverageScenario);
}

void CGlobalShaderCacheBuilderWindow::ProcessLevelCoverageScenario()
{
	if (m_cancelRequested)
	{
		FinishLevelCoverage();
		return;
	}
	if (m_levelSpecIndex >= m_selectedSpecs.size())
	{
		++m_levelCoverageIndex;
		QTimer::singleShot(0, this, &CGlobalShaderCacheBuilderWindow::LoadNextCoverageLevel);
		return;
	}
	if (m_levelScenarioIndex >= kLevelCoverageViewCount)
	{
		const QString levelPath = m_levelCoverageFiles[m_levelCoverageIndex];
		const int completedSpec = m_selectedSpecs[m_levelSpecIndex];
		m_coverageState.insert(
			BuildFeatureStateKey(levelPath, completedSpec),
			BuildFeatureStateSignature(levelPath));
		++m_renderedFeatureProfiles;
		m_levelScenarioIndex = 0;
		m_levelFrameIndex = 0;
		++m_levelSpecIndex;
		QTimer::singleShot(0, this, &CGlobalShaderCacheBuilderWindow::ProcessLevelCoverageScenario);
		return;
	}

	const int specValue = m_selectedSpecs[m_levelSpecIndex];
	if (ICVar* spec = gEnv->pConsole->GetCVar("sys_spec_full"))
		spec->Set(specValue);

	if (m_levelScenarioIndex == 0 && m_levelFrameIndex == 0)
	{
		const QString levelPath = m_levelCoverageFiles[m_levelCoverageIndex];
		const bool unchanged = HasUsableIncrementalCache()
			&& m_coverageState.value(BuildFeatureStateKey(levelPath, specValue))
				== BuildFeatureStateSignature(levelPath);
		if (unchanged)
		{
			++m_skippedUnchangedFeatureProfiles;
			Log(QString("Skipped unchanged feature stage for %1 at sys_spec_full %2.")
			    .arg(QFileInfo(levelPath).baseName())
			    .arg(specValue));
			++m_levelSpecIndex;
			QTimer::singleShot(0, this, &CGlobalShaderCacheBuilderWindow::ProcessLevelCoverageScenario);
			return;
		}
	}

	CViewport* viewport = GetIEditor()->GetViewManager()->GetGameViewport();
	QString scenarioName;
	if (viewport && m_levelFrameIndex == 0)
	{
		const float terrainSize = gEnv->p3DEngine
			? static_cast<float>(max(1, gEnv->p3DEngine->GetTerrainSize()))
			: 1024.0f;
		const float centerX = terrainSize * 0.5f;
		const float centerY = terrainSize * 0.5f;
		const float terrainHeight = gEnv->p3DEngine
			? gEnv->p3DEngine->GetTerrainElevation(centerX, centerY)
			: 0.0f;
		const float waterLevel = gEnv->p3DEngine
			? gEnv->p3DEngine->GetWaterLevel()
			: WATER_LEVEL_UNKNOWN;
		const bool hasWater = waterLevel > WATER_LEVEL_UNKNOWN;
		Matrix34 viewTM = m_loadedLevelViewTM;
		int renderPass = 0;
		bool fogEnabled = false;

		switch (m_levelScenarioIndex)
		{
		case 0:
			scenarioName = "saved main camera / deferred lighting / AA / post-process";
			break;
		case 1:
			fogEnabled = true;
			scenarioName = "saved main camera / fog / volumetrics";
			break;
		case 2:
			viewTM.SetRotationXYZ(
				Ang3(DEG2RAD(-12.0f), 0.0f, 0.0f),
				Vec3(centerX, centerY, max(terrainHeight + 20.0f, hasWater ? waterLevel + 8.0f : terrainHeight + 20.0f)));
			scenarioName = "terrain / vegetation / depth / shadows heading 0";
			break;
		case 3:
			viewTM.SetRotationXYZ(
				Ang3(DEG2RAD(-12.0f), 0.0f, DEG2RAD(90.0f)),
				Vec3(centerX, centerY, max(terrainHeight + 20.0f, hasWater ? waterLevel + 8.0f : terrainHeight + 20.0f)));
			scenarioName = "terrain / vegetation / depth / shadows heading 90";
			break;
		case 4:
			viewTM.SetRotationXYZ(
				Ang3(DEG2RAD(-55.0f), 0.0f, DEG2RAD(45.0f)),
				Vec3(centerX, centerY, max(terrainHeight + 180.0f, hasWater ? waterLevel + 180.0f : terrainHeight + 180.0f)));
			scenarioName = "high terrain / vegetation / far LOD";
			break;
		case 5:
			renderPass = 3;
			fogEnabled = true;
			viewTM.SetRotationXYZ(
				Ang3(DEG2RAD(-5.0f), 0.0f, 0.0f),
				Vec3(centerX, centerY, hasWater ? waterLevel + 6.0f : terrainHeight + 20.0f));
			scenarioName = hasWater
				? "ocean / planar reflection / above water"
				: "planar reflection fallback";
			break;
		case 6:
			renderPass = 4;
			fogEnabled = true;
			viewTM.SetRotationXYZ(
				Ang3(DEG2RAD(-8.0f), 0.0f, DEG2RAD(180.0f)),
				Vec3(centerX, centerY, hasWater ? waterLevel + 4.0f : terrainHeight + 20.0f));
			scenarioName = hasWater
				? "WaterVolume / water planar reflection / shore"
				: "water planar reflection fallback";
			break;
		case 7:
		default:
			fogEnabled = true;
			if (hasWater)
			{
				const float x = terrainSize * 0.08f;
				const float y = terrainSize * 0.08f;
				viewTM.SetRotationXYZ(
					Ang3(DEG2RAD(-4.0f), 0.0f, 0.0f),
					Vec3(x, y, waterLevel - 2.0f));
				scenarioName = "underwater camera / ocean fog / after-water post-process";
			}
			else
			{
				viewTM.SetRotationXYZ(
					Ang3(DEG2RAD(-10.0f), 0.0f, DEG2RAD(225.0f)),
					Vec3(terrainSize * 0.25f, terrainSize * 0.25f, terrainHeight + 20.0f));
				scenarioName = "fogged secondary terrain fallback";
			}
			break;
		}

		if (ICVar* cookPass = gEnv->pConsole->GetCVar("r_ShaderCacheBuilderRenderPass"))
			cookPass->Set(renderPass);
		if (ICVar* fog = gEnv->pConsole->GetCVar("e_Fog"))
			fog->Set(fogEnabled ? 1 : 0);
		viewport->SetViewTM(viewTM);
	}
	else
	{
		static const char* scenarioNames[kLevelCoverageViewCount] =
		{
			"saved main camera / deferred lighting / AA / post-process",
			"saved main camera / fog / volumetrics",
			"terrain / vegetation / depth / shadows heading 0",
			"terrain / vegetation / depth / shadows heading 90",
			"high terrain / vegetation / far LOD",
			"ocean / planar reflection / above water",
			"WaterVolume / water planar reflection / shore",
			"underwater camera / ocean fog / after-water post-process"
		};
		scenarioName = scenarioNames[m_levelScenarioIndex];
	}

	const QString levelName = QFileInfo(m_levelCoverageFiles[m_levelCoverageIndex]).baseName();
	const QString passLabel = QString("sys_spec_full %1 - level %2").arg(specValue).arg(scenarioName);
	m_currentOperation->setText(QString("Level %1/%2: %3 / %4 / frame %5/%6")
	                            .arg(m_levelCoverageIndex + 1).arg(m_levelCoverageFiles.size())
	                            .arg(levelName, passLabel)
	                            .arg(m_levelFrameIndex + 1).arg(kLevelCoverageFramesPerView));
	GetIEditor()->GetViewManager()->UpdateViews();

	// Rendering is scheduled by the viewport update, so origin capture waits for that
	// frame and its streaming requests to reach the renderer before moving the camera.
	QTimer::singleShot(250, this, [this, levelName, passLabel]()
	{
		if (gEnv->pRenderer)
			gEnv->pRenderer->FlushRTCommands(true, true, true);
		CaptureNewShaderOrigins(QString("level:%1").arg(levelName), passLabel);
		++m_levelFrameIndex;
		if (m_levelFrameIndex >= kLevelCoverageFramesPerView)
		{
			m_levelFrameIndex = 0;
			++m_levelScenarioIndex;
		}
		const int completedViews =
			((m_levelCoverageIndex * m_selectedSpecs.size() + m_levelSpecIndex) * kLevelCoverageViewCount)
			+ m_levelScenarioIndex;
		const int completedFrames = completedViews * kLevelCoverageFramesPerView + m_levelFrameIndex;
		const int totalFrames = m_levelCoverageFiles.size() * m_selectedSpecs.size()
			* kLevelCoverageViewCount * kLevelCoverageFramesPerView;
		const int levelBase = m_includeAssetSweep->isChecked() ? 45 : 0;
		const int levelBudget = m_includeAssetSweep->isChecked() ? 15 : 60;
		m_progress->setValue(totalFrames > 0
			? levelBase + (completedFrames * levelBudget / totalFrames)
			: levelBase + levelBudget);
		m_shaderCount->setText(QString::number(CountShaderListLines()));
		ProcessLevelCoverageScenario();
	});
}

void CGlobalShaderCacheBuilderWindow::FinishLevelCoverage()
{
	DestroyCoverageBatch();
	if (!m_originalLevelFile.isEmpty())
	{
		const QString currentLevel = OpenLevelPath();
		if (QDir::cleanPath(currentLevel).compare(QDir::cleanPath(m_originalLevelFile), Qt::CaseInsensitive) != 0)
		{
			Log(QString("Restoring the level that was open before coverage: %1").arg(m_originalLevelFile));
			CCryEditApp::GetInstance()->LoadLevel(m_originalLevelFile.toUtf8().constData());
		}
	}
	if (m_originalViewTMSaved)
	{
		if (CViewport* viewport = GetIEditor()->GetViewManager()->GetGameViewport())
			viewport->SetViewTM(m_originalViewTM);
	}
	FinishCoverage(!m_cancelRequested);
}

void CGlobalShaderCacheBuilderWindow::RestoreRuntimeSettings()
{
	if (!m_runtimeSettingsSaved || !gEnv || !gEnv->pConsole)
		return;

	if (ICVar* capture = gEnv->pConsole->GetCVar("r_ShaderCacheBuilderCapture"))
		capture->Set(m_originalCapture);
	if (ICVar* spec = gEnv->pConsole->GetCVar("sys_spec_full"))
		spec->Set(m_originalSpec);
	if (ICVar* sandboxAsync = gEnv->pConsole->GetCVar("r_SandboxKeepShaderAsyncCompiling"))
		sandboxAsync->Set(m_originalSandboxAsync);
	if (ICVar* shadersAsync = gEnv->pConsole->GetCVar("r_ShadersAsyncCompiling"))
		shadersAsync->Set(m_originalShadersAsync);
	if (ICVar* cookPass = gEnv->pConsole->GetCVar("r_ShaderCacheBuilderRenderPass"))
		cookPass->Set(m_originalCookRenderPass);
	if (ICVar* fog = gEnv->pConsole->GetCVar("e_Fog"))
		fog->Set(m_originalFog);

	if (m_originalViewTMSaved)
	{
		if (CViewport* viewport = GetIEditor()->GetViewManager()->GetGameViewport())
		{
			viewport->SetViewTM(m_originalViewTM);
			if (m_detachedCameraObject && viewport->IsRenderViewport())
			{
				if (CBaseObject* cameraObject = GetIEditor()->GetObjectManager()->FindObject(m_originalCameraObjectId))
					static_cast<CRenderViewport*>(viewport)->SetCameraObject(cameraObject);
			}
		}
	}
	m_originalViewTMSaved = false;
	m_detachedCameraObject = false;
	m_originalCameraObjectId = CryGUID::Null();
	m_runtimeSettingsSaved = false;
}

void CGlobalShaderCacheBuilderWindow::FinishCoverage(bool success)
{
	DestroyCoverageBatch();
	RestoreRuntimeSettings();
	if (gEnv && gEnv->pRenderer)
		gEnv->pRenderer->FlushRTCommands(true, true, true);
	if (!success)
	{
		m_currentOperation->setText(m_cancelRequested ? "Cancelled" : "Discovery failed");
		SetRunning(false);
		return;
	}

	Log(QString("Discovery completed. Shader list now contains %1 exact entries.").arg(CountShaderListLines()));
	if (!m_failedAssetMetadata.isEmpty())
	{
		Log(QString("WARNING: %1 assets could not produce a temporary Perspective entity and will be listed in the report.")
		    .arg(m_failedAssetMetadata.size()));
	}
	StartWorker(false);
}

SGlobalShaderCacheBuildParams CGlobalShaderCacheBuilderWindow::BuildWorkerParams() const
{
	SGlobalShaderCacheBuildParams params;
	const auto* projectManager = gEnv->pSystem->GetIProjectManager();
	params.engineRoot = QDir::cleanPath(QDir::fromNativeSeparators(m_enginePath->text()));
	params.projectRoot = QDir::cleanPath(QDir::fromNativeSeparators(QString::fromLocal8Bit(projectManager->GetCurrentProjectDirectoryAbsolute())));
	params.projectFile = QDir::cleanPath(QDir::fromNativeSeparators(QString::fromLocal8Bit(projectManager->GetProjectFilePath())));
	params.userRoot = GetUserRoot();
	params.scopeName = m_includeAssetSweep->isChecked()
		? QString("Full Project Shader Cook: %1").arg(m_scopeMode->currentText())
		: "Feature-stage Perspective cook";
	params.coverageOriginsPath = m_coverageOriginsPath;
	params.cookSignature = m_globalCookSignature;
	params.renderTarget = m_currentTarget;
	// The first target's promoted cache records the complete canonical list, so later targets compile the same permutations
	// even when incremental discovery skipped unchanged assets in this session.
	if (m_currentTarget != m_primaryTarget)
		params.sourceShaderListPath = QDir::cleanPath(
			params.engineRoot + "/Engine/Shaders/Cache/" + m_primaryTarget + "/GlobalShaderCacheShaderList.txt");
	params.failedCoverageAssets = m_failedAssetMetadata;
	params.coverageAssetCount = static_cast<int>(m_coverageAssets.size());
	params.coverageRenderedAssetProfiles = m_renderedAssetProfiles;
	params.coverageSkippedAssetProfiles = m_skippedUnchangedAssets;
	params.coverageRenderedFeatureProfiles = m_renderedFeatureProfiles;
	params.coverageSkippedFeatureProfiles = m_skippedUnchangedFeatureProfiles;
	params.coverageBatchSize = m_batchSize->value();
	params.coverageLevelCount = m_levelCoverageFiles.size();
	params.coveragePassCount = m_coveragePasses.size() + (m_levelCoverageFiles.size() * m_selectedSpecs.size() * kLevelCoverageViewCount);
	params.coverageFrameCount = static_cast<int>(m_totalCoverageFrames)
		+ (m_levelCoverageFiles.size() * m_selectedSpecs.size() * kLevelCoverageViewCount * kLevelCoverageFramesPerView);
	params.initialCombinationCount = m_initialShaderCount;
	params.finalCombinationCount = CountShaderListLines();
	char engineBuild[64] = {};
	gEnv->pSystem->GetFileVersion().ToString(engineBuild);
	params.engineBuild = QString::fromLocal8Bit(engineBuild);
	if (m_profileHigh->isChecked() && m_profileVeryHigh->isChecked())
	{
		params.profileName = "sys_spec_full 3 + 4";
		params.sysSpec = 4;
	}
	else if (m_profileVeryHigh->isChecked())
	{
		params.profileName = "sys_spec_full 4";
		params.sysSpec = 4;
	}
	else if (m_profileHigh->isChecked())
	{
		params.profileName = "sys_spec_full 3";
		params.sysSpec = 3;
	}
	else
	{
		ICVar* spec = gEnv->pConsole->GetCVar("sys_spec_full");
		params.sysSpec = spec ? spec->GetIVal() : 4;
		params.profileName = QString("current (sys_spec_full %1)").arg(params.sysSpec);
	}
	return params;
}

void CGlobalShaderCacheBuilderWindow::StartWorker(bool verify)
{
	m_currentWorkerVerify = verify;
	// Code Modification - Shader Cache Builder Render Targets: Run one worker per selected renderer, in order.
	if (m_targetQueue.isEmpty())
		BuildTargetQueue();
	m_currentTarget = m_targetQueue.takeFirst();
	Log(QString("--- %1 cache (%2 of %3) ---").arg(m_currentTarget == "D3D12" ? "DX12" : "DX11").arg(m_targetIndex + 1).arg(m_targetCount));
	// End of Code Modification - Shader Cache Builder Render Targets
	m_workerThread = new QThread(this);
	m_worker = new CGlobalShaderCacheBuilderWorker(BuildWorkerParams());
	m_worker->moveToThread(m_workerThread);

	connect(m_workerThread, &QThread::started, m_worker, verify ? &CGlobalShaderCacheBuilderWorker::Verify : &CGlobalShaderCacheBuilderWorker::Build);
	connect(m_worker, &CGlobalShaderCacheBuilderWorker::Log, this, &CGlobalShaderCacheBuilderWindow::OnWorkerLog);
	connect(m_worker, &CGlobalShaderCacheBuilderWorker::Progress, this, &CGlobalShaderCacheBuilderWindow::OnWorkerProgress);
	connect(m_worker, &CGlobalShaderCacheBuilderWorker::Finished, this, &CGlobalShaderCacheBuilderWindow::OnWorkerFinished);
	connect(m_worker, &CGlobalShaderCacheBuilderWorker::Finished, m_workerThread, &QThread::quit);
	connect(m_workerThread, &QThread::finished, m_worker, &QObject::deleteLater);
	connect(m_workerThread, &QThread::finished, m_workerThread, &QObject::deleteLater);
	m_workerThread->start();
}

void CGlobalShaderCacheBuilderWindow::OnVerifyClicked()
{
	QString error;
	if (!ValidateConfiguration(error, true))
	{
		QMessageBox::warning(this, "Shader Cache Builder", error);
		return;
	}

	m_log->clear();
	m_cancelRequested = false;
	BuildTargetQueue();
	SetRunning(true);
	m_currentOperation->setText("Starting read-only release verification");
	StartWorker(true);
}

void CGlobalShaderCacheBuilderWindow::OnCancelClicked()
{
	m_cancelRequested = true;
	if (m_coverageCancelToken)
		m_coverageCancelToken->store(true);
	m_currentOperation->setText("Cancellation requested; waiting for the current warmup step to finish");
	if (m_worker)
		m_worker->RequestCancel();
}

void CGlobalShaderCacheBuilderWindow::OnClearTemporaryClicked()
{
	const QString engineRoot = QDir::cleanPath(QDir::fromNativeSeparators(m_enginePath->text()));
	const QString expectedParent = QDir::cleanPath(engineRoot + "/Engine/Shaders/Cache/");
	// Code Modification - Shader Cache Builder Render Targets: Both renderers stage their cache in a .building folder.
	QStringList existing;
	for (const char* folder : { "D3D11", "D3D12" })
	{
		const QString temporaryPath = QDir::cleanPath(engineRoot + "/Engine/Shaders/Cache/" + folder + ".building");
		if (!temporaryPath.startsWith(expectedParent, Qt::CaseInsensitive))
		{
			QMessageBox::critical(this, "Shader Cache Builder", "The temporary cache path failed its safety check.");
			return;
		}
		if (QDir(temporaryPath).exists())
			existing.push_back(temporaryPath);
	}
	if (existing.isEmpty())
	{
		Log("There is no temporary .building cache to clear.");
		return;
	}
	QStringList nativePaths;
	for (const QString& path : existing)
		nativePaths.push_back(QDir::toNativeSeparators(path));
	if (QMessageBox::question(this, "Clear Temporary Build Data",
	                         QString("Remove only these recoverable staging directories?\n\n%1").arg(nativePaths.join("\n")))
	    != QMessageBox::Yes)
	{
		return;
	}
	for (const QString& temporaryPath : existing)
	{
		if (QDir(temporaryPath).removeRecursively())
			Log(QString("Removed temporary build data: %1").arg(temporaryPath));
		else
			Log(QString("ERROR: Could not remove temporary build data: %1").arg(temporaryPath));
	}
	// End of Code Modification - Shader Cache Builder Render Targets
}

void CGlobalShaderCacheBuilderWindow::OnOpenReportClicked()
{
	if (!m_lastReportPath.isEmpty())
		QDesktopServices::openUrl(QUrl::fromLocalFile(m_lastReportPath));
}

void CGlobalShaderCacheBuilderWindow::OnWorkerLog(const QString& message)
{
	Log(message);
}

void CGlobalShaderCacheBuilderWindow::OnWorkerProgress(int percent, const QString& status)
{
	// Discovery owns 0-60%; compile/stage/promotion owns the remaining 40%.
	// Code Modification - Shader Cache Builder Render Targets: Selected renderers share the compile/verify range equally.
	const int targetCount = qMax(1, m_targetCount);
	const int mappedPercent = m_currentWorkerVerify
		? (m_targetIndex * 100 + percent) / targetCount
		: 60 + ((m_targetIndex * 100 + percent) * 40 / 100) / targetCount;
	// End of Code Modification - Shader Cache Builder Render Targets
	m_progress->setValue(mappedPercent);
	m_currentOperation->setText(status);
}

void CGlobalShaderCacheBuilderWindow::OnWorkerFinished(bool success, const QString& reportPath)
{
	// Code Modification - Shader Cache Builder Render Targets: Continue with the next renderer; a failure stops the queue.
	if (success && !m_currentWorkerVerify && m_currentTarget == m_primaryTarget)
	{
		SaveCoverageState();
		Log(QString("Saved incremental cook state; skipped %1 unchanged asset/profile and %2 unchanged feature/level profile entries.")
		    .arg(m_skippedUnchangedAssets)
		    .arg(m_skippedUnchangedFeatureProfiles));
	}
	m_lastReportPath = reportPath;
	m_openReport->setEnabled(QFileInfo::exists(reportPath));
	if (success && !m_targetQueue.isEmpty())
	{
		Log(QString("Report: %1").arg(QDir::toNativeSeparators(reportPath)));
		++m_targetIndex;
		m_worker = nullptr;
		m_workerThread = nullptr;
		StartWorker(m_currentWorkerVerify);
		return;
	}
	m_targetQueue.clear();
	// End of Code Modification - Shader Cache Builder Render Targets
	m_currentOperation->setText(success ? "Completed successfully" : (m_cancelRequested ? "Cancelled" : "Failed; inspect the report"));
	m_progress->setValue(success ? 100 : m_progress->value());
	Log(QString("Report: %1").arg(QDir::toNativeSeparators(reportPath)));
	m_worker = nullptr;
	m_workerThread = nullptr;
	m_coveragePasses.clear();
	SetRunning(false);
}

void CGlobalShaderCacheBuilderWindow::SetRunning(bool running)
{
	m_running = running;
	m_build->setEnabled(!running);
	m_verify->setEnabled(!running);
	m_clearTemporary->setEnabled(!running);
	m_cancel->setEnabled(running);
	m_includeAssetSweep->setEnabled(!running);
	const bool assetSweepEnabled = !running && m_includeAssetSweep->isChecked();
	m_scopeMode->setEnabled(assetSweepEnabled);
	m_scopeFolder->setEnabled(assetSweepEnabled && m_scopeMode->currentData().toInt() == 1);
	m_browseScope->setEnabled(assetSweepEnabled && m_scopeMode->currentData().toInt() == 1);
	m_chooseAssets->setEnabled(assetSweepEnabled && m_scopeMode->currentData().toInt() == 2);
	m_batchSize->setEnabled(assetSweepEnabled);
	m_includeLevels->setEnabled(!running);
	m_levelList->setEnabled(!running && m_includeLevels->isChecked());
	m_chooseLevels->setEnabled(!running && m_includeLevels->isChecked());
	m_selectAllLevels->setEnabled(!running && m_includeLevels->isChecked());
	m_clearLevels->setEnabled(!running && m_includeLevels->isChecked());
	m_alsoOtherTarget->setEnabled(!running);
	m_profileCurrent->setEnabled(!running);
	m_profileHigh->setEnabled(!running);
	m_profileVeryHigh->setEnabled(!running);
}

void CGlobalShaderCacheBuilderWindow::Log(const QString& message)
{
	m_log->appendPlainText(QString("[%1] %2").arg(QDateTime::currentDateTime().toString("hh:mm:ss"), message));
}

void CGlobalShaderCacheBuilderWindow::SaveSettings()
{
	// Code Modification - Shader Cache Builder Defaults: Keep explicit choices intact when loading a project.
	if (m_loadingSettings)
		return;

	QSettings settings(kSettingsOrganization, kSettingsApplication);
	settings.beginGroup(kSettingsGroup);
	settings.setValue("WorkflowVersion", 4);
	settings.setValue("ScopeMode", m_scopeMode ? m_scopeMode->currentData() : 0);
	settings.setValue("ScopeFolder", m_scopeFolder ? m_scopeFolder->text() : QString());
	settings.setValue("SelectedAssets", m_selectedAssetMetadata);
	settings.setValue("IncludeAssetSweep", m_includeAssetSweep && m_includeAssetSweep->isChecked());
	settings.setValue("BatchSize", m_batchSize->value());
	settings.setValue("IncludeLevels", m_includeLevels && m_includeLevels->isChecked());
	settings.setValue(ProjectLevelSelectionKey(m_projectPath->text()), m_selectedLevelFiles);
	// End of Code Modification - Shader Cache Builder Defaults
	settings.setValue("AlsoOtherRenderTarget", m_alsoOtherTarget && m_alsoOtherTarget->isChecked());
	settings.setValue("ProfileCurrent", m_profileCurrent && m_profileCurrent->isChecked());
	settings.setValue("ProfileHigh", m_profileHigh && m_profileHigh->isChecked());
	settings.setValue("ProfileVeryHigh", m_profileVeryHigh && m_profileVeryHigh->isChecked());
	settings.endGroup();
}

void CGlobalShaderCacheBuilderWindow::LoadSettings()
{
	// Code Modification - Shader Cache Builder Defaults: Apply the requested preset on first open or when upgrading pre-preset settings.
	const QScopedValueRollback<bool> loading(m_loadingSettings, true);
	QSettings settings(kSettingsOrganization, kSettingsApplication);
	settings.beginGroup(kSettingsGroup);
	const int workflowVersion = settings.value("WorkflowVersion", 0).toInt();
	const bool restorePreset = workflowVersion >= 4;
	const int scopeValue = restorePreset ? settings.value("ScopeMode", 0).toInt() : 0;
	const int scopeIndex = m_scopeMode->findData(scopeValue);
	m_scopeMode->setCurrentIndex(scopeIndex >= 0 ? scopeIndex : 0);
	m_scopeFolder->setText(settings.value("ScopeFolder").toString());
	m_selectedAssetMetadata = settings.value("SelectedAssets").toStringList();
	m_includeAssetSweep->setChecked(!restorePreset || settings.value("IncludeAssetSweep", true).toBool());
	m_batchSize->setValue(restorePreset ? settings.value("BatchSize", m_batchSize->maximum()).toInt() : m_batchSize->maximum());
	const QString selectionKey = ProjectLevelSelectionKey(m_projectPath->text());
	m_selectedLevelFiles = settings.value(selectionKey).toStringList();
	m_includeLevels->setChecked(!restorePreset || settings.value("IncludeLevels", true).toBool());
	PopulateLevelList(!restorePreset || !settings.contains(selectionKey));
	// End of Code Modification - Shader Cache Builder Defaults
	m_alsoOtherTarget->setChecked(settings.value("AlsoOtherRenderTarget", true).toBool());
	m_profileCurrent->setChecked(settings.value("ProfileCurrent", true).toBool());
	m_profileHigh->setChecked(settings.value("ProfileHigh", true).toBool());
	m_profileVeryHigh->setChecked(settings.value("ProfileVeryHigh", true).toBool());
	settings.endGroup();

	const bool assetSweepEnabled = m_includeAssetSweep->isChecked();
	const bool folderMode = assetSweepEnabled && m_scopeMode->currentData().toInt() == 1;
	const bool assetMode = m_scopeMode->currentData().toInt() == 2;
	m_scopeMode->setEnabled(assetSweepEnabled);
	m_scopeFolder->setEnabled(folderMode);
	m_browseScope->setEnabled(folderMode);
	m_browseScope->setVisible(!assetMode);
	m_chooseAssets->setVisible(assetMode);
	m_chooseAssets->setEnabled(assetSweepEnabled && assetMode);
	m_batchSize->setEnabled(assetSweepEnabled);
	m_levelList->setEnabled(m_includeLevels->isChecked());
	m_chooseLevels->setEnabled(m_includeLevels->isChecked());
	m_selectAllLevels->setEnabled(m_includeLevels->isChecked());
	m_clearLevels->setEnabled(m_includeLevels->isChecked());
	m_scopeFolder->setPlaceholderText(assetMode
		? QString("%1 assets selected").arg(m_selectedAssetMetadata.size())
		: "Relative folder inside the project asset root");
}
