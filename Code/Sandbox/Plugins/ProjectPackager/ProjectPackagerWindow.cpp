// Copyright 2026 Mazabodo. Custom addition to CRYENGINE 5.7.1, shared with the CRYENGINE community.
// Anyone interested is welcome to use and improve it.
// ProjectPackager — Sandbox Qt Window Implementation

#include "StdAfx.h"
#include "ProjectPackagerWindow.h"

#include <QBoxLayout>
#include <QCheckBox>
#include <QComboBox>
#include <QDateTime>
#include <QDir>
#include <QDirIterator>
#include <QFileDialog>
#include <QFileInfo>
#include <QGroupBox>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QPlainTextEdit>
#include <QProgressBar>
#include <QPushButton>
#include <QSettings>
#include <QTabBar>
#include <QTabWidget>
#include <QThread>
#include <QTimer>
#include <QRegExp>
#include <CryString/CryPath.h>
#include <CrySystem/File/ICryPak.h>
#include <CrySystem/ISystem.h>
#include <CrySystem/IProjectManager.h>

// ---- QSettings key constants ----
namespace Keys
{
static const char* kOrg     = "Crytek";
static const char* kApp     = "CRYENGINE";
static const char* kGroup   = "ProjectPackager";

static const char* kJobClean       = "JobClean";
static const char* kJobPrepare     = "JobPrepare";
static const char* kJobPack        = "JobPack";
static const char* kJobEncrypt     = "JobEncrypt";
static const char* kJobBuild       = "JobBuild";
static const char* kTexReduce = "TextureReduceLevel";
static const char* kBinaryConfiguration = "BinaryConfiguration";
static const char* kCompPfx   = "Compress_";
static const char* kLevels    = "CheckedLevels";
}

namespace
{
// Code Modification - Project Packager Checklist: Match the clickable area to the full compression row.
class CCompressionCheckBox final : public QCheckBox
{
public:
	using QCheckBox::QCheckBox;

protected:
	bool hitButton(const QPoint& position) const override
	{
		return rect().contains(position);
	}
};
// End of Code Modification - Project Packager Checklist

// Code Modification - Project Packager: Match the active descriptor even when the root was browsed manually.
bool IsActiveProjectDirectory(const QString& directory, const Cry::IProjectManager& project)
{
	const QString activeDirectory = QString::fromUtf8(project.GetCurrentProjectDirectoryAbsolute());
	return !directory.isEmpty() && !activeDirectory.isEmpty() && QDir(directory) == QDir(activeDirectory);
}
// End of Code Modification - Project Packager
}

// -------------------------------------------------------------------------
CProjectPackagerWindow::CProjectPackagerWindow(QWidget* pParent)
	: CDockableEditor(pParent)
{
	m_updatingUI = true;
	BuildUI();
	LoadSettings();
	CheckEncryptionKey();
	m_updatingUI = false;

	// Detect keys provisioned while the panel is open.
	m_keyMonitor = new QTimer(this);
	m_keyMonitor->setInterval(2000);
	connect(m_keyMonitor, &QTimer::timeout, this, &CProjectPackagerWindow::OnKeyMonitorTick);
	m_keyMonitor->start();
}

CProjectPackagerWindow::~CProjectPackagerWindow()
{
	if (m_workerThread && m_workerThread->isRunning())
	{
		if (m_worker)
			m_worker->RequestCancel();
		m_workerThread->quit();
		// Code Modification - Project Packager: Wait for cancellation before destroying the worker thread.
		m_workerThread->wait();
	}
}

// Code Modification - UI Menu Bar: Let the docking framework hide its menu button in classic mode.
QMenu* CProjectPackagerWindow::GetPaneMenu() const
{
	return IsSandboxClassicUiEnabled() ? nullptr : CDockableEditor::GetPaneMenu();
}
// End of Code Modification - UI Menu Bar

// -------------------------------------------------------------------------
// Build the Sandbox packaging panel.
// -------------------------------------------------------------------------
void CProjectPackagerWindow::BuildUI()
{
	QWidget* root = new QWidget(this);
	QVBoxLayout* vMain = new QVBoxLayout(root);
	vMain->setContentsMargins(8, 8, 8, 8);
	vMain->setSpacing(8);

	// Code Modification - Project Packager Directories: Keep both paths aligned and put their explanations in tooltips.
	auto* directories = new QGroupBox("Directories", root);
	directories->setObjectName("packagerDirectories");
	auto* directoryLayout = new QGridLayout(directories);
	directoryLayout->setContentsMargins(10, 10, 10, 8);
	directoryLayout->setHorizontalSpacing(8);
	directoryLayout->setVerticalSpacing(5);
	directoryLayout->setColumnStretch(1, 1);
	vMain->addWidget(directories);

	const auto addDirectory = [this, directories, directoryLayout](int row, const QString& name,
		const QString& tooltip, const QString& objectName, void (CProjectPackagerWindow::*browse)())
	{
		auto* label = new QLabel(name, directories);
		auto* path = new QLineEdit(directories);
		auto* button = new QPushButton("Browse...", directories);
		label->setBuddy(path);
		label->setToolTip(tooltip);
		path->setObjectName(objectName);
		path->setToolTip(tooltip);
		path->setFixedHeight(22);
		button->setToolTip(tooltip);
		button->setFixedSize(80, 22);
		directoryLayout->addWidget(label, row, 0);
		directoryLayout->addWidget(path, row, 1);
		directoryLayout->addWidget(button, row, 2);
		connect(button, &QPushButton::clicked, this, browse);
		connect(path, &QLineEdit::textChanged, this, &CProjectPackagerWindow::OnSettingChanged);
		return path;
	};
	m_projectPath = addDirectory(0, "Project root:", "Directory containing the project descriptor, assets and binaries.",
		"projectPath", &CProjectPackagerWindow::OnBrowseProjectFolder);
	m_enginePath = addDirectory(1, "Engine root:", "CRYENGINE installation containing the Resource Compiler, engine assets and binaries.",
		"enginePath", &CProjectPackagerWindow::OnBrowseEngineFolder);
	// End of Code Modification - Project Packager Directories

	// Code Modification - Project Packager: Group the existing settings into the four tabs in the visual reference.
	m_settingsTabs = new QTabWidget(root);
	m_settingsTabs->setObjectName("packagerSettings");
	m_settingsTabs->setDocumentMode(true);
	m_settingsTabs->tabBar()->setDrawBase(false);
	m_settingsTabs->setStyleSheet(QStringLiteral(
		"QTabWidget#packagerSettings::pane { border: 0; }"
		"QTabWidget#packagerSettings QTabBar::tab { margin: 0; margin-right: 1px; padding: 0 12px; }"
		"QTabWidget#packagerSettings QTabBar::tab:selected { background: #61acec; }"
		"QTabWidget#packagerSettings QListWidget { background: #232323; border: 0; }"
		"QTabWidget#packagerSettings QListWidget::item:hover:!selected { background: #565656; }"));
	vMain->addWidget(m_settingsTabs);

	const auto addTab = [this](const QString& name)
	{
		auto* page = new QWidget(m_settingsTabs);
		auto* layout = new QVBoxLayout(page);
		layout->setContentsMargins(2, 8, 2, 0);
		layout->setSpacing(6);
		m_settingsTabs->addTab(page, name);
		return layout;
	};

	auto* jobs = addTab("Jobs");
	const auto addJob = [this, jobs](const QString& name, const QString& tooltip, bool checked)
	{
		auto* check = new QCheckBox(name, jobs->parentWidget());
		check->setMinimumHeight(26);
		check->setToolTip(tooltip);
		check->setChecked(checked);
		jobs->addWidget(check);
		connect(check, &QCheckBox::stateChanged, this, &CProjectPackagerWindow::OnSettingChanged);
		return check;
	};
	jobs->setSpacing(0);
	m_chkClean = addJob("Clean Dirs", "Remove _RELEASE_ and the previous intermediate output.", true);
	m_chkPrepare = addJob("Asset Preparing", "Convert assets with the Resource Compiler.", true);
	m_chkPack = addJob("Asset Packing", "Create PAKs and include the selected exported levels.", true);
	m_chkEncrypt = addJob("Encrypt (.pak)", "Encrypt PAKs with PakEncrypt and a key compatible with the runtime.", false);
	m_chkEncrypt->setEnabled(false);
	m_chkBuild = addJob("Copy Binaries", "Copy compiled binaries, settings and the existing shader cache.", true);
	jobs->addStretch();

	auto* build = addTab("Build Configuration");
	auto* options = new QGridLayout();
	options->setHorizontalSpacing(14);
	options->setVerticalSpacing(8);
	build->addLayout(options);
	build->addStretch();
	const auto addOption = [this, options, build](int row, const QString& name, const QString& tooltip,
		const QStringList& values)
	{
		auto* label = new QLabel(name, build->parentWidget());
		auto* combo = new QComboBox(build->parentWidget());
		label->setBuddy(combo);
		label->setToolTip(tooltip);
		combo->setToolTip(tooltip);
		combo->setMinimumWidth(230);
		combo->addItems(values);
		options->addWidget(label, row, 0);
		options->addWidget(combo, row, 1);
		connect(combo, qOverload<int>(&QComboBox::currentIndexChanged), this, &CProjectPackagerWindow::OnSettingChanged);
		return combo;
	};
	m_cmbBinaryConfiguration = addOption(0, "Binaries:", "Select the previously compiled Profile or Release binaries.",
		{ "Profile", "Release" });
	m_cmbTexReduce = addOption(1, "Texture Reduction:", "Reduce texture resolution when Asset Preparing is selected.",
		{ "0 - No Reduction", "1 - Reduce by Half (1/2)", "2 - Reduce to Quarter (1/4)", "3 - Reduce to Eighth (1/8)" });
	options->setColumnStretch(2, 1);

	// Code Modification - Project Packager Compression: Use the Sandbox checkbox appearance and keep the entire category row interactive.
	auto* compression = addTab("Pak Compression (0)");
	compression->parentWidget()->setObjectName("packagerCompression");
	compression->setSpacing(0);
	const QString compressionTip = "Enable compression for individual categories. Large PAKs can be split into parts.";
	m_settingsTabs->setTabToolTip(2, compressionTip);
	const struct
	{
		const char* name;
		bool SPackagingParams::*flag;
	} categories[] = {
		{ "Textures", &SPackagingParams::compressTextures },
		{ "GameData", &SPackagingParams::compressGameData },
		{ "Objects", &SPackagingParams::compressObjects },
		{ "Animations", &SPackagingParams::compressAnimations },
		{ "Audio", &SPackagingParams::compressAudio },
		{ "GeomCaches", &SPackagingParams::compressGeomCaches },
		{ "Videos", &SPackagingParams::compressVideos }
	};
	for (const auto& category : categories)
	{
		auto* checkBox = new CCompressionCheckBox(category.name, compression->parentWidget());
		checkBox->setMinimumHeight(26);
		checkBox->setCursor(Qt::PointingHandCursor);
		checkBox->setToolTip(compressionTip);
		checkBox->setStyleSheet(QStringLiteral(
			"QCheckBox:hover, QCheckBox:focus { background: #565656; color: #f2f2f2; }"));
		compression->addWidget(checkBox);
		connect(checkBox, &QCheckBox::toggled, this, &CProjectPackagerWindow::OnSettingChanged);
		m_compressionOptions.append({ checkBox, category.flag });
	}
	compression->addStretch();
	// End of Code Modification - Project Packager Compression

	auto* levels = addTab("Levels (0)");
	auto* levelActions = new QHBoxLayout();
	m_btnRefresh = new QPushButton("Refresh", levels->parentWidget());
	m_btnRefresh->setFixedWidth(70);
	m_btnRefresh->setToolTip("Rescan the selected project for levels.");
	levelActions->addWidget(m_btnRefresh);
	levelActions->addWidget(new QLabel("Detected Levels (check to pack/encrypt):", levels->parentWidget()));
	levelActions->addStretch();
	levels->addLayout(levelActions);
	m_lstLevels = new QListWidget(levels->parentWidget());
	m_lstLevels->setObjectName("packagerLevels");
	m_lstLevels->setFixedHeight(112);
	// Code Modification - Project Packager Levels: Let users scroll long level paths without truncating them.
	m_lstLevels->setHorizontalScrollBarPolicy(Qt::ScrollBarAsNeeded);
	m_lstLevels->setVerticalScrollBarPolicy(Qt::ScrollBarAsNeeded);
	m_lstLevels->setTextElideMode(Qt::ElideNone);
	m_lstLevels->setHorizontalScrollMode(QAbstractItemView::ScrollPerPixel);
	m_lstLevels->setVerticalScrollMode(QAbstractItemView::ScrollPerPixel);
	// End of Code Modification - Project Packager Levels
	levels->addWidget(m_lstLevels, 1);
	connect(m_btnRefresh, &QPushButton::clicked, this, &CProjectPackagerWindow::OnRefreshLevels);
	connect(m_lstLevels, &QListWidget::itemChanged, this, &CProjectPackagerWindow::OnSettingChanged);

	// Code Modification - Project Packager Layout: Give the console the height not needed by the selected tab.
	const auto fitTab = [this](int index)
	{
		const QWidget* page = m_settingsTabs->widget(index);
		if (page)
			m_settingsTabs->setFixedHeight(m_settingsTabs->tabBar()->sizeHint().height() + page->layout()->sizeHint().height() + 2);
	};
	connect(m_settingsTabs, &QTabWidget::currentChanged, this, fitTab);
	fitTab(m_settingsTabs->currentIndex());
	// End of Code Modification - Project Packager Layout
	// End of Code Modification - Project Packager

	// ---- Run / Cancel ----
	{
		auto* row = new QHBoxLayout();
		m_btnRun = new QPushButton("RUN SELECTED JOBS", root);
		m_btnRun->setObjectName("btnRun");
		QFont bf = m_btnRun->font();
		bf.setBold(true);
		m_btnRun->setFont(bf);
		m_btnRun->setFixedHeight(36);

		m_btnCancel = new QPushButton("STOP / CANCEL", root);
		m_btnCancel->setObjectName("btnCancel");
		m_btnCancel->setFont(bf);
		m_btnCancel->setFixedWidth(140);
		m_btnCancel->setFixedHeight(36);
		m_btnCancel->setEnabled(false);

		row->addWidget(m_btnRun, 1);
		row->addWidget(m_btnCancel);
		vMain->addLayout(row);

		connect(m_btnRun,    &QPushButton::clicked, this, &CProjectPackagerWindow::OnRunClicked);
		connect(m_btnCancel, &QPushButton::clicked, this, &CProjectPackagerWindow::OnCancelClicked);
	}

	// ---- Status + Progress ----
	{
		m_lblStatus = new QLabel("Status: Idle", root);
		QFont sf = m_lblStatus->font();
		sf.setBold(true);
		m_lblStatus->setFont(sf);
		vMain->addWidget(m_lblStatus);

		m_progressBar = new QProgressBar(root);
		m_progressBar->setRange(0, 100);
		m_progressBar->setValue(0);
		vMain->addWidget(m_progressBar);
	}

	// ---- Log console ----
	{
		m_logConsole = new QPlainTextEdit(root);
		m_logConsole->setReadOnly(true);
		// Code Modification - Project Packager Log: Keep timestamps and paths on one visual line.
		m_logConsole->setLineWrapMode(QPlainTextEdit::NoWrap);
		m_logConsole->setObjectName("logConsole");
		m_logConsole->setMinimumHeight(190);
		ApplyLogStyle();
		vMain->addWidget(m_logConsole, 1);
	}

	SetContent(root);
}

void CProjectPackagerWindow::ApplyLogStyle()
{
	m_logConsole->setStyleSheet(
	    "QPlainTextEdit#logConsole {"
	    "  background-color: #0d0d0d;"
	    "  color: #39ff14;"
	    "  font-family: Consolas, 'Courier New', monospace;"
	    "  font-size: 11px;"
	    "}");
}

// -------------------------------------------------------------------------
// QSettings helpers — Organisation:"Crytek" App:"CRYENGINE" IniFormat
// Qt automatically resolves to %AppData%\Crytek\CRYENGINE\CRYENGINE.ini
// -------------------------------------------------------------------------
// QSettings: use direct construction at each call site (copy constructor is deleted).

void CProjectPackagerWindow::SaveSettings()
{
	if (m_updatingUI) return;

	QSettings s(QSettings::IniFormat, QSettings::UserScope, Keys::kOrg, Keys::kApp);
	s.beginGroup(Keys::kGroup);

	s.setValue(Keys::kJobClean,       m_chkClean->isChecked());
	s.setValue(Keys::kJobPrepare,     m_chkPrepare->isChecked());
	s.setValue(Keys::kJobPack,        m_chkPack->isChecked());
	s.setValue(Keys::kJobEncrypt,     m_chkEncrypt->isChecked());
	s.setValue(Keys::kJobBuild,       m_chkBuild->isChecked());
	s.setValue(Keys::kTexReduce,      m_cmbTexReduce->currentIndex());
	s.setValue(Keys::kBinaryConfiguration, m_cmbBinaryConfiguration->currentIndex());

	// Code Modification - Project Packager Compression: Keep the existing preference keys.
	for (const SCompressionOption& option : m_compressionOptions)
		s.setValue(QString(Keys::kCompPfx) + option.checkBox->text(), option.checkBox->isChecked());

	QStringList checkedLevels;
	for (int i = 0; i < m_lstLevels->count(); ++i)
	{
		QListWidgetItem* item = m_lstLevels->item(i);
		if (item->checkState() == Qt::Checked)
			checkedLevels << item->text();
	}
	s.setValue(Keys::kLevels, checkedLevels.join(";"));

	s.endGroup();
	s.sync();
}

void CProjectPackagerWindow::LoadSettings()
{
	QSettings s(QSettings::IniFormat, QSettings::UserScope, Keys::kOrg, Keys::kApp);
	s.beginGroup(Keys::kGroup);

	// Code Modification - Project Packager: The Sandbox session owns these paths. Shared preferences must not override them.
	const auto* project = gEnv->pSystem->GetIProjectManager();
	m_projectPath->setText(QDir::fromNativeSeparators(QString::fromUtf8(project->GetCurrentProjectDirectoryAbsolute())));
	m_enginePath->setText(QDir::fromNativeSeparators(QString::fromUtf8(PathUtil::GetEnginePath().c_str())));
	// End of Code Modification - Project Packager
	if (s.contains(Keys::kJobClean))
		m_chkClean->setChecked(s.value(Keys::kJobClean, true).toBool());
	if (s.contains(Keys::kJobPrepare))
		m_chkPrepare->setChecked(s.value(Keys::kJobPrepare, true).toBool());
	if (s.contains(Keys::kJobPack))
		m_chkPack->setChecked(s.value(Keys::kJobPack, true).toBool());
	if (s.contains(Keys::kJobEncrypt))
		m_chkEncrypt->setChecked(s.value(Keys::kJobEncrypt, false).toBool());
	if (s.contains(Keys::kJobBuild))
		m_chkBuild->setChecked(s.value(Keys::kJobBuild, true).toBool());
	if (s.contains(Keys::kTexReduce))
		m_cmbTexReduce->setCurrentIndex(s.value(Keys::kTexReduce, 0).toInt());
	if (s.contains(Keys::kBinaryConfiguration))
		m_cmbBinaryConfiguration->setCurrentIndex(s.value(Keys::kBinaryConfiguration, 0).toInt());

	// Code Modification - Project Packager Compression: Restore checkboxes saved by the previous list layout.
	for (const SCompressionOption& option : m_compressionOptions)
		option.checkBox->setChecked(s.value(QString(Keys::kCompPfx) + option.checkBox->text(), false).toBool());
	// Populate levels first, then restore which ones were checked
	PopulateLevelsList();

	if (s.contains(Keys::kLevels))
	{
		QStringList saved = s.value(Keys::kLevels).toString().split(";", QString::SkipEmptyParts);
		QSet<QString> savedSet = QSet<QString>::fromList(saved);
		for (int i = 0; i < m_lstLevels->count(); ++i)
		{
			QListWidgetItem* item = m_lstLevels->item(i);
			item->setCheckState(savedSet.contains(item->text()) ? Qt::Checked : Qt::Unchecked);
		}
	}

	s.endGroup();
}

// -------------------------------------------------------------------------
// Code Modification - Project Packager: Show selected category and level counts even when their tabs are closed.
void CProjectPackagerWindow::UpdateSelectionCounts()
{
	int compressionCount = 0;
	for (const SCompressionOption& option : m_compressionOptions)
		compressionCount += option.checkBox->isChecked();

	int levelCount = 0;
	for (int index = 0; index < m_lstLevels->count(); ++index)
		levelCount += m_lstLevels->item(index)->checkState() == Qt::Checked;

	m_settingsTabs->setTabText(2, QString("Pak Compression (%1)").arg(compressionCount));
	m_settingsTabs->setTabText(3, QString("Levels (%1)").arg(levelCount));
}
// End of Code Modification - Project Packager

void CProjectPackagerWindow::OnSettingChanged()
{
	UpdateSelectionCounts();
	if (m_updatingUI) return;

	// Trigger level refresh when project path changes
	if (sender() == m_projectPath)
	{
		m_updatingUI = true;
		PopulateLevelsList();
		m_updatingUI = false;
	}
	if (sender() == m_enginePath)
		CheckEncryptionKey();

	SaveSettings();
}

// -------------------------------------------------------------------------
// Browse buttons
// -------------------------------------------------------------------------
void CProjectPackagerWindow::OnBrowseProjectFolder()
{
	QString dir = QFileDialog::getExistingDirectory(this, "Select Project Root Folder",
	                                                 m_projectPath->text());
	if (!dir.isEmpty())
	{
		m_projectPath->setText(dir);
		PopulateLevelsList();
		SaveSettings();
	}
}

void CProjectPackagerWindow::OnBrowseEngineFolder()
{
	QString dir = QFileDialog::getExistingDirectory(this, "Select Engine Root Folder",
	                                                 m_enginePath->text());
	if (!dir.isEmpty())
	{
		m_enginePath->setText(dir);
		CheckEncryptionKey();
		SaveSettings();
	}
}

void CProjectPackagerWindow::OnRefreshLevels()
{
	PopulateLevelsList();
}

// -------------------------------------------------------------------------
// Discover exported and editable levels.
// -------------------------------------------------------------------------
void CProjectPackagerWindow::PopulateLevelsList()
{
	if (!m_lstLevels) return;

	// Remember which were checked
	QSet<QString> prevChecked;
	for (int i = 0; i < m_lstLevels->count(); ++i)
	{
		QListWidgetItem* it = m_lstLevels->item(i);
		if (it->checkState() == Qt::Checked)
			prevChecked.insert(it->text());
	}

	m_lstLevels->clear();
	UpdateSelectionCounts();

	QString projDir = m_projectPath->text();
	if (projDir.isEmpty()) return;

	// Code Modification - Project Packager: Use the same active project's assets for level discovery and packaging.
	const auto* project = gEnv->pSystem->GetIProjectManager();
	const QString assetDirectory = IsActiveProjectDirectory(projDir, *project)
		? QString::fromUtf8(project->GetCurrentAssetDirectoryAbsolute())
		: QDir(projDir).filePath(GetGameFolderName(projDir));
	if (assetDirectory.isEmpty())
		return;
	const QString levelsDir = QDir::fromNativeSeparators(QDir(assetDirectory).filePath("Levels"));
	// End of Code Modification - Project Packager
	QDir ld(levelsDir);
	if (!ld.exists()) return;

	QDirIterator it(levelsDir, QDir::Dirs | QDir::NoDotAndDotDot, QDirIterator::Subdirectories);
	while (it.hasNext())
	{
		it.next();
		QString folderName = it.fileName();

		// Skip helper and editor directories.
		if (folderName.compare("_tmpResize", Qt::CaseInsensitive) == 0 ||
		    folderName.compare("Layers",     Qt::CaseInsensitive) == 0 ||
		    folderName.compare("leveldata",  Qt::CaseInsensitive) == 0 ||
		    folderName.startsWith("~") || folderName.startsWith("_"))
			continue;

		QString absDir = it.filePath();
		bool isLevel   = false;

		if (!QDir(absDir).entryList({ "*.cry", "*.level" }, QDir::Files).isEmpty())
			isLevel = true;
		else if (QFile::exists(absDir + "/level.cfg"))
			isLevel = true;
		else if (QFile::exists(absDir + "/level.pak"))
			isLevel = true;
		else if (QFile::exists(absDir + "/levelinfo.xml"))
			isLevel = true;

		if (isLevel)
		{
			// Store relative path (e.g. "MainLevel" or "Chapter1/Scene1")
			QString relPath = absDir.mid(levelsDir.length()).remove(QRegExp("^[\\\\/]+"));
			relPath.replace('\\', '/');

			if (!m_lstLevels->findItems(relPath, Qt::MatchExactly).isEmpty())
				continue; // already added

			auto* item = new QListWidgetItem(relPath, m_lstLevels);
			item->setFlags(item->flags() | Qt::ItemIsUserCheckable);
			item->setCheckState(prevChecked.contains(relPath) ? Qt::Checked : Qt::Unchecked);
		}
	}
}

// -------------------------------------------------------------------------
// Resolve the asset directory for level discovery.
// -------------------------------------------------------------------------
QString CProjectPackagerWindow::GetGameFolderName(const QString& projDir) const
{
	if (projDir.isEmpty() || !QDir(projDir).exists())
		return "Game";

	// 1. Try to read the .cryproject file
	QStringList cryProjects = QDir(projDir).entryList(QStringList{"*.cryproject"}, QDir::Files);
	if (!cryProjects.isEmpty())
	{
		QFile f(projDir + "/" + cryProjects.first());
		if (f.open(QIODevice::ReadOnly))
		{
			QString content = f.readAll();
			int assetsIdx = content.indexOf("\"assets\"");
			if (assetsIdx > 0)
			{
				int startBracket = content.indexOf('[', assetsIdx);
				int endBracket   = content.indexOf(']', startBracket);
				if (startBracket > 0 && endBracket > startBracket)
				{
					QString inside = content.mid(startBracket + 1, endBracket - startBracket - 1);
					QStringList parts = inside.split(QRegExp("[\"\\s\\r\\n\\t]+"), QString::SkipEmptyParts);
					if (!parts.isEmpty())
					{
						QString candidate = parts.first();
						if (QDir(projDir + "/" + candidate).exists())
							return candidate;
					}
				}
			}
		}
	}

	// 2. Fallback list
	for (const char* fb : { "Game", "GameSDK", "Assets", "GameZero" })
	{
		if (QDir(projDir + "/" + fb).exists())
			return fb;
	}
	return "Game";
}

// -------------------------------------------------------------------------
// Check whether encryption tools and a key are available.
// -------------------------------------------------------------------------
void CProjectPackagerWindow::CheckEncryptionKey()
{
	QString engineDir = m_enginePath->text();
	if (engineDir.isEmpty())
	{
		if (m_chkEncrypt->isEnabled() || m_chkEncrypt->text() != "Encrypt (.pak)")
		{
			m_chkEncrypt->setEnabled(false);
			m_chkEncrypt->setChecked(false);
			m_chkEncrypt->setText("Encrypt (.pak)");
		}
		m_lastKeyStatus = -1;
		return;
	}

	// Code Modification - Pak Encryption Tool Discovery: Match the worker's tool and key lookup.
	const bool isKeyFound = !ResolveProjectPackagerEncryptionDirectory(engineDir).isEmpty();
	// End of Code Modification - Pak Encryption Tool Discovery

	if (isKeyFound && m_lastKeyStatus != 1)
	{
		m_chkEncrypt->setEnabled(true);
		m_chkEncrypt->setText("Encrypt (.pak)");
		Log("[Security] PakEncrypt and key.dat detected. Encryption is available.");
		m_lastKeyStatus = 1;
	}
	else if (!isKeyFound && m_lastKeyStatus != 0)
	{
		m_chkEncrypt->setEnabled(false);
		m_chkEncrypt->setChecked(false);
		m_chkEncrypt->setText("Encrypt (.pak) [KEY UNAVAILABLE]");

		if (QDir(engineDir + "/Tools").exists())
		{
			Log("[Security] PakEncrypt.exe and its matching key.dat are required.");
		}
		m_lastKeyStatus = 0;
	}
}

void CProjectPackagerWindow::OnKeyMonitorTick()
{
	CheckEncryptionKey();
}

// -------------------------------------------------------------------------
// Logging
// -------------------------------------------------------------------------
void CProjectPackagerWindow::Log(const QString& msg)
{
	if (!m_logConsole) return;
	// Code Modification - Project Packager Log: Timestamp each message line and omit empty tool output.
	const QString timestamp = QDateTime::currentDateTime().toString("HH:mm:ss");
	for (const QString& entry : msg.split('\n'))
	{
		const QString line = entry.trimmed();
		if (!line.isEmpty())
			m_logConsole->appendPlainText(QString("[%1] %2").arg(timestamp, line));
	}
	// End of Code Modification - Project Packager Log
}

// -------------------------------------------------------------------------
// Run / Cancel
// -------------------------------------------------------------------------
void CProjectPackagerWindow::OnRunClicked()
{
	QString projDir = m_projectPath->text();
	QString engDir  = m_enginePath->text();

	if (projDir.isEmpty() || engDir.isEmpty())
	{
		Log("[Error] Please select both Project and Engine directories.");
		return;
	}

	SPackagingParams params;
	// Code Modification - Project Packager: Keep the active descriptor unambiguous.
	params.projectDir = QDir(projDir).absolutePath();
	params.engineDir = QDir(engDir).absolutePath();
	const auto* activeProject = gEnv->pSystem->GetIProjectManager();
	if (IsActiveProjectDirectory(projDir, *activeProject))
	{
		params.projectFile = QString::fromUtf8(activeProject->GetProjectFilePath());
		// Code Modification - Project Shader Cache Deployment: Only use the session's cache for its own project and engine.
		if (QFileInfo(engDir).canonicalFilePath().compare(
		    QFileInfo(QString::fromUtf8(PathUtil::GetEnginePath().c_str())).canonicalFilePath(), Qt::CaseInsensitive) == 0)
		{
			const char* userRoot = gEnv->pCryPak->GetAlias("%USER%");
			if (userRoot && *userRoot)
				params.shaderUserRoot = QString::fromUtf8(userRoot);
		}
		// End of Code Modification - Project Shader Cache Deployment
	}
	// End of Code Modification - Project Packager
	params.binaryConfiguration = m_cmbBinaryConfiguration->currentIndex() == 1
		? EPackagingBinaryConfiguration::Release
		: EPackagingBinaryConfiguration::Profile;
	params.doClean       = m_chkClean->isChecked();
	params.doPrepare     = m_chkPrepare->isChecked();
	params.doPack        = m_chkPack->isChecked();
	params.doEncrypt     = m_chkEncrypt->isChecked();
	params.doBuild       = m_chkBuild->isChecked();
	params.textureReduceLevel = m_cmbTexReduce->currentIndex();

	// Code Modification - Project Packager Compression: Bind each checkbox directly to its packaging flag.
	for (const SCompressionOption& option : m_compressionOptions)
		params.*option.flag = option.checkBox->isChecked();
	for (int i = 0; i < m_lstLevels->count(); ++i)
	{
		QListWidgetItem* it = m_lstLevels->item(i);
		if (it->checkState() == Qt::Checked)
			params.checkedLevels << it->text();
	}

	SaveSettings();
	m_logConsole->clear();
	Log("======================================");
	Log("STARTING PIPELINE");
	Log(QString("BINARY CONFIGURATION: %1").arg(m_cmbBinaryConfiguration->currentText()));
	if (params.textureReduceLevel > 0)
		Log(QString("NOTICE: Texture Reduction: %1").arg(m_cmbTexReduce->currentText()));
	Log("======================================");

	StartWorker(params);
}

void CProjectPackagerWindow::OnCancelClicked()
{
	Log("======================================");
	Log("CANCELLATION REQUESTED BY USER...");
	Log("======================================");
	if (m_worker)
		m_worker->RequestCancel();
}

// -------------------------------------------------------------------------
// Worker thread management
// -------------------------------------------------------------------------
void CProjectPackagerWindow::StartWorker(const SPackagingParams& params)
{
	// Clean up any previous run
	if (m_workerThread)
	{
		m_workerThread->quit();
		m_workerThread->wait();
		delete m_workerThread;
		m_workerThread = nullptr;
		m_worker       = nullptr;
	}

	m_workerThread = new QThread(this);
	m_worker       = new CPackagingWorker();
	m_worker->SetParams(params);
	m_worker->moveToThread(m_workerThread);

	connect(m_workerThread, &QThread::started,   m_worker, &CPackagingWorker::Run);
	connect(m_worker, &CPackagingWorker::LogMessage,     this, &CProjectPackagerWindow::OnWorkerLog);
	connect(m_worker, &CPackagingWorker::ProgressChanged, this, &CProjectPackagerWindow::OnWorkerProgress);
	connect(m_worker, &CPackagingWorker::Finished,       this, &CProjectPackagerWindow::OnWorkerFinished);
	connect(m_worker, &CPackagingWorker::Finished, m_workerThread, &QThread::quit);
	connect(m_workerThread, &QThread::finished,   m_worker,       &QObject::deleteLater);

	SetUIRunning(true);
	m_workerThread->start();
}

void CProjectPackagerWindow::SetUIRunning(bool running)
{
	m_btnRun->setEnabled(!running);
	m_btnCancel->setEnabled(running);
	m_cmbBinaryConfiguration->setEnabled(!running);
	if (!running)
	{
		m_progressBar->setValue(0);
		m_lblStatus->setText("Status: Idle");
	}
}

// -------------------------------------------------------------------------
// Worker signal handlers (called on main thread via Qt::QueuedConnection)
// -------------------------------------------------------------------------
void CProjectPackagerWindow::OnWorkerLog(const QString& msg)
{
	Log(msg);
}

void CProjectPackagerWindow::OnWorkerProgress(int percent, const QString& status)
{
	m_progressBar->setValue(qBound(0, percent, 100));
	m_lblStatus->setText(QString("Status: %1 (%2%)").arg(status).arg(percent));
}

void CProjectPackagerWindow::OnWorkerFinished(bool success)
{
	// Code Modification - Project Packager: The worker can be deleted when the thread exits.
	m_worker = nullptr;
	SetUIRunning(false);
	if (success)
	{
		m_progressBar->setValue(100);
		m_lblStatus->setText("Status: Finished!");
		Log("======================================");
		Log("PIPELINE FINISHED SUCCESSFULLY!");
		Log("======================================");

	}
	else
	{
		m_lblStatus->setText("Status: Cancelled / Error");
	}
}
