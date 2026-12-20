// Copyright 2026 Mazabodo. Custom addition to CRYENGINE 5.7.1, shared with the CRYENGINE community.
// Anyone interested is welcome to use and improve it.

// Code Modification - Texture Toolkit Window: UI of the texture tool. All work is done by the shared services,
// the window only collects options, asks for confirmation and shows the reports.
#include "StdAfx.h"
#include "ToolkitWindow.h"

#include "DdsExport.h"
#include "ImageIo.h"
// Code Modification - Texture Toolkit Alias Folder Button: GetAliasFolder() gives the folder the button opens.
#include "NameAliasLibrary.h"
// End of Code Modification - Texture Toolkit Alias Folder Button
#include "SourceCleanup.h"
#include "Tasks.h"

#include <CrySystem/File/ICryPak.h>
#include <CrySystem/IConsole.h>
#include <Material/Material.h>
#include <Material/MaterialManager.h>
#include <Objects/BaseObject.h>
#include <Objects/ISelectionGroup.h>
#include <DragDrop.h>
#include <IEditor.h>
#include <PathUtils.h>

#include <QApplication>
#include <QDataStream>
// Code Modification - Texture Toolkit Alias Folder Button: Opens the folder in the system file browser.
#include <QDesktopServices>
// End of Code Modification - Texture Toolkit Alias Folder Button
#include <QCheckBox>
#include <QCloseEvent>
#include <QComboBox>
#include <QDir>
#include <QDirIterator>
#include <QDoubleSpinBox>
#include <QDragEnterEvent>
#include <QDropEvent>
#include <QFile>
#include <QFileDialog>
#include <QFileInfo>
#include <QFormLayout>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QLabel>
#include <QLineEdit>
#include <QLayout>
#include <QMessageBox>
#include <QMimeData>
#include <QPainter>
#include <QPlainTextEdit>
#include <QPointer>
#include <QProgressBar>
#include <QPushButton>
#include <QSet>
#include <QSettings>
#include <QStyle>
#include <QTabBar>
#include <QTabWidget>
#include <QTextStream>
#include <QTimer>
#include <QTreeWidget>
#include <QUrl>
#include <QVBoxLayout>

#include <algorithm>

REGISTER_VIEWPANE_FACTORY(CTextureToolkitWindow, "Texture Toolkit", "Tools", true)

namespace TextureToolkit
{
namespace
{
SConvertReport g_lastReport;
}

CJobScope::CJobScope()
	: m_owner(Tasks::TryBeginJob())
{
}

CJobScope::~CJobScope()
{
	if (m_owner)
	{
		Tasks::EndJob();
	}
}

void SetLastReport(const SConvertReport& report)
{
	g_lastReport = report;
}

const SConvertReport& GetLastReport()
{
	return g_lastReport;
}
}

using namespace TextureToolkit;

namespace
{
CTextureToolkitWindow* g_pInstance = nullptr;

const char* const kSettingsGroup = "TextureToolkit";
const int kPreviewSize = 512;

enum ESetColumn
{
	eSetColumn_Set = 0,
	eSetColumn_Maps,
	eSetColumn_Outputs,
	eSetColumn_Status
};

enum EDdsColumn
{
	eDdsColumn_File = 0,
	eDdsColumn_Source,
	eDdsColumn_Format,
	eDdsColumn_Output
};

enum ELinkColumn
{
	eLinkColumn_Apply = 0,
	eLinkColumn_Material,
	eLinkColumn_Slot,
	eLinkColumn_Current,
	eLinkColumn_Proposed,
	eLinkColumn_Confidence
};

//! Full paths of the files of one table row, used by the preview.
const int kSourcesRole = Qt::UserRole;

struct SWaitCursor
{
	SWaitCursor()  { QApplication::setOverrideCursor(Qt::WaitCursor); }
	~SWaitCursor() { QApplication::restoreOverrideCursor(); }
};

QString GetStatusName(ESetStatus status)
{
	switch (status)
	{
	case ESetStatus::Converted:
		return "Converted";
	case ESetStatus::Skipped:
		return "Skipped";
	case ESetStatus::Failed:
		return "Failed";
	default:
		return "Planned";
	}
}

QStringList FileNames(const QStringList& paths)
{
	QStringList names;
	for (const QString& path : paths)
	{
		names << QFileInfo(path).fileName();
	}
	return names;
}

// Code Modification - Texture Toolkit Window Style: Colors and metrics of the approved preview page, with flat
// table rows, so the window does not depend on how the application theme draws these controls.
const char* const kStyle = R"(
QWidget#ToolkitRoot { background: #333333; }
QWidget { color: #a6a6a6; font-family: Arial; font-size: 12px; }
QTabWidget::pane { border: 0; border-top: 1px solid #535353; }
QTabWidget::tab-bar { left: 8px; }
QTabBar::tab { background: #2c2c2c; color: #a6a6a6; border: 0; border-top: 2px solid #2c2c2c; margin: 0 2px 0 0; padding: 3px 16px; min-height: 18px; border-top-left-radius: 3px; border-top-right-radius: 3px; }
QTabBar::tab:hover { background: #555555; }
QTabBar::tab:selected { background: #4a4a4a; color: #f2f2f2; border-top: 2px solid #61acec; }
QLineEdit, QDoubleSpinBox { background: #232323; color: #ffffff; border: 0; border-radius: 2px; min-height: 22px; padding: 0 4px; }
QPushButton { background: #666666; color: #f2f2f2; border: 0; border-radius: 3px; min-height: 22px; padding: 0 8px; }
QPushButton:hover { background: #808080; }
QPushButton:pressed, QPushButton:checked { background: #61acec; }
QPushButton:disabled { background: #2d2d2d; color: #787878; }
QPushButton[action="true"] { min-height: 34px; font-weight: bold; padding: 0 18px; }
QComboBox { background: #666666; color: #f2f2f2; border: 0; border-radius: 3px; min-height: 22px; padding: 0 8px; }
QComboBox QAbstractItemView { background: #2c2c2c; color: #f2f2f2; selection-background-color: #2f4a62; }
QGroupBox { border: 1px solid #535353; border-radius: 3px; margin-top: 7px; padding: 4px 0 0 0; }
QGroupBox::title { subcontrol-origin: margin; left: 8px; padding: 0 4px; }
QTreeWidget { background: #232323; alternate-background-color: #232323; border: 0; }
QTreeWidget::item { border: 0; border-right: 1px solid #333333; padding: 3px 6px; }
QTreeWidget::item:hover { background: #414141; }
QTreeWidget::item:selected { background: #2f4a62; }
QHeaderView, QHeaderView::section { background: #2c2c2c; color: #c8c8c8; }
QHeaderView::section { border: 0; border-right: 1px solid #333333; padding: 3px 6px; font-weight: normal; }
QPlainTextEdit { background: #0d0d0d; color: #39ff14; border: 0; font-family: Consolas; font-size: 11px; padding: 3px; }
QProgressBar { background: #232323; border: 0; border-radius: 0; min-height: 6px; max-height: 6px; }
QProgressBar::chunk { background: #61acec; }
QLabel#ToolkitStatus { font-weight: bold; }
QLabel#ToolkitStatus[error="true"] { color: #e06c5c; }
QLabel#ToolkitThumb { border: 1px solid #535353; border-radius: 2px; }
)";

const QColor kWarningColor(0xe0, 0xb0, 0x4a);
const QColor kBadColor(0xe0, 0x6c, 0x5c);
const QColor kGoodColor(0x7f, 0xc9, 0x7f);

//! Places items left to right and wraps them to the next line, so option rows follow the window width.
class CFlowLayout : public QLayout
{
public:
	CFlowLayout() { setContentsMargins(0, 0, 0, 0); setSpacing(6); }
	virtual ~CFlowLayout()
	{
		while (QLayoutItem* pItem = takeAt(0))
		{
			delete pItem;
		}
	}

	virtual void             addItem(QLayoutItem* pItem) override { m_items.push_back(pItem); }
	virtual int              count() const override               { return m_items.size(); }
	virtual QLayoutItem*     itemAt(int index) const override     { return m_items.value(index); }
	virtual QLayoutItem*     takeAt(int index) override           { return index >= 0 && index < m_items.size() ? m_items.takeAt(index) : nullptr; }
	virtual Qt::Orientations expandingDirections() const override { return Qt::Orientations(); }
	virtual bool             hasHeightForWidth() const override   { return true; }
	virtual int              heightForWidth(int width) const override { return Arrange(QRect(0, 0, width, 0), false); }
	virtual QSize            sizeHint() const override            { return minimumSize(); }
	virtual void             setGeometry(const QRect& rect) override { QLayout::setGeometry(rect); Arrange(rect, true); }
	virtual QSize            minimumSize() const override
	{
		QSize size;
		for (const QLayoutItem* pItem : m_items)
		{
			size = size.expandedTo(pItem->minimumSize());
		}
		return size;
	}

private:
	int Arrange(const QRect& rect, bool apply) const
	{
		const int minimumHeight = 22;
		int x = rect.x();
		int y = rect.y();
		int lineHeight = 0;
		for (QLayoutItem* pItem : m_items)
		{
			QSize size = pItem->sizeHint();
			// The themed check box reports a size narrower than what it paints, which cuts the end of its text.
			if (qobject_cast<QCheckBox*>(pItem->widget()))
			{
				size.rwidth() += 16;
			}
			const int height = std::max(size.height(), minimumHeight);
			if (x > rect.x() && x + size.width() > rect.x() + rect.width())
			{
				x = rect.x();
				y += lineHeight + spacing();
				lineHeight = 0;
			}
			if (apply)
			{
				pItem->setGeometry(QRect(x, y, size.width(), height));
			}
			x += size.width() + spacing() * 2;
			lineHeight = std::max(lineHeight, height);
		}
		return y + lineHeight - rect.y();
	}

	QList<QLayoutItem*> m_items;
};

QWidget* Labeled(const QString& label, QWidget* pField, const QString& suffix = QString())
{
	QWidget* pWidget = new QWidget();
	QHBoxLayout* pLayout = new QHBoxLayout(pWidget);
	pLayout->setContentsMargins(0, 0, 0, 0);
	pLayout->setSpacing(4);
	pLayout->addWidget(new QLabel(label));
	pLayout->addWidget(pField);
	if (!suffix.isEmpty())
	{
		pLayout->addWidget(new QLabel(suffix));
	}
	return pWidget;
}

//! A row with the label column shared by all folder and file fields.
QHBoxLayout* NamedRow(QVBoxLayout* pLayout, const QString& name)
{
	QHBoxLayout* pRow = new QHBoxLayout();
	pRow->setSpacing(6);
	QLabel* pLabel = new QLabel(name);
	pLabel->setFixedWidth(132);
	pRow->addWidget(pLabel);
	pLayout->addLayout(pRow);
	return pRow;
}

QPushButton* ActionButton(const QString& text)
{
	QPushButton* pButton = new QPushButton(text);
	pButton->setProperty("action", true);
	return pButton;
}

QLabel* StatusLabel()
{
	QLabel* pLabel = new QLabel("Status: Idle");
	pLabel->setObjectName("ToolkitStatus");
	pLabel->setTextInteractionFlags(Qt::TextSelectableByMouse);
	pLabel->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Fixed);
	return pLabel;
}

QTreeWidget* CreateTable(const QStringList& headers)
{
	QTreeWidget* pTree = new QTreeWidget();
	pTree->setHeaderLabels(headers);
	pTree->setRootIsDecorated(false);
	pTree->setAlternatingRowColors(false);
	pTree->setSelectionMode(QAbstractItemView::SingleSelection);
	pTree->setMinimumHeight(190);
	pTree->header()->setDefaultAlignment(Qt::AlignLeft | Qt::AlignVCenter);
	pTree->header()->setSectionResizeMode(QHeaderView::Interactive);
	pTree->header()->setDefaultSectionSize(140);
	pTree->header()->setStretchLastSection(true);
	return pTree;
}

QPlainTextEdit* CreateLog()
{
	QPlainTextEdit* pLog = new QPlainTextEdit();
	pLog->setReadOnly(true);
	pLog->setFixedHeight(150);
	return pLog;
}

// Code Modification - Texture Toolkit Console Toggle: The report stays out of the way until it is asked for.
QHBoxLayout* StatusRow(QLabel* pStatus, QPlainTextEdit* pLog)
{
	const QString closed = QString::fromUtf8("Console \xE2\x96\xB8");
	const QString open = QString::fromUtf8("Console \xE2\x96\xBE");
	QPushButton* pToggle = new QPushButton(closed);
	pToggle->setCheckable(true);
	pToggle->setFixedWidth(110);
	pLog->hide();
	QObject::connect(pToggle, &QPushButton::toggled, [pToggle, pLog, closed, open](bool checked)
	{
		pLog->setVisible(checked);
		pToggle->setText(checked ? open : closed);
	});
	QHBoxLayout* pRow = new QHBoxLayout();
	pRow->setSpacing(6);
	pRow->addWidget(pStatus, 1);
	pRow->addWidget(pToggle);
	return pRow;
}
// End of Code Modification - Texture Toolkit Console Toggle

//! Map names of a set without the repeated set name, e.g. "BaseColor, ORM, Normal".
QString MapNames(const QStringList& paths, const QString& base)
{
	QStringList names;
	for (const QString& path : paths)
	{
		QString name = QFileInfo(path).completeBaseName();
		if (!base.isEmpty() && name.size() > base.size() && name.startsWith(base, Qt::CaseInsensitive))
		{
			name = name.mid(base.size());
			while (name.size() > 1 && (name.startsWith('_') || name.startsWith('-') || name.startsWith('.') || name.startsWith(' ')))
			{
				name.remove(0, 1);
			}
		}
		names << name;
	}
	return names.join(", ");
}

//! Block format of a DDS, read from its header so that files inside a package work too.
QString DdsFormatName(const QString& path)
{
	unsigned char header[132] = {};
	FILE* pFile = gEnv->pCryPak->FOpen(path.toUtf8().constData(), "rb");
	if (!pFile)
	{
		return "-";
	}
	const size_t read = gEnv->pCryPak->FReadRaw(header, 1, sizeof(header), pFile);
	gEnv->pCryPak->FClose(pFile);
	if (read < 128 || memcmp(header, "DDS ", 4) != 0)
	{
		return "-";
	}
	const QByteArray fourCC(reinterpret_cast<const char*>(header + 84), 4);
	QString name = QString::fromLatin1(fourCC);
	if (fourCC == "DX10" && read >= sizeof(header))
	{
		const unsigned format = header[128] | (header[129] << 8) | (header[130] << 16) | (static_cast<unsigned>(header[131]) << 24);
		if (format >= 70 && format <= 72)      name = "BC1";
		else if (format >= 73 && format <= 75) name = "BC2";
		else if (format >= 76 && format <= 78) name = "BC3";
		else if (format >= 79 && format <= 81) name = "BC4";
		else if (format >= 82 && format <= 84) name = "BC5";
		else if (format >= 94 && format <= 96) name = "BC6H";
		else if (format >= 97 && format <= 99) name = "BC7";
		else name = QString("DXGI %1").arg(format);
	}
	else if (fourCC == "DXT1") name = "BC1";
	else if (fourCC == "DXT3") name = "BC2";
	else if (fourCC == "DXT5") name = "BC3";
	else if (fourCC == "ATI1" || fourCC == "BC4U") name = "BC4";
	else if (fourCC == "ATI2" || fourCC == "BC5U") name = "BC5";
	else if (!fourCC.at(0)) name = "Uncompressed";
	if (name == "BC5" && QFileInfo(path).completeBaseName().endsWith("_ddna", Qt::CaseInsensitive))
	{
		name += " + alpha";
	}
	return name;
}
// End of Code Modification - Texture Toolkit Window Style

QCheckBox* CreateCheck(const QString& text, bool checked, const QString& tooltip)
{
	QCheckBox* pCheck = new QCheckBox(text);
	pCheck->setChecked(checked);
	pCheck->setToolTip(tooltip);
	return pCheck;
}

QDoubleSpinBox* CreateSpin(double minimum, double maximum, double value, double step)
{
	QDoubleSpinBox* pSpin = new QDoubleSpinBox();
	pSpin->setRange(minimum, maximum);
	pSpin->setSingleStep(step);
	pSpin->setValue(value);
	return pSpin;
}

QString CsvField(QString text)
{
	text.replace('\n', ' ');
	text.replace("\"", "\"\"");
	return "\"" + text + "\"";
}

QString AssetsFolder()
{
	return QDir::fromNativeSeparators(QString::fromUtf8(PathUtil::GetGameProjectAssetsPath()));
}

//! Nearest sample reduction, kept in ARGB so alpha can be inspected without being applied.
QImage ReduceForPreview(const SImage& image)
{
	const long long longest = std::max(image.width, image.height);
	const int width = longest > kPreviewSize ? std::max(1, static_cast<int>(image.width * static_cast<long long>(kPreviewSize) / longest)) : image.width;
	const int height = longest > kPreviewSize ? std::max(1, static_cast<int>(image.height * static_cast<long long>(kPreviewSize) / longest)) : image.height;

	QImage preview(width, height, QImage::Format_ARGB32);
	if (preview.isNull())
	{
		return preview;
	}
	for (int y = 0; y < height; ++y)
	{
		QRgb* pLine = reinterpret_cast<QRgb*>(preview.scanLine(y));
		const size_t sourceY = static_cast<size_t>(static_cast<long long>(y) * image.height / height);
		for (int x = 0; x < width; ++x)
		{
			const size_t sourceX = static_cast<size_t>(static_cast<long long>(x) * image.width / width);
			const uint16_t* pPixel = &image.data[(sourceY * image.width + sourceX) * image.channels];
			const bool gray = image.channels < 3;
			const int r = pPixel[0] >> 8;
			const int g = gray ? r : pPixel[1] >> 8;
			const int b = gray ? r : pPixel[2] >> 8;
			const int a = image.channels == 4 ? pPixel[3] >> 8 : (image.channels == 2 ? pPixel[1] >> 8 : 255);
			pLine[x] = qRgba(r, g, b, a);
		}
	}
	return preview;
}
}

CTextureToolkitWindow* CTextureToolkitWindow::GetInstance()
{
	return g_pInstance;
}

CTextureToolkitWindow::CTextureToolkitWindow(QWidget* pParent)
	: CDockableEditor(pParent)
{
	g_pInstance = this;
	setAcceptDrops(true);

	QWidget* pContent = new QWidget();
	pContent->setObjectName("ToolkitRoot");
	pContent->setAttribute(Qt::WA_StyledBackground);
	pContent->setStyleSheet(kStyle);
	QVBoxLayout* pLayout = new QVBoxLayout(pContent);
	pLayout->setContentsMargins(0, 6, 0, 0);

	m_pTabs = new QTabWidget();
	m_pTabs->addTab(BuildConvertTab(), "Convert");
	m_pTabs->addTab(BuildLinkTab(), "Link to Material");
	m_pTabs->addTab(BuildDdsTab(), "DDS to TIF");
	pLayout->addWidget(m_pTabs, 1);
	SetContent(pContent);

	LoadSettings();

	// Polling also reflects jobs started from Python while the window is open.
	m_pTimer = new QTimer(this);
	connect(m_pTimer, &QTimer::timeout, [this]() { UpdateBusyState(); });
	m_pTimer->start(200);
	UpdateBusyState();
}

CTextureToolkitWindow::~CTextureToolkitWindow()
{
	SaveSettings();
	if (g_pInstance == this)
	{
		g_pInstance = nullptr;
	}
}

void CTextureToolkitWindow::closeEvent(QCloseEvent* pEvent)
{
	if (Tasks::IsBusy())
	{
		SetStatus("A job is running. Cancel it or wait before closing.", true);
		pEvent->ignore();
		return;
	}
	CDockableEditor::closeEvent(pEvent);
}

bool CTextureToolkitWindow::CanQuit(std::vector<string>& unsavedChanges)
{
	if (Tasks::IsBusy())
	{
		unsavedChanges.push_back("A texture job is still running.");
		return false;
	}
	return true;
}

// Files from the system arrive as URLs; the Asset Browser sends only its own list of engine file paths.
static QStringList GetDroppedDds(const QDropEvent* pEvent)
{
	QStringList candidates;
	for (const QUrl& url : pEvent->mimeData()->urls())
	{
		candidates << url.toLocalFile();
	}
	const CDragDropData* pData = CDragDropData::FromMimeData(pEvent->mimeData());
	if (pData->HasCustomData("EngineFilePaths"))
	{
		QByteArray bytes = pData->GetCustomData("EngineFilePaths");
		QDataStream stream(&bytes, QIODevice::ReadOnly);
		QStringList enginePaths;
		stream >> enginePaths;
		candidates << enginePaths;
	}

	QStringList paths;
	for (const QString& path : candidates)
	{
		if (path.endsWith(".dds", Qt::CaseInsensitive))
		{
			paths << path;
		}
	}
	return paths;
}

void CTextureToolkitWindow::dragEnterEvent(QDragEnterEvent* pEvent)
{
	if (!GetDroppedDds(pEvent).isEmpty())
	{
		pEvent->acceptProposedAction();
	}
}

void CTextureToolkitWindow::dropEvent(QDropEvent* pEvent)
{
	if (Tasks::IsBusy())
	{
		return;
	}
	const QStringList paths = GetDroppedDds(pEvent);
	if (!paths.isEmpty())
	{
		AddDdsPaths(paths);
		m_pTabs->setCurrentIndex(2);
		pEvent->acceptProposedAction();
	}
}

void CTextureToolkitWindow::AddPathField(QHBoxLayout* pRow, QLineEdit*& pEdit, const QString& placeholder, bool browse)
{
	pEdit = new QLineEdit();
	pEdit->setPlaceholderText(placeholder);
	pRow->addWidget(pEdit, 1);
	if (!browse)
	{
		return;
	}
	QPushButton* pBrowse = new QPushButton("Browse...");
	pBrowse->setFixedWidth(80);
	pRow->addWidget(pBrowse);

	QLineEdit* pTarget = pEdit;
	connect(pBrowse, &QPushButton::clicked, [this, pTarget]()
	{
		const QString start = pTarget->text().isEmpty() ? AssetsFolder() : pTarget->text();
		const QString chosen = QFileDialog::getExistingDirectory(this, "Select Folder", start);
		if (!chosen.isEmpty())
		{
			pTarget->setText(QDir::fromNativeSeparators(chosen));
			SaveSettings();
		}
	});
}

QWidget* CTextureToolkitWindow::BuildConvertTab()
{
	const SConvertOptions defaults;
	QWidget* pTab = new QWidget();
	QVBoxLayout* pLayout = new QVBoxLayout(pTab);
	pLayout->setContentsMargins(8, 8, 8, 8);
	pLayout->setSpacing(6);

	// Everything above the actions is locked together while a job runs.
	QWidget* pInputs = new QWidget();
	QVBoxLayout* pInputLayout = new QVBoxLayout(pInputs);
	pInputLayout->setContentsMargins(0, 0, 0, 0);
	pInputLayout->setSpacing(6);
	AddPathField(NamedRow(pInputLayout, "Source folder:"), m_pSourceFolder, "Folder with the source textures", true);
	AddPathField(NamedRow(pInputLayout, "Output folder:"), m_pDestinationFolder, "(same folder as each source)", true);

	m_pNaming = new QComboBox();
	m_pNaming->addItem("_Albedo / _Spec / _ddna / _displ", static_cast<int>(ENaming::Library));
	m_pNaming->addItem("_diff / _spec / _ddna / _displ", static_cast<int>(ENaming::Engine));
	m_pGreenFlip = new QComboBox();
	m_pGreenFlip->addItem("Off", static_cast<int>(EGreenFlip::Off));
	m_pGreenFlip->addItem("On", static_cast<int>(EGreenFlip::On));
	m_pGreenFlip->addItem("From file name", static_cast<int>(EGreenFlip::FromName));
	m_pExisting = new QComboBox();
	m_pExisting->addItem("Skip", static_cast<int>(EExistingOutput::Skip));
	m_pExisting->addItem("Overwrite", static_cast<int>(EExistingOutput::Overwrite));
	m_pExisting->addItem("Rename", static_cast<int>(EExistingOutput::Rename));
	m_pExisting->setToolTip("Overwritten files are backed up first.");
	// The policy is not saved with the window settings, so deleting always starts off.
	m_pSourcePolicy = new QComboBox();
	m_pSourcePolicy->addItem("Move to _SourceTextures", static_cast<int>(ESourcePolicy::MoveToSourceFolder));
	m_pSourcePolicy->addItem("Keep in place", static_cast<int>(ESourcePolicy::Keep));
	m_pSourcePolicy->addItem("Delete (verified backup)", static_cast<int>(ESourcePolicy::Delete));
	m_pDielectric = CreateSpin(0.0, 255.0, defaults.dielectricSpecular, 1.0);
	m_pDielectric->setDecimals(0);
	m_pDielectric->setFixedWidth(60);
	m_pDielectric->setToolTip("Specular colour (sRGB, 0 to 255) where the surface is not metallic.");
	m_pDefaultGloss = CreateSpin(0.0, 255.0, defaults.defaultGloss, 1.0);
	m_pDefaultGloss->setDecimals(0);
	m_pDefaultGloss->setFixedWidth(60);
	m_pDefaultGloss->setToolTip("Gloss used when a set has neither gloss nor roughness.");

	m_pRecursive = CreateCheck("Include subfolders", defaults.recursive, "The _SourceTextures folders are never scanned.");
	m_pMetalRough = CreateCheck("Metal/Rough to Spec/Gloss", defaults.convertMetalRough, "Build specular and gloss from metallic and roughness maps.");
	m_pLinearPhysical = CreateCheck("Linear light math", defaults.linearPhysical, "Off: 8 bit sRGB multiply and blend.");
	m_pOcclusion = CreateCheck("Multiply AO into albedo", defaults.multiplyOcclusion, "");
	m_pOpacity = CreateCheck("Opacity in albedo alpha", defaults.opacityInAlbedoAlpha, "");
	m_pRoughnessSrgb = CreateCheck("Roughness maps are sRGB", defaults.roughnessIsSrgb, "Linearize roughness before inverting it.");
	m_pResize = CreateCheck("Resize mismatched maps", defaults.resizeMismatched, "");
	m_pNormalAsDdn = CreateCheck("Normal without gloss as _ddn", defaults.normalWithoutGlossAsDdn, "Off: write _ddna with the default gloss.");
	// Code Modification - Texture Toolkit Normal From Height
	m_pNormalFromHeight = CreateCheck("Normal from height", defaults.normalFromHeight, "Only for sets with a height map and no normal or bump map.");
	m_pNormalFromHeightStrength = CreateSpin(0.0, 100.0, defaults.normalFromHeightStrength, 0.5);
	m_pNormalFromHeightStrength->setDecimals(1);
	m_pNormalFromHeightStrength->setFixedWidth(60);
	m_pNormalFromHeightStrength->setToolTip("Relief depth of the normal map made from the height map.");
	// End of Code Modification - Texture Toolkit Normal From Height
	m_pTestCompiler = CreateCheck("Test with Resource Compiler", defaults.testWithResourceCompiler, "Slower. Proves every output compiles before sources are touched.");

	QGroupBox* pOptions = new QGroupBox("Options");
	QVBoxLayout* pRows = new QVBoxLayout(pOptions);
	pRows->setContentsMargins(8, 8, 8, 8);
	pRows->setSpacing(6);
	CFlowLayout* pFirst = new CFlowLayout();
	pRows->addLayout(pFirst);
	pFirst->addWidget(Labeled("Output names:", m_pNaming));
	pFirst->addWidget(m_pRecursive);
	pFirst->addWidget(m_pMetalRough);
	pFirst->addWidget(Labeled("Dielectric specular:", m_pDielectric));
	pFirst->addWidget(m_pOcclusion);
	pFirst->addWidget(m_pOpacity);
	CFlowLayout* pSecond = new CFlowLayout();
	pRows->addLayout(pSecond);
	pSecond->addWidget(Labeled("Normal green flip:", m_pGreenFlip));
	pSecond->addWidget(Labeled("Existing output:", m_pExisting));
	pSecond->addWidget(Labeled("Sources after success:", m_pSourcePolicy));
	pSecond->addWidget(m_pResize);
	pSecond->addWidget(m_pLinearPhysical);
	pSecond->addWidget(m_pTestCompiler);
	CFlowLayout* pThird = new CFlowLayout();
	pRows->addLayout(pThird);
	pThird->addWidget(Labeled("Default gloss:", m_pDefaultGloss));
	pThird->addWidget(m_pRoughnessSrgb);
	pThird->addWidget(m_pNormalAsDdn);
	// Code Modification - Texture Toolkit Normal From Height
	pThird->addWidget(m_pNormalFromHeight);
	pThird->addWidget(Labeled("Height strength:", m_pNormalFromHeightStrength));
	// End of Code Modification - Texture Toolkit Normal From Height
	pInputLayout->addWidget(pOptions);

	QHBoxLayout* pSplit = new QHBoxLayout();
	pSplit->setSpacing(6);
	m_pSetTree = CreateTable(QStringList() << "Set" << "Found maps" << "Outputs" << "Status");
	m_pSetTree->setColumnWidth(eSetColumn_Set, 130);
	m_pSetTree->setColumnWidth(eSetColumn_Maps, 230);
	m_pSetTree->setColumnWidth(eSetColumn_Outputs, 330);
	connect(m_pSetTree, &QTreeWidget::itemSelectionChanged, [this]() { OnSetSelected(); });
	pSplit->addWidget(m_pSetTree, 1);

	QWidget* pPreviewPanel = new QWidget();
	pPreviewPanel->setFixedWidth(220);
	QVBoxLayout* pPreviewLayout = new QVBoxLayout(pPreviewPanel);
	pPreviewLayout->setContentsMargins(0, 0, 0, 0);
	pPreviewLayout->setSpacing(6);
	m_pPreviewFile = new QComboBox();
	m_pPreviewFile->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
	m_pPreviewChannel = new QComboBox();
	m_pPreviewChannel->addItems(QStringList() << "RGB" << "Alpha" << "Red" << "Green" << "Blue" << "RGB with transparency");
	m_pPreview = new QLabel("Select a set.");
	m_pPreview->setObjectName("ToolkitThumb");
	m_pPreview->setAlignment(Qt::AlignCenter);
	m_pPreview->setFixedSize(220, 220);
	m_pPreviewInfo = new QLabel();
	m_pPreviewInfo->setWordWrap(true);
	pPreviewLayout->addWidget(m_pPreview);
	pPreviewLayout->addWidget(m_pPreviewChannel);
	pPreviewLayout->addWidget(m_pPreviewFile);
	m_pPreviewFile->hide(); // Appears once a set with files is selected.
	pPreviewLayout->addWidget(m_pPreviewInfo);
	pPreviewLayout->addStretch(1);
	connect(m_pPreviewFile, static_cast<void (QComboBox::*)(int)>(&QComboBox::currentIndexChanged), [this](int index)
	{
		LoadPreview(index >= 0 ? m_pPreviewFile->itemData(index).toString() : QString());
	});
	connect(m_pPreviewChannel, static_cast<void (QComboBox::*)(int)>(&QComboBox::currentIndexChanged), [this](int) { RefreshPreview(); });
	pSplit->addWidget(pPreviewPanel);
	pInputLayout->addLayout(pSplit, 1);
	pLayout->addWidget(pInputs, 1);

	QHBoxLayout* pButtons = new QHBoxLayout();
	pButtons->setSpacing(6);
	QPushButton* pAnalyze = ActionButton("ANALYZE");
	pAnalyze->setToolTip("Dry run: list the sets and outputs without writing anything.");
	QPushButton* pConvert = ActionButton("CONVERT");
	m_pCancel = ActionButton("CANCEL");
	m_pCancel->setEnabled(false);
	QPushButton* pRestore = ActionButton("RESTORE LAST");
	pRestore->setToolTip("Put back the files moved, deleted or overwritten by the last conversion or DDS export.");
	QPushButton* pExport = ActionButton("EXPORT CSV");
	// Code Modification - Texture Toolkit Alias Folder Button: The alias XML files are edited by hand; the button saves
	// looking for the folder. They are re-read on every analysis, so no restart is needed after editing.
	QPushButton* pAliases = ActionButton("NAME ALIASES");
	pAliases->setToolTip("Open the folder of name alias XML files. Changes apply on the next analysis.");
	connect(pAliases, &QPushButton::clicked, [this]()
	{
		const QString folder = GetAliasFolder();
		if (!QDir(folder).exists() || !QDesktopServices::openUrl(QUrl::fromLocalFile(folder)))
			QMessageBox::warning(this, "Texture Toolkit", QString("Cannot open the alias folder:\n%1").arg(QDir::toNativeSeparators(folder)));
	});
	// End of Code Modification - Texture Toolkit Alias Folder Button
	connect(pAnalyze, &QPushButton::clicked, [this]() { OnAnalyze(); });
	connect(pConvert, &QPushButton::clicked, [this]() { OnConvert(); });
	connect(m_pCancel, &QPushButton::clicked, [this]() { OnCancel(); });
	connect(pRestore, &QPushButton::clicked, [this]() { OnRestoreLast(); });
	connect(pExport, &QPushButton::clicked, [this]() { OnExportConvertCsv(); });
	pButtons->addWidget(pAnalyze);
	pButtons->addWidget(pConvert, 1);
	pButtons->addWidget(m_pCancel);
	pButtons->addWidget(pRestore);
	pButtons->addWidget(pExport);
	// Code Modification - Texture Toolkit Alias Folder Button: Last in the row, after the conversion actions.
	pButtons->addWidget(pAliases);
	// End of Code Modification - Texture Toolkit Alias Folder Button
	pLayout->addLayout(pButtons);

	m_statusLabels.push_back(StatusLabel());
	m_pConvertLog = CreateLog();
	pLayout->addLayout(StatusRow(m_statusLabels.back(), m_pConvertLog));
	m_pProgress = new QProgressBar();
	m_pProgress->setTextVisible(false);
	pLayout->addWidget(m_pProgress);
	pLayout->addWidget(m_pConvertLog);

	m_lockedWhileBusy.insert(m_lockedWhileBusy.end(), { pInputs, pAnalyze, pConvert, pRestore, pExport });
	return pTab;
}

QWidget* CTextureToolkitWindow::BuildLinkTab()
{
	const SLinkOptions defaults;
	QWidget* pTab = new QWidget();
	QVBoxLayout* pLayout = new QVBoxLayout(pTab);
	pLayout->setContentsMargins(8, 8, 8, 8);
	pLayout->setSpacing(6);

	QWidget* pInputs = new QWidget();
	QVBoxLayout* pInputLayout = new QVBoxLayout(pInputs);
	pInputLayout->setContentsMargins(0, 0, 0, 0);
	pInputLayout->setSpacing(6);
	QHBoxLayout* pMaterialRow = NamedRow(pInputLayout, "Material (.mtl):");
	AddPathField(pMaterialRow, m_pMaterialPath, "Empty: current material of the Material Editor", false);
	QPushButton* pCurrent = new QPushButton("Use current");
	QPushButton* pSelection = new QPushButton("From selection");
	connect(pCurrent, &QPushButton::clicked, [this]() { UseCurrentMaterial(); });
	connect(pSelection, &QPushButton::clicked, [this]() { UseSelectionMaterial(); });
	pMaterialRow->addWidget(pCurrent);
	pMaterialRow->addWidget(pSelection);
	AddPathField(NamedRow(pInputLayout, "Search folder:"), m_pSearchFolder, "Optional extra folder to search", true);

	m_pMinConfidence = CreateSpin(0.0, 100.0, defaults.minConfidence * 100.0, 5.0);
	m_pMinConfidence->setDecimals(0);
	m_pMinConfidence->setFixedWidth(60);
	m_pNonStandard = CreateCheck("Accept non-standard names", defaults.acceptNonStandardNames, "Also propose files that were not converted yet.");
	m_pAdjustMaterial = CreateCheck("Adjust specular color and shininess", defaults.adjustMaterialParameters, "White specular colour with a specular map, Shininess 255 with _ddna.");
	m_pHeightFeature = CreateCheck("Enable offset bump mapping for height", defaults.enableHeightFeature, "");
	CFlowLayout* pChecks = new CFlowLayout();
	pInputLayout->addLayout(pChecks);
	pChecks->addWidget(Labeled("Minimum confidence:", m_pMinConfidence, "%"));
	pChecks->addWidget(m_pNonStandard);
	pChecks->addWidget(m_pAdjustMaterial);
	pChecks->addWidget(m_pHeightFeature);

	m_pLinkTree = CreateTable(QStringList() << "Apply" << "Material" << "Slot" << "Current" << "Proposed" << "Confidence");
	m_pLinkTree->setColumnWidth(eLinkColumn_Apply, 50);
	m_pLinkTree->setColumnWidth(eLinkColumn_Slot, 90);
	m_pLinkTree->setColumnWidth(eLinkColumn_Current, 220);
	m_pLinkTree->setColumnWidth(eLinkColumn_Proposed, 320);
	pInputLayout->addWidget(m_pLinkTree, 1);
	pLayout->addWidget(pInputs, 1);

	QHBoxLayout* pButtons = new QHBoxLayout();
	pButtons->setSpacing(6);
	QPushButton* pFind = ActionButton("FIND TEXTURES");
	m_pApplyLinks = ActionButton("APPLY AND SAVE");
	m_pApplyLinks->setEnabled(false);
	m_pPreviewLinks = ActionButton("PREVIEW");
	m_pPreviewLinks->setEnabled(false);
	m_pPreviewLinks->setToolTip("Apply the checked rows without saving. Undo reverts them.");
	QPushButton* pExport = ActionButton("EXPORT CSV");
	connect(pFind, &QPushButton::clicked, [this]() { OnFindTextures(); });
	connect(m_pPreviewLinks, &QPushButton::clicked, [this]() { OnPreviewLinks(); });
	connect(m_pApplyLinks, &QPushButton::clicked, [this]() { OnApplyLinks(); });
	connect(pExport, &QPushButton::clicked, [this]() { ExportTable(m_pLinkTree); });
	// The two apply buttons keep their own enabled state, so they are locked through their container.
	QWidget* pApplyBox = new QWidget();
	QHBoxLayout* pApplyLayout = new QHBoxLayout(pApplyBox);
	pApplyLayout->setContentsMargins(0, 0, 0, 0);
	pApplyLayout->setSpacing(6);
	pApplyLayout->addWidget(m_pApplyLinks, 1);
	pApplyLayout->addWidget(m_pPreviewLinks);
	pButtons->addWidget(pFind);
	pButtons->addWidget(pApplyBox, 1);
	pButtons->addWidget(pExport);
	pLayout->addLayout(pButtons);

	m_statusLabels.push_back(StatusLabel());
	m_pLinkLog = CreateLog();
	pLayout->addLayout(StatusRow(m_statusLabels.back(), m_pLinkLog));
	pLayout->addWidget(m_pLinkLog);

	m_lockedWhileBusy.insert(m_lockedWhileBusy.end(), { pInputs, pFind, pApplyBox, pExport });
	return pTab;
}

QWidget* CTextureToolkitWindow::BuildDdsTab()
{
	QWidget* pTab = new QWidget();
	QVBoxLayout* pLayout = new QVBoxLayout(pTab);
	pLayout->setContentsMargins(8, 8, 8, 8);
	pLayout->setSpacing(6);

	QWidget* pInputs = new QWidget();
	QVBoxLayout* pInputLayout = new QVBoxLayout(pInputs);
	pInputLayout->setContentsMargins(0, 0, 0, 0);
	pInputLayout->setSpacing(6);

	m_pDdsTree = CreateTable(QStringList() << "DDS file" << "Source" << "Format" << "TIF output");
	m_pDdsTree->setSelectionMode(QAbstractItemView::ExtendedSelection);
	m_pDdsTree->setColumnWidth(eDdsColumn_File, 360);
	m_pDdsTree->setColumnWidth(eDdsColumn_Source, 110);
	m_pDdsTree->setColumnWidth(eDdsColumn_Format, 100);
	pInputLayout->addWidget(m_pDdsTree, 1);

	QHBoxLayout* pListButtons = new QHBoxLayout();
	pListButtons->setSpacing(6);
	QPushButton* pAddFiles = new QPushButton("Add files...");
	QPushButton* pAddFolder = new QPushButton("Add folder...");
	QPushButton* pClear = new QPushButton("Clear");
	QPushButton* pRemove = new QPushButton("Remove");
	m_pDdsGamePath = new QLineEdit();
	m_pDdsGamePath->setPlaceholderText("Game path, also inside a package: textures/folder/name.dds");
	QPushButton* pAddPath = new QPushButton("Add path");
	connect(pAddFiles, &QPushButton::clicked, [this]()
	{
		AddDdsPaths(QFileDialog::getOpenFileNames(this, "Add DDS Files", AssetsFolder(), "DDS (*.dds)"));
	});
	connect(pAddFolder, &QPushButton::clicked, [this]()
	{
		const QString folder = QFileDialog::getExistingDirectory(this, "Add Folder of DDS Files", AssetsFolder());
		if (folder.isEmpty())
		{
			return;
		}
		const SWaitCursor wait;
		QStringList paths;
		QDirIterator iterator(folder, QStringList() << "*.dds", QDir::Files, QDirIterator::Subdirectories);
		while (iterator.hasNext())
		{
			paths << iterator.next();
		}
		paths.sort(Qt::CaseInsensitive);
		AddDdsPaths(paths);
	});
	connect(pRemove, &QPushButton::clicked, [this]() { qDeleteAll(m_pDdsTree->selectedItems()); });
	connect(pClear, &QPushButton::clicked, [this]() { m_pDdsTree->clear(); });
	auto addTypedPath = [this]()
	{
		const QString path = m_pDdsGamePath->text().trimmed();
		if (!path.isEmpty())
		{
			AddDdsPaths(QStringList(path));
			m_pDdsGamePath->clear();
		}
	};
	connect(pAddPath, &QPushButton::clicked, addTypedPath);
	connect(m_pDdsGamePath, &QLineEdit::returnPressed, addTypedPath);
	pListButtons->addWidget(pAddFiles);
	pListButtons->addWidget(pAddFolder);
	pListButtons->addWidget(pClear);
	pListButtons->addWidget(pRemove);
	pListButtons->addWidget(m_pDdsGamePath, 1);
	pListButtons->addWidget(pAddPath);
	pInputLayout->addLayout(pListButtons);

	AddPathField(NamedRow(pInputLayout, "Output folder:"), m_pDdsOutput, "Empty: beside the DDS (needed for files inside a package)", true);
	m_pSplitChannels = CreateCheck("Split channels (normal + gloss, height)", false, "_ddna becomes _normal and _gloss, _displ becomes _height.");
	m_pDdsOverwrite = CreateCheck("Overwrite existing TIF", false, "");
	CFlowLayout* pChecks = new CFlowLayout();
	pInputLayout->addLayout(pChecks);
	pChecks->addWidget(m_pSplitChannels);
	pChecks->addWidget(m_pDdsOverwrite);
	pLayout->addWidget(pInputs, 1);

	QHBoxLayout* pButtons = new QHBoxLayout();
	pButtons->setSpacing(6);
	QPushButton* pExportDds = ActionButton("EXPORT TO TIF");
	m_pDdsCancel = ActionButton("CANCEL");
	m_pDdsCancel->hide();
	connect(pExportDds, &QPushButton::clicked, [this]() { OnExportDds(); });
	connect(m_pDdsCancel, &QPushButton::clicked, [this]() { OnCancel(); });
	pButtons->addWidget(pExportDds, 1);
	pButtons->addWidget(m_pDdsCancel);
	pLayout->addLayout(pButtons);

	m_statusLabels.push_back(StatusLabel());
	pLayout->addWidget(m_statusLabels.back());

	m_lockedWhileBusy.insert(m_lockedWhileBusy.end(), { pInputs, pExportDds });
	return pTab;
}

void CTextureToolkitWindow::OnCancel()
{
	Tasks::RequestCancel();
	SetStatus("Cancelling at the next safe point...");
}

void CTextureToolkitWindow::UseMaterial(CMaterial* pMaterial, const QString& error)
{
	if (pMaterial && pMaterial->IsPureChild() && pMaterial->GetParent())
	{
		pMaterial = pMaterial->GetParent();
	}
	if (!pMaterial || pMaterial->IsDummy())
	{
		SetStatus(error, true);
		return;
	}
	m_pMaterialPath->setText(QString::fromUtf8(pMaterial->GetName().c_str()) + ".mtl");
}

void CTextureToolkitWindow::UseCurrentMaterial()
{
	UseMaterial(GetIEditor()->GetMaterialManager()->GetCurrentMaterial(), "No material is selected in the Material Editor.");
}

void CTextureToolkitWindow::UseSelectionMaterial()
{
	CMaterial* pMaterial = nullptr;
	const ISelectionGroup* pSelection = GetIEditor()->GetISelectionGroup();
	for (int i = 0; pSelection && !pMaterial && i < pSelection->GetCount(); ++i)
	{
		pMaterial = static_cast<CMaterial*>(pSelection->GetObject(i)->GetRenderMaterial());
	}
	UseMaterial(pMaterial, "The selected objects have no material.");
}

void CTextureToolkitWindow::LoadSettings()
{
	QSettings settings(QSettings::IniFormat, QSettings::UserScope, "Crytek", "CRYENGINE");
	settings.beginGroup(kSettingsGroup);
	m_pSourceFolder->setText(settings.value("SourceFolder").toString());
	m_pDestinationFolder->setText(settings.value("DestinationFolder").toString());
	m_pSearchFolder->setText(settings.value("SearchFolder").toString());
	m_pMaterialPath->setText(settings.value("MaterialPath").toString());
	m_pDdsOutput->setText(settings.value("DdsOutputFolder").toString());
	settings.endGroup();
}

void CTextureToolkitWindow::SaveSettings() const
{
	QSettings settings(QSettings::IniFormat, QSettings::UserScope, "Crytek", "CRYENGINE");
	settings.beginGroup(kSettingsGroup);
	settings.setValue("SourceFolder", m_pSourceFolder->text());
	settings.setValue("DestinationFolder", m_pDestinationFolder->text());
	settings.setValue("SearchFolder", m_pSearchFolder->text());
	settings.setValue("MaterialPath", m_pMaterialPath->text());
	settings.setValue("DdsOutputFolder", m_pDdsOutput->text());
	settings.endGroup();
}

void CTextureToolkitWindow::UpdateBusyState()
{
	const bool busy = Tasks::IsBusy();
	for (QWidget* pWidget : m_lockedWhileBusy)
	{
		pWidget->setEnabled(!busy);
	}
	if (QTabBar* pTabBar = m_pTabs->findChild<QTabBar*>())
	{
		pTabBar->setEnabled(!busy);
	}
	const bool canCancel = busy && !Tasks::IsCancelRequested();
	m_pCancel->setEnabled(canCancel);
	m_pDdsCancel->setEnabled(canCancel);
	m_pDdsCancel->setVisible(busy);
	if (!busy)
	{
		m_pProgress->setRange(0, 100);
		m_pProgress->reset();
		return;
	}
	const int total = Tasks::GetProgressTotal();
	// A zero range shows an indeterminate bar until the job knows how much there is to do.
	m_pProgress->setRange(0, std::max(total, 0));
	if (total > 0)
	{
		m_pProgress->setValue(std::min(Tasks::GetProgressDone(), total));
	}
	const QString message = Tasks::GetProgressMessage();
	if (!message.isEmpty() && !Tasks::IsCancelRequested())
	{
		SetStatus(message);
	}
}

void CTextureToolkitWindow::SetStatus(const QString& text, bool isError)
{
	// Each tab keeps its own status, so a message shows on the tab it was raised from.
	const size_t tab = static_cast<size_t>(std::max(m_pTabs->currentIndex(), 0));
	if (tab < m_statusLabels.size())
	{
		QLabel* pLabel = m_statusLabels[tab];
		pLabel->setText("Status: " + text);
		pLabel->setToolTip(text);
		pLabel->setProperty("error", isError);
		pLabel->style()->unpolish(pLabel);
		pLabel->style()->polish(pLabel);
	}
}

void CTextureToolkitWindow::ExportTable(const QTreeWidget* pTree)
{
	if (!pTree->topLevelItemCount())
	{
		SetStatus("There is nothing to export yet.", true);
		return;
	}
	const QString path = QFileDialog::getSaveFileName(this, "Export CSV", AssetsFolder(), "CSV Report (*.csv)");
	if (path.isEmpty())
	{
		return;
	}
	QFile file(path);
	if (!file.open(QIODevice::WriteOnly | QIODevice::Text))
	{
		SetStatus("Could not write " + path, true);
		return;
	}
	QTextStream stream(&file);
	stream.setCodec("UTF-8");
	stream.setGenerateByteOrderMark(true);
	for (int row = -1; row < pTree->topLevelItemCount(); ++row)
	{
		const QTreeWidgetItem* pItem = row < 0 ? pTree->headerItem() : pTree->topLevelItem(row);
		QStringList fields;
		for (int column = 0; column < pTree->columnCount(); ++column)
		{
			const bool applyCell = pTree == m_pLinkTree && column == eLinkColumn_Apply && row >= 0;
			fields << CsvField(applyCell ? QString(pItem->checkState(column) == Qt::Checked ? "yes" : "no") : pItem->text(column));
		}
		stream << fields.join(',') << '\n';
	}
	SetStatus("Exported " + path);
}

SConvertOptions CTextureToolkitWindow::ReadConvertOptions() const
{
	SConvertOptions options;
	options.naming = static_cast<ENaming>(m_pNaming->currentData().toInt());
	options.recursive = m_pRecursive->isChecked();
	options.convertMetalRough = m_pMetalRough->isChecked();
	options.linearPhysical = m_pLinearPhysical->isChecked();
	options.dielectricSpecular = static_cast<float>(m_pDielectric->value());
	options.multiplyOcclusion = m_pOcclusion->isChecked();
	options.opacityInAlbedoAlpha = m_pOpacity->isChecked();
	options.greenFlip = static_cast<EGreenFlip>(m_pGreenFlip->currentData().toInt());
	options.roughnessIsSrgb = m_pRoughnessSrgb->isChecked();
	options.resizeMismatched = m_pResize->isChecked();
	options.defaultGloss = static_cast<float>(m_pDefaultGloss->value());
	options.normalWithoutGlossAsDdn = m_pNormalAsDdn->isChecked();
	// Code Modification - Texture Toolkit Normal From Height
	options.normalFromHeight = m_pNormalFromHeight->isChecked();
	options.normalFromHeightStrength = static_cast<float>(m_pNormalFromHeightStrength->value());
	// End of Code Modification - Texture Toolkit Normal From Height
	options.existing = static_cast<EExistingOutput>(m_pExisting->currentData().toInt());
	options.sourcePolicy = static_cast<ESourcePolicy>(m_pSourcePolicy->currentData().toInt());
	options.testWithResourceCompiler = m_pTestCompiler->isChecked();
	return options;
}

// Returns false when the window was destroyed or the folder could not be scanned. The caller owns the job slot.
bool CTextureToolkitWindow::PlanSets(SConvertReport& report, const SConvertOptions& options)
{
	const QString source = QDir::fromNativeSeparators(m_pSourceFolder->text().trimmed());
	const QString destination = QDir::fromNativeSeparators(m_pDestinationFolder->text().trimmed());
	if (source.isEmpty() || !QFileInfo(source).isDir())
	{
		SetStatus("Choose an existing source folder.", true);
		return false;
	}
	SaveSettings();
	SetStatus("Analyzing...");

	const QPointer<CTextureToolkitWindow> pSelf(this);
	SConvertReport planned;
	const bool completed = Tasks::RunInBackground([&planned, &source, &destination, &options]()
	{
		planned = PlanFolder(source, destination, options);
	});
	if (!pSelf)
	{
		return false;
	}
	if (!completed)
	{
		SetStatus("An unexpected error stopped the analysis.", true);
		return false;
	}
	report = planned;
	SetLastReport(report);
	ShowReport(report);
	if (!report.error.isEmpty())
	{
		SetStatus(report.error, true);
		return false;
	}
	return true;
}

void CTextureToolkitWindow::ShowReport(const SConvertReport& report)
{
	m_shownReport = report;
	m_pSetTree->clear();
	const QDir root(report.sourceFolder);
	QStringList log;
	log << QString("Source: %1").arg(report.sourceFolder);
	log << QString("Destination: %1").arg(report.destinationFolder.isEmpty() ? QString("beside each source") : report.destinationFolder);
	log << QString("%1. Planned %2, converted %3, skipped %4, failed %5, unmatched %6.")
		.arg(report.cancelled ? "Cancelled" : (report.dryRun ? "Analysis only" : "Conversion"))
		.arg(report.Count(ESetStatus::Planned))
		.arg(report.Count(ESetStatus::Converted))
		.arg(report.Count(ESetStatus::Skipped))
		.arg(report.Count(ESetStatus::Failed))
		.arg(report.unmatched.size());
	if (!report.error.isEmpty())
	{
		log << "Error: " + report.error;
	}

	for (const SSetPlan& plan : report.sets)
	{
		const QString base = QString::fromUtf8(plan.set.base.c_str());
		QStringList outputs;
		for (const SPlannedOutput& output : plan.outputs)
		{
			outputs << QFileInfo(output.path).fileName() + (report.dryRun && output.exists ? " (exists)" : "");
		}
		QStringList notes = plan.warnings;
		if (!plan.error.isEmpty())
		{
			notes.prepend(plan.error);
		}

		QTreeWidgetItem* pItem = new QTreeWidgetItem(m_pSetTree);
		pItem->setText(eSetColumn_Set, base);
		pItem->setText(eSetColumn_Maps, MapNames(plan.sources, base));
		pItem->setText(eSetColumn_Outputs, outputs.isEmpty() ? QString("-") : outputs.join(", "));
		pItem->setText(eSetColumn_Status, notes.isEmpty() ? GetStatusName(plan.status) : GetStatusName(plan.status) + ": " + notes.first());
		pItem->setForeground(eSetColumn_Status, plan.status == ESetStatus::Failed ? kBadColor : (notes.isEmpty() ? kGoodColor : kWarningColor));
		pItem->setToolTip(eSetColumn_Set, root.relativeFilePath(QString::fromUtf8(plan.set.folder.c_str())));
		pItem->setToolTip(eSetColumn_Maps, plan.sources.join('\n'));
		pItem->setToolTip(eSetColumn_Outputs, outputs.join('\n'));
		pItem->setToolTip(eSetColumn_Status, notes.join('\n'));
		pItem->setData(0, kSourcesRole, plan.sources);

		log << QString("[%1] %2: %3").arg(GetStatusName(plan.status), base, outputs.join(", "));
		for (const QString& note : notes)
		{
			log << "    " + note;
		}
	}

	for (const QString& path : report.unmatched)
	{
		QTreeWidgetItem* pItem = new QTreeWidgetItem(m_pSetTree);
		pItem->setText(eSetColumn_Maps, QFileInfo(path).fileName());
		pItem->setToolTip(eSetColumn_Maps, root.relativeFilePath(path));
		pItem->setText(eSetColumn_Status, "Unmatched");
		pItem->setData(0, kSourcesRole, QStringList(path));
		log << "[Unmatched] " + path;
	}
	for (const QString& path : report.movedSources)
	{
		log << "[Source handled] " + path;
	}
	m_pConvertLog->setPlainText(log.join('\n'));
}

void CTextureToolkitWindow::OnAnalyze()
{
	const CJobScope job;
	if (!job.IsOwner())
	{
		SetStatus("Another job is running.", true);
		return;
	}
	SConvertReport report;
	const QPointer<CTextureToolkitWindow> pSelf(this);
	if (PlanSets(report, ReadConvertOptions()) && pSelf)
	{
		SetStatus(QString("%1 set(s) found. Nothing was written.").arg(static_cast<int>(report.sets.size())));
	}
}

bool CTextureToolkitWindow::ConfirmConversion(const SConvertReport& report, const SConvertOptions& options)
{
	// The same switch that guards the Asset Browser texture conversion, so one setting silences both prompts.
	const ICVar* pConfirm = gEnv->pConsole->GetCVar("ed_ConfirmTextureConversion");
	if (pConfirm && pConfirm->GetIVal() == 0)
	{
		return true;
	}

	QStringList sources;
	QStringList overwritten;
	QSet<QString> seen;
	qint64 bytes = 0;
	// The pipeline never moves a map that a set which keeps its files still needs, so do not list it.
	for (const SSetPlan& plan : report.sets)
	{
		const bool releases = !plan.keepSources
			&& (plan.status == ESetStatus::Planned || (plan.status == ESetStatus::Skipped && plan.nothingToDo));
		if (!releases)
		{
			for (const auto& map : plan.set.maps)
			{
				seen.insert(QDir::fromNativeSeparators(QString::fromUtf8(map.second.path.c_str())).toLower());
			}
		}
	}
	for (const SSetPlan& plan : report.sets)
	{
		if (plan.status != ESetStatus::Planned || !plan.error.isEmpty())
		{
			continue;
		}
		for (const QString& source : plan.sources)
		{
			// Maps shared between sets are listed once.
			const QString key = QDir::fromNativeSeparators(source).toLower();
			if (!seen.contains(key))
			{
				seen.insert(key);
				sources << QDir::toNativeSeparators(source);
				bytes += QFileInfo(source).size();
			}
		}
		for (const SPlannedOutput& output : plan.outputs)
		{
			if (output.exists && options.existing == EExistingOutput::Overwrite)
			{
				overwritten << QDir::toNativeSeparators(output.path);
			}
		}
	}

	const bool remove = options.sourcePolicy == ESourcePolicy::Delete;
	QString text = QString("Convert %1 set(s)?").arg(report.Count(ESetStatus::Planned));
	QString details;
	if (options.sourcePolicy == ESourcePolicy::Keep)
	{
		text += "\n\nSource files stay where they are.";
	}
	else
	{
		text += QString("\n\n%1 source file(s), %2 MB, will be %3. Files of sets that fail stay in place.")
			.arg(sources.size())
			.arg(bytes / (1024.0 * 1024.0), 0, 'f', 1)
			.arg(remove ? "DELETED after a verified backup" : "moved to _SourceTextures after a verified backup");
		if (remove)
		{
			text += " Only files inside the project assets are deleted.";
		}
		details += (remove ? "To delete:\n" : "To move:\n") + sources.join('\n');
	}
	if (!overwritten.isEmpty())
	{
		text += QString("\n%1 existing output file(s) will be overwritten after a backup.").arg(overwritten.size());
		details += (details.isEmpty() ? "To overwrite:\n" : "\n\nTo overwrite:\n") + overwritten.join('\n');
	}

	QMessageBox prompt(remove ? QMessageBox::Warning : QMessageBox::Question, "Texture Toolkit", text, QMessageBox::Yes | QMessageBox::No, this);
	prompt.setDefaultButton(QMessageBox::No);
	prompt.setDetailedText(details);
	return prompt.exec() == QMessageBox::Yes;
}

void CTextureToolkitWindow::OnConvert()
{
	const CJobScope job;
	if (!job.IsOwner())
	{
		SetStatus("Another job is running.", true);
		return;
	}
	// Plan again so that what is confirmed matches the folder and the options as they are now.
	const SConvertOptions options = ReadConvertOptions();
	SConvertReport report;
	const QPointer<CTextureToolkitWindow> pSelf(this);
	if (!PlanSets(report, options) || !pSelf)
	{
		return;
	}
	if (Tasks::IsCancelRequested() || !report.Count(ESetStatus::Planned))
	{
		SetStatus(Tasks::IsCancelRequested() ? "Cancelled. Nothing was written." : "There is nothing to convert.");
		return;
	}
	if (!ConfirmConversion(report, options) || !pSelf)
	{
		return;
	}

	SetStatus("Converting...");
	// Release the previewed file before the job may move it.
	m_pPreviewFile->clear();
	report.dryRun = false;
	const bool completed = Tasks::RunInBackground([&report, &options]()
	{
		ExecutePlan(report, options);
	});
	SetLastReport(report);
	if (!pSelf)
	{
		return;
	}
	ShowReport(report);
	const int failed = report.Count(ESetStatus::Failed);
	if (!completed || !report.error.isEmpty())
	{
		SetStatus(completed ? report.error : QString("An unexpected error stopped the conversion."), true);
		return;
	}
	SetStatus(QString("%1: %2 converted, %3 skipped, %4 failed.")
		.arg(report.cancelled ? "Cancelled" : "Done")
		.arg(report.Count(ESetStatus::Converted))
		.arg(report.Count(ESetStatus::Skipped))
		.arg(failed), failed > 0);
}

void CTextureToolkitWindow::OnRestoreLast()
{
	const CJobScope job;
	if (!job.IsOwner())
	{
		SetStatus("Another job is running.", true);
		return;
	}
	// Operations that only created files record nothing, so show which one would be undone.
	QString when;
	QStringList files;
	QString describeError;
	if (!DescribeLastOperation(when, files, describeError))
	{
		SetStatus(describeError, true);
		return;
	}
	const QPointer<CTextureToolkitWindow> pSelf(this);
	QMessageBox prompt(QMessageBox::Question, "Texture Toolkit",
	                   QString("Restore the %1 file(s) changed by the operation of %2?").arg(files.size()).arg(when),
	                   QMessageBox::Yes | QMessageBox::No, this);
	prompt.setDefaultButton(QMessageBox::No);
	prompt.setDetailedText(files.join('\n'));
	if (prompt.exec() != QMessageBox::Yes || !pSelf)
	{
		return;
	}

	QStringList restored;
	QString error;
	bool succeeded = false;
	const bool completed = Tasks::RunInBackground([&restored, &error, &succeeded]()
	{
		succeeded = RestoreLastOperation(restored, error);
	});
	if (!pSelf)
	{
		return;
	}
	QStringList log;
	log << QString("Restored %1 file(s).").arg(restored.size()) << restored;
	if (!error.isEmpty())
	{
		log << "Error: " + error;
	}
	m_pConvertLog->setPlainText(log.join('\n'));
	if (completed && succeeded)
	{
		SetStatus(QString("Restored %1 file(s).").arg(restored.size()));
	}
	else
	{
		SetStatus(error.isEmpty() ? QString("The restore failed.") : error, true);
	}
}

void CTextureToolkitWindow::OnExportConvertCsv()
{
	if (m_shownReport.sets.empty() && m_shownReport.unmatched.isEmpty())
	{
		SetStatus("Run Analyze or Convert first.", true);
		return;
	}
	const QString path = QFileDialog::getSaveFileName(this, "Export CSV", AssetsFolder(), "CSV Report (*.csv)");
	if (path.isEmpty())
	{
		return;
	}
	QString error;
	const bool written = WriteReportCsv(m_shownReport, path, error);
	SetStatus(written ? "Exported " + path : error, !written);
}

void CTextureToolkitWindow::OnSetSelected()
{
	const QList<QTreeWidgetItem*> selected = m_pSetTree->selectedItems();
	m_pPreviewFile->clear();
	m_pPreviewFile->setVisible(!selected.isEmpty());
	if (selected.isEmpty())
	{
		return;
	}
	for (const QString& path : selected.first()->data(0, kSourcesRole).toStringList())
	{
		m_pPreviewFile->addItem(QFileInfo(path).fileName(), path);
	}
}

void CTextureToolkitWindow::LoadPreview(const QString& path)
{
	m_previewImage = QImage();
	m_pPreviewInfo->clear();
	m_pPreview->setPixmap(QPixmap());
	// No decoding while a job runs: it may be writing or moving the same file.
	if (path.isEmpty() || Tasks::IsBusy())
	{
		m_pPreview->setText("Select a set.");
		return;
	}

	const SWaitCursor wait;
	SImage image;
	QString error;
	if (!LoadSourceImage(path, image, error) || !image.IsValid())
	{
		m_pPreview->setText("No preview.");
		m_pPreviewInfo->setText(error.isEmpty() ? QString("The file is not available.") : error);
		m_pPreviewInfo->setToolTip(m_pPreviewInfo->text());
		return;
	}
	m_previewImage = ReduceForPreview(image);
	m_previewHasAlpha = image.channels == 2 || image.channels == 4;
	m_pPreviewInfo->setText(QString("%1 x %2, %3 channel(s), %4 bit").arg(image.width).arg(image.height).arg(image.channels).arg(image.sourceBits));
	m_pPreviewInfo->setToolTip(path);
	RefreshPreview();
}

void CTextureToolkitWindow::RefreshPreview()
{
	if (m_previewImage.isNull())
	{
		return;
	}
	const int mode = m_pPreviewChannel->currentIndex();
	if (mode == 1 && !m_previewHasAlpha)
	{
		m_pPreview->setPixmap(QPixmap());
		m_pPreview->setText("No alpha channel.");
		return;
	}

	QImage shown(m_previewImage.size(), QImage::Format_ARGB32);
	for (int y = 0; y < shown.height(); ++y)
	{
		const QRgb* pSource = reinterpret_cast<const QRgb*>(m_previewImage.constScanLine(y));
		QRgb* pTarget = reinterpret_cast<QRgb*>(shown.scanLine(y));
		for (int x = 0; x < shown.width(); ++x)
		{
			const QRgb pixel = pSource[x];
			switch (mode)
			{
			case 1:
				pTarget[x] = qRgb(qAlpha(pixel), qAlpha(pixel), qAlpha(pixel));
				break;
			case 2:
				pTarget[x] = qRgb(qRed(pixel), qRed(pixel), qRed(pixel));
				break;
			case 3:
				pTarget[x] = qRgb(qGreen(pixel), qGreen(pixel), qGreen(pixel));
				break;
			case 4:
				pTarget[x] = qRgb(qBlue(pixel), qBlue(pixel), qBlue(pixel));
				break;
			case 5:
				pTarget[x] = pixel;
				break;
			default:
				pTarget[x] = qRgb(qRed(pixel), qGreen(pixel), qBlue(pixel));
				break;
			}
		}
	}

	// A checker behind the image makes transparency visible in the last mode.
	QImage canvas(shown.size(), QImage::Format_RGB32);
	QPainter painter(&canvas);
	const int cell = 12;
	for (int y = 0; y < canvas.height(); y += cell)
	{
		for (int x = 0; x < canvas.width(); x += cell)
		{
			painter.fillRect(x, y, cell, cell, ((x + y) / cell) & 1 ? QColor(90, 90, 90) : QColor(140, 140, 140));
		}
	}
	painter.drawImage(0, 0, shown);
	painter.end();

	QPixmap pixmap = QPixmap::fromImage(canvas);
	const QSize available = m_pPreview->size();
	if (pixmap.width() > available.width() || pixmap.height() > available.height())
	{
		pixmap = pixmap.scaled(available, Qt::KeepAspectRatio, Qt::SmoothTransformation);
	}
	m_pPreview->setPixmap(pixmap);
}

void CTextureToolkitWindow::OnFindTextures()
{
	const CJobScope job;
	if (!job.IsOwner())
	{
		SetStatus("Another job is running.", true);
		return;
	}
	SaveSettings();
	m_linkOptions.searchFolder = QDir::fromNativeSeparators(m_pSearchFolder->text().trimmed());
	m_linkOptions.acceptNonStandardNames = m_pNonStandard->isChecked();
	m_linkOptions.adjustMaterialParameters = m_pAdjustMaterial->isChecked();
	m_linkOptions.enableHeightFeature = m_pHeightFeature->isChecked();
	m_linkOptions.minConfidence = static_cast<float>(m_pMinConfidence->value() / 100.0);

	SetStatus("Searching textures...");
	const QString material = QDir::fromNativeSeparators(m_pMaterialPath->text().trimmed());
	const QPointer<CTextureToolkitWindow> pSelf(this);
	SLinkResult result;
	{
		const SWaitCursor wait;
		result = ProposeLinks(material, m_linkOptions);
	}
	if (!pSelf)
	{
		return;
	}
	m_linkResult = result;
	ShowLinks();
	if (!result.error.isEmpty())
	{
		SetStatus(result.error, true);
		return;
	}
	SetStatus(QString("%1 proposal(s) for %2").arg(static_cast<int>(result.proposals.size())).arg(result.material));
}

void CTextureToolkitWindow::ShowLinks()
{
	m_pLinkTree->clear();
	QStringList log;
	log << "Material: " + m_linkResult.material;
	for (const SSlotProposal& proposal : m_linkResult.proposals)
	{
		QTreeWidgetItem* pItem = new QTreeWidgetItem(m_pLinkTree);
		pItem->setText(eLinkColumn_Material, proposal.materialName);
		pItem->setText(eLinkColumn_Slot, proposal.slot);
		pItem->setText(eLinkColumn_Current, proposal.currentFile);
		pItem->setText(eLinkColumn_Proposed, proposal.proposedFile);
		pItem->setText(eLinkColumn_Confidence, QString("%1%").arg(qRound(proposal.confidence * 100.0f)));
		pItem->setForeground(eLinkColumn_Confidence, proposal.confidence >= m_linkOptions.minConfidence ? kGoodColor : kWarningColor);
		pItem->setToolTip(eLinkColumn_Current, proposal.currentFile);
		pItem->setToolTip(eLinkColumn_Proposed, proposal.proposedFile);
		pItem->setCheckState(eLinkColumn_Apply, proposal.selected ? Qt::Checked : Qt::Unchecked);
		log << QString("%1 | %2 | %3 -> %4 (%5)")
			.arg(proposal.materialName, proposal.slot, proposal.currentFile, proposal.proposedFile)
			.arg(proposal.confidence, 0, 'f', 2);
	}
	for (const QString& warning : m_linkResult.warnings)
	{
		log << "Warning: " + warning;
	}
	if (!m_linkResult.error.isEmpty())
	{
		log << "Error: " + m_linkResult.error;
	}
	m_pLinkLog->setPlainText(log.join('\n'));
	m_pApplyLinks->setEnabled(m_linkResult.error.isEmpty() && !m_linkResult.proposals.empty());
	m_pPreviewLinks->setEnabled(m_pApplyLinks->isEnabled());
}

// The table is never sorted, so its rows match the proposals by index.
int CTextureToolkitWindow::ReadCheckedProposals()
{
	int selected = 0;
	const int count = std::min(m_pLinkTree->topLevelItemCount(), static_cast<int>(m_linkResult.proposals.size()));
	for (int row = 0; row < count; ++row)
	{
		const bool checked = m_pLinkTree->topLevelItem(row)->checkState(eLinkColumn_Apply) == Qt::Checked;
		m_linkResult.proposals[row].selected = checked;
		selected += checked ? 1 : 0;
	}
	return selected;
}

void CTextureToolkitWindow::OnPreviewLinks()
{
	const CJobScope job;
	if (!job.IsOwner())
	{
		SetStatus("Another job is running.", true);
		return;
	}
	if (!ReadCheckedProposals())
	{
		SetStatus("Check at least one proposal.", true);
		return;
	}

	const QPointer<CTextureToolkitWindow> pSelf(this);
	SLinkResult result = m_linkResult;
	QString error;
	const bool applied = PreviewLinks(result, m_linkOptions, error);
	if (!pSelf)
	{
		return;
	}
	// The Material Editor saves a modified material when another one is selected, so say so.
	const QString message = applied
		? QString("Preview applied, not saved. Undo reverts it; selecting another material saves it.")
		: "Error: " + error;
	m_pLinkLog->appendPlainText(message);
	SetStatus(message, !applied);
}

void CTextureToolkitWindow::OnApplyLinks()
{
	const CJobScope job;
	if (!job.IsOwner())
	{
		SetStatus("Another job is running.", true);
		return;
	}
	const int selected = ReadCheckedProposals();
	if (!selected)
	{
		SetStatus("Check at least one proposal.", true);
		return;
	}

	const QPointer<CTextureToolkitWindow> pSelf(this);
	SLinkResult result = m_linkResult;
	QString error;
	const bool applied = ApplyLinks(result, m_linkOptions, error);
	if (!pSelf)
	{
		return;
	}
	m_pLinkLog->appendPlainText(applied
		? QString("Applied %1 slot(s) and saved.").arg(selected)
		: "Error: " + error);
	for (const QString& warning : result.warnings)
	{
		if (!m_linkResult.warnings.contains(warning))
		{
			m_pLinkLog->appendPlainText("Warning: " + warning);
		}
	}
	m_linkResult = result;
	// The current files in the table are stale after applying, so a new search is required first.
	m_pApplyLinks->setEnabled(!applied);
	m_pPreviewLinks->setEnabled(!applied);
	SetStatus(applied ? "Material saved: " + result.material : error, !applied);
}

void CTextureToolkitWindow::AddDdsPaths(const QStringList& paths)
{
	QSet<QString> listed;
	for (int row = 0; row < m_pDdsTree->topLevelItemCount(); ++row)
	{
		listed.insert(m_pDdsTree->topLevelItem(row)->text(eDdsColumn_File).toLower());
	}
	const QDir assets(AssetsFolder());
	for (const QString& path : paths)
	{
		const QString clean = QDir::fromNativeSeparators(path);
		if (!listed.contains(clean.toLower()))
		{
			listed.insert(clean.toLower());
			const bool loose = QFileInfo(assets.absoluteFilePath(clean)).isFile();
			QTreeWidgetItem* pItem = new QTreeWidgetItem(m_pDdsTree);
			pItem->setText(eDdsColumn_File, clean);
			pItem->setText(eDdsColumn_Source, loose ? "folder" : "package (.pak)");
			pItem->setText(eDdsColumn_Format, DdsFormatName(clean));
			pItem->setText(eDdsColumn_Output, QFileInfo(clean).completeBaseName() + ".tif");
			pItem->setToolTip(eDdsColumn_File, clean);
		}
	}
}

void CTextureToolkitWindow::OnExportDds()
{
	const CJobScope job;
	if (!job.IsOwner())
	{
		SetStatus("Another job is running.", true);
		return;
	}
	QStringList paths;
	for (int row = 0; row < m_pDdsTree->topLevelItemCount(); ++row)
	{
		paths << m_pDdsTree->topLevelItem(row)->text(eDdsColumn_File);
	}
	if (paths.isEmpty())
	{
		SetStatus("Add at least one DDS file.", true);
		return;
	}
	SaveSettings();

	SDdsExportOptions options;
	options.outputFolder = QDir::fromNativeSeparators(m_pDdsOutput->text().trimmed());
	options.splitChannels = m_pSplitChannels->isChecked();
	options.overwrite = m_pDdsOverwrite->isChecked();

	const QPointer<CTextureToolkitWindow> pSelf(this);
	CDdsExportBatch batch;
	int exported = 0;
	int failed = 0;
	for (int i = 0; i < paths.size() && !Tasks::IsCancelRequested(); ++i)
	{
		// The export runs on the main thread, so let the progress bar and Cancel react between files.
		Tasks::SetProgress(i, paths.size(), "Exporting " + QFileInfo(paths[i]).fileName());
		UpdateBusyState();
		QCoreApplication::processEvents();
		if (!pSelf)
		{
			return;
		}
		if (Tasks::IsCancelRequested())
		{
			break;
		}
		const SDdsExportResult result = batch.Export(paths[i], options);
		if (!pSelf)
		{
			return;
		}
		(result.error.isEmpty() ? exported : failed) += 1;

		// The list is locked while exporting, so the row index still matches the path.
		if (QTreeWidgetItem* pItem = m_pDdsTree->topLevelItem(i))
		{
			const bool succeeded = result.error.isEmpty();
			pItem->setText(eDdsColumn_Output, succeeded ? FileNames(result.written).join(", ") : result.error);
			pItem->setToolTip(eDdsColumn_Output, succeeded ? result.written.join('\n') : result.error);
			pItem->setForeground(eDdsColumn_Output, succeeded ? kGoodColor : kBadColor);
		}
	}
	QString commitError;
	if (!batch.Commit(commitError))
	{
		SetStatus(commitError, true);
		return;
	}
	SetStatus(QString("%1: %2 exported, %3 failed.").arg(Tasks::IsCancelRequested() ? "Cancelled" : "Done").arg(exported).arg(failed), failed > 0);
}
// End of Code Modification - Texture Toolkit Window
