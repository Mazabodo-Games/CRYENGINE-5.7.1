// Copyright 2026 Mazabodo. Custom addition to CRYENGINE 5.7.1, shared with the CRYENGINE community.
// Anyone interested is welcome to use and improve it.

// Code Modification - LOD Generator: Implement the complete Qt workflow shell with a real CGF preview and inspectable LOD chain.
#include "StdAfx.h"
#include "LODGeneratorWindow.h"
#include "LODPreviewWidget.h"
#include "MeshoptimizerBackend.h"
#include "VoxelRemeshBackend.h"
#include "NormalTransferBackend.h"
#include "XAtlasBackend.h"
#include "BillboardBackend.h" // Code Modification - LOD Generator Billboard LOD: plane-based last LOD.
#include "MaterialBakeBackend.h"
#include "LODGeneratorTasks.h" // Code Modification - LOD Generator Background Tasks: worker thread and cancel.

#include <Cry3DEngine/IStatObj.h>
#include <Cry3DEngine/IIndexedMesh.h> // Code Modification - LOD Generator Compound Source Count: merged index counts.
#include <Cry3DEngine/IMaterial.h>
#include <CryRenderer/IShader.h>
#include <CryRenderer/ITexture.h>
// Code Modification - LOD Generator: Resolve disk paths against the active project's assets.
#include <PathUtils.h>

#include <QCheckBox>
#include <QComboBox>
#include <QDir>
#include <QFile>
#include <QFileDialog>
#include <QFileInfo>
#include <QFormLayout>
#include <QFrame>
#include <QGridLayout>
#include <QGroupBox>
#include <QHeaderView>
#include <QImageReader>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QMessageBox>
#include <QProgressBar>
#include <QPushButton>
#include <QScrollArea>
#include <QSettings>
#include <QSlider>
#include <QSpinBox>
#include <QStyle>
#include <QDoubleSpinBox>
#include <QSplitter>
#include <QTabWidget>
#include <QToolButton>
#include <QTreeWidget>
#include <QVBoxLayout>
// Code Modification - LOD Generator Cancel and Batch: Progress polling, batch queue, report and scripting status.
#include <QCoreApplication>
#include <QDirIterator>
#include <QElapsedTimer>
#include <QEventLoop>
#include <QJsonArray>
#include <set> // Code Modification - LOD Generator Python Commands: used sub-material ids in the status report.
#include <QJsonDocument>
#include <QJsonObject>
#include <QRegularExpression>
#include <QSignalBlocker>
#include <QTextStream>
#include <QTimer>
// End of Code Modification - LOD Generator Cancel and Batch

REGISTER_VIEWPANE_FACTORY(CLODGeneratorWindow, "LOD Generator", "Tools", false)

namespace
{
enum EGeometryMethod
{
	eGeometryMethod_AttributeAware = 0,
	eGeometryMethod_VoxelRemesh
};

bool GeometryMethodRequiresBake(const QComboBox* pGeometryMethod)
{
	return pGeometryMethod && pGeometryMethod->currentIndex() != eGeometryMethod_AttributeAware;
}

static const char* kSettingsOrganization = "Crytek";
static const char* kSettingsApplication = "CRYENGINE";
static const char* kSettingsGroup = "LODGenerator";
static const char* kLastSourceDirectoryKey = "LastSourceDirectory";

// Code Modification - LOD Generator Per-LOD Authoring: Keep the editable chain
// configuration in item roles so rebuilding widgets never changes its meaning.
enum ELodTreeColumn
{
	eLodColumn_Name = 0,
	eLodColumn_Triangles,
	eLodColumn_Target,
	eLodColumn_Materials,
	eLodColumn_Resolution,
	eLodColumn_TextureSource,
	eLodColumn_Status,
	eLodColumn_Count
};

enum ELodItemRole
{
	eLodRole_Id = Qt::UserRole,
	eLodRole_TargetRatio,
	eLodRole_MaterialCount,
	eLodRole_Resolution,
	eLodRole_TextureSourceLod,
	eLodRole_MaterialAutomatic,
	eLodRole_ResolutionAutomatic
};

int ResolveTextureOwnerLod(QTreeWidget* pTree, int sourceLod)
{
	int resolvedLod = sourceLod;
	for (int guard = 0; pTree && resolvedLod > 0 && guard < pTree->topLevelItemCount(); ++guard)
	{
		QTreeWidgetItem* pSourceItem = pTree->topLevelItem(resolvedLod);
		if (!pSourceItem)
		{
			break;
		}
		const int inheritedSource =
			pSourceItem->data(eLodColumn_Name, eLodRole_TextureSourceLod).toInt();
		if (inheritedSource <= 0 || inheritedSource == resolvedLod)
		{
			break;
		}
		resolvedLod = inheritedSource;
	}
	return resolvedLod;
}
// End of Code Modification - LOD Generator Per-LOD Authoring

QString GetDefaultSourceDirectory()
{
	const QString gameFolder = QString::fromUtf8(PathUtil::GetGameProjectAssetsPath());
	const QString objectsFolder = QDir(gameFolder).filePath("Objects");
	return QDir(objectsFolder).exists() ? objectsFolder : gameFolder;
}

QString GetPersistedSourceDirectory()
{
	QSettings settings(
		QSettings::IniFormat,
		QSettings::UserScope,
		kSettingsOrganization,
		kSettingsApplication);
	settings.beginGroup(kSettingsGroup);
	const QString directory = settings.value(kLastSourceDirectoryKey).toString();
	settings.endGroup();
	return QDir(directory).exists() ? QDir(directory).absolutePath() : GetDefaultSourceDirectory();
}

void SavePersistedSourceDirectory(const QString& sourcePath)
{
	const QString directory = QFileInfo(sourcePath).absolutePath();
	if (!QDir(directory).exists())
	{
		return;
	}

	// Code Modification - LOD Generator Browser Persistence: Store the last valid
	// source folder in user-scoped settings so Browse resumes there after an editor
	// restart or system reboot without modifying the project configuration.
	QSettings settings(
		QSettings::IniFormat,
		QSettings::UserScope,
		kSettingsOrganization,
		kSettingsApplication);
	settings.beginGroup(kSettingsGroup);
	settings.setValue(kLastSourceDirectoryKey, QDir(directory).absolutePath());
	settings.endGroup();
	settings.sync();
	// End of Code Modification - LOD Generator Browser Persistence
}

int GetTextureSourceResolution(const SEfResTexture* pTexture)
{
	if (!pTexture || pTexture->m_Name.empty())
	{
		return 0;
	}

	// Code Modification - LOD Generator Source Resolution: The runtime DDS may have
	// an RC reduction relative to its authored TIFF. Read the source image first so
	// the automatic LOD ramp starts from the artist's real resolution, while keeping
	// the loaded DDS dimensions as a fallback for assets without a source TIFF.
	const string sourceTifGamePath = PathUtil::ReplaceExtension(pTexture->m_Name, "tif");
	QString sourceTifPath = QString::fromUtf8(sourceTifGamePath.c_str());
	if (QFileInfo(sourceTifPath).isRelative())
	{
		sourceTifPath = QDir(QString::fromUtf8(PathUtil::GetGameProjectAssetsPath())).filePath(sourceTifPath);
	}
	if (QFileInfo::exists(sourceTifPath))
	{
		// Reading only the header avoids decoding multi-megabyte source pixels while
		// Use Selected rebuilds the automatic LOD plan on the editor UI thread.
		QImageReader sourceReader(sourceTifPath);
		const QSize sourceSize = sourceReader.size();
		if (sourceSize.isValid())
		{
			return max(sourceSize.width(), sourceSize.height());
		}
	}
	// End of Code Modification - LOD Generator Source Resolution

	ITexture* pRuntimeTexture = pTexture ? pTexture->m_Sampler.m_pITex : nullptr;
	return pRuntimeTexture ? max(pRuntimeTexture->GetWidth(), pRuntimeTexture->GetHeight()) : 0;
}

int GetMaterialSourceResolution(IMaterial* pRootMaterial)
{
	if (!pRootMaterial)
	{
		return 0;
	}

	int resolution = 0;
	const int materialCount = max(1, pRootMaterial->GetSubMtlCount());
	for (int materialId = 0; materialId < materialCount; ++materialId)
	{
		IMaterial* pMaterial = pRootMaterial->GetSubMtlCount() > 0
			? pRootMaterial->GetSubMtl(materialId)
			: pRootMaterial;
		if (!pMaterial)
		{
			continue;
		}

		const SShaderItem& shaderItem = pMaterial->GetShaderItem();
		if (!shaderItem.m_pShaderResources)
		{
			continue;
		}

		// Code Modification - LOD Generator Source Resolution: Automatic bake size
		// follows the largest authored surface map so a new UV atlas never silently
		// reduces LOD0 texture detail. A manual resolution remains an explicit override.
		resolution = max(resolution, GetTextureSourceResolution(shaderItem.m_pShaderResources->GetTexture(EFTT_DIFFUSE)));
		resolution = max(resolution, GetTextureSourceResolution(shaderItem.m_pShaderResources->GetTexture(EFTT_NORMALS)));
		resolution = max(resolution, GetTextureSourceResolution(shaderItem.m_pShaderResources->GetTexture(EFTT_SPECULAR)));
		resolution = max(resolution, GetTextureSourceResolution(shaderItem.m_pShaderResources->GetTexture(EFTT_SMOOTHNESS)));
		// End of Code Modification - LOD Generator Source Resolution
	}
	return resolution;
}

QCheckBox* AddCheckBox(QVBoxLayout* pLayout, const char* text, bool checked = false)
{
	QCheckBox* pCheckBox = new QCheckBox(text);
	pCheckBox->setChecked(checked);
	pLayout->addWidget(pCheckBox);
	return pCheckBox;
}

QDoubleSpinBox* AddDoubleSetting(QFormLayout* pLayout, const char* label, double value, double minimum, double maximum, int decimals = 3)
{
	QDoubleSpinBox* pSpin = new QDoubleSpinBox();
	pSpin->setDecimals(decimals);
	pSpin->setRange(minimum, maximum);
	pSpin->setValue(value);
	pLayout->addRow(label, pSpin);
	return pSpin;
}

QSpinBox* AddIntegerSetting(QFormLayout* pLayout, const char* label, int value, int minimum, int maximum)
{
	QSpinBox* pSpin = new QSpinBox();
	pSpin->setRange(minimum, maximum);
	pSpin->setValue(value);
	pLayout->addRow(label, pSpin);
	return pSpin;
}

QComboBox* AddChoiceSetting(QFormLayout* pLayout, const char* label, const QStringList& choices)
{
	QComboBox* pCombo = new QComboBox();
	pCombo->addItems(choices);
	pLayout->addRow(label, pCombo);
	return pCombo;
}

bool IsGeneratedTextureFile(const QString& fileName, const QString& sourceBaseName, int lod)
{
	const QString lowerName = fileName.toLower();
	const QString lowerBase = sourceBaseName.toLower();
	const QString prefix = lod > 0
		? QString("%1_lod%2_").arg(lowerBase).arg(lod)
		: QString("%1_lod").arg(lowerBase);
	if (!lowerName.startsWith(prefix)
		|| (!lowerName.contains("_albedo.")
			&& !lowerName.contains("_spec.")
			&& !lowerName.contains("_ddna.")
			&& !lowerName.contains("_displ.")
			&& !lowerName.contains("_diffuse.")
			&& !lowerName.contains("_normal.")
			&& !lowerName.contains("_specular.")))
	{
		return false;
	}

	return lowerName.endsWith(".tif")
		|| lowerName.endsWith(".tif.cryasset")
		|| lowerName.endsWith(".dds")
		|| lowerName.endsWith(".dds.cryasset");
}

void RemoveGeneratedTextureFiles(
	const QString& directoryPath,
	const QString& sourceBaseName,
	int lod,
	bool removeDirectoryWhenEmpty)
{
	QDir directory(directoryPath);
	if (!directory.exists())
	{
		return;
	}

	const QStringList files = directory.entryList(QDir::Files | QDir::NoDotAndDotDot);
	for (const QString& fileName : files)
	{
		if (IsGeneratedTextureFile(fileName, sourceBaseName, lod))
		{
			QFile::remove(directory.absoluteFilePath(fileName));
		}
	}

	if (removeDirectoryWhenEmpty
		&& directory.entryList(QDir::AllEntries | QDir::NoDotAndDotDot).isEmpty())
	{
		QDir().rmdir(directory.absolutePath());
	}
}

void CleanGeneratedTextures(
	const QString& sourceDirectory,
	const QString& textureDirectory,
	const QString& sourceBaseName,
	int lod)
{
	// Clean the dedicated output and the previous loose-file layout, but only for
	// names owned by this generator and this source asset.
	RemoveGeneratedTextureFiles(textureDirectory, sourceBaseName, lod, true);
	RemoveGeneratedTextureFiles(sourceDirectory, sourceBaseName, lod, false);
}

// Code Modification - LOD Generator Batch: Queue item data and source filtering.
enum EBatchItemRole
{
	eBatchRole_Path = Qt::UserRole + 1,
	eBatchRole_Preset,
	eBatchRole_Settings,
	eBatchRole_Status,
	eBatchRole_Message,
	eBatchRole_Seconds,
	eBatchRole_LodSummary
};

static const char* kBatchStatusPending = "Pending";
static const char* kBatchStatusProcessing = "Processing";
static const char* kBatchStatusDone = "Done";
static const char* kBatchStatusFailed = "Failed";
static const char* kBatchStatusCancelled = "Cancelled";

// Generated companions (name_lodN.cgf) and staged exports (.name.lodgen_tmp.cgf) are outputs of this
// tool, never sources, so folder scans and file picks skip them.
bool IsBatchSourceCandidate(const QString& path)
{
	const QFileInfo info(path);
	if (info.suffix().compare("cgf", Qt::CaseInsensitive) != 0 || info.fileName().startsWith('.'))
	{
		return false;
	}
	static const QRegularExpression lodCompanion("_lod\\d+$", QRegularExpression::CaseInsensitiveOption);
	return !lodCompanion.match(info.completeBaseName()).hasMatch();
}

QString CsvField(QString value)
{
	value.replace('"', "\"\"");
	return QString("\"%1\"").arg(value);
}
// End of Code Modification - LOD Generator Batch

// Code Modification - LOD Generator Presets: Values applied when a preset is chosen. Production matches
// the window's construction defaults, so opening the tool behaves exactly as before.
struct SPresetValues
{
	const char* name;
	int         geometryMethod;
	int         lodCount;
	double      maximumError;
	double      normalWeight;
	double      uvWeight;
	bool        protectBorders;
	bool        permissive;
	bool        regularize;
	bool        pruneComponents;
	int         processingMode;
};

const SPresetValues kPresets[] =
{
	{ "Fast Preview",           eGeometryMethod_AttributeAware, 2, 1.0,  0.5,  0.25, true,  true,  false, true,  0 },
	{ "Balanced",               eGeometryMethod_AttributeAware, 3, 0.05, 1.0,  0.5,  true,  false, false, false, 1 },
	{ "Production",             eGeometryMethod_AttributeAware, 3, 1.0,  1.0,  0.5,  true,  false, false, false, 1 },
	{ "Hero Asset",             eGeometryMethod_AttributeAware, 4, 0.02, 2.0,  1.0,  true,  false, false, false, 1 },
	{ "Architecture",           eGeometryMethod_AttributeAware, 3, 0.05, 2.0,  1.0,  true,  false, false, false, 1 },
	{ "Rock / Organic",         eGeometryMethod_AttributeAware, 4, 1.0,  0.5,  0.25, true,  false, true,  false, 1 },
	{ "Vegetation",             eGeometryMethod_AttributeAware, 3, 1.0,  0.5,  1.0,  true,  false, false, false, 0 },
	{ "Aggressive Distant LOD", eGeometryMethod_AttributeAware, 5, 1.0,  0.25, 0.1,  false, true,  false, true,  1 },
	{ "Voxel Remesh",           eGeometryMethod_VoxelRemesh,    3, 1.0,  1.0,  0.5,  true,  false, false, false, 1 },
};
// End of Code Modification - LOD Generator Presets

QGroupBox* CreateCheckGroup(const char* title, const QStringList& entries)
{
	QGroupBox* pGroup = new QGroupBox(title);
	QVBoxLayout* pLayout = new QVBoxLayout(pGroup);
	for (const QString& entry : entries)
	{
		AddCheckBox(pLayout, entry.toUtf8().constData(), true);
	}
	return pGroup;
}
}

// Code Modification - LOD Generator Background Tasks: Nested job scope. Only the outermost job resets the
// cancel request and locks the UI, so a batch item's Generate All shares the batch's Cancel.
struct SLODGeneratorJobScope
{
	explicit SLODGeneratorJobScope(CLODGeneratorWindow* pWindow) : m_pWindow(pWindow) { m_pWindow->BeginJob(); }
	~SLODGeneratorJobScope() { m_pWindow->EndJob(); }
	CLODGeneratorWindow* m_pWindow;
};

namespace
{
CLODGeneratorWindow* s_pActiveWindow = nullptr;
}

CLODGeneratorWindow* CLODGeneratorWindow::GetActiveInstance()
{
	return s_pActiveWindow;
}
// End of Code Modification - LOD Generator Background Tasks

CLODGeneratorWindow::CLODGeneratorWindow(QWidget* pParent)
	: CDockableWidget(pParent)
	, m_pSourcePathEdit(nullptr)
	, m_pMaterialPathEdit(nullptr)
	, m_pReferencePathEdit(nullptr)
	, m_pSourceSummaryLabel(nullptr)
	, m_pPreviewStatsLabel(nullptr)
	, m_pStatusLabel(nullptr)
	, m_pProgressBar(nullptr)
	, m_pSettingsTabs(nullptr)
	, m_pPreview(nullptr)
	, m_pLodTree(nullptr)
	, m_pGeometryMethodCombo(nullptr)
	, m_pVoxelSurfaceModeCombo(nullptr)
	, m_pPresetCombo(nullptr)
	, m_pLodCountSpin(nullptr)
	, m_pVoxelResolutionSpin(nullptr)
	, m_pVoxelMergeDistanceSpin(nullptr)
	, m_pVoxelShellThicknessSpin(nullptr)
	, m_pVoxelSmoothingSpin(nullptr)
	, m_pMaximumErrorSpin(nullptr)
	, m_pNormalWeightSpin(nullptr)
	, m_pUvWeightSpin(nullptr)
	, m_pProtectBordersCheck(nullptr)
	, m_pPermissiveCheck(nullptr)
	, m_pRegularizeCheck(nullptr)
	, m_pPruneComponentsCheck(nullptr)
	, m_pTransferLod0NormalsCheck(nullptr)
	, m_pProcessingModeCombo(nullptr)
	, m_pAtlasPaddingSpin(nullptr)
	, m_pTextureFolderEdit(nullptr)
	, m_pVisualChangeGroup(nullptr)
	, m_pModernGroup(nullptr)
	, m_pVoxelGroup(nullptr)
	, m_pBakeOptionsGroup(nullptr)
	, m_pBakeMapsGroup(nullptr)
	, m_pBakeOutputGroup(nullptr)
	, m_pGenerateButton(nullptr)
	, m_pGenerateAllButton(nullptr)
	, m_existingMaxLod(0)
	, m_sourceTextureResolution(0)
	, m_sourceValid(false)
	, m_hasGeneratedPreview(false)
	, m_updatingLodConfiguration(false)
	// Code Modification - LOD Generator Cancel and Batch: Job, cancel and batch state.
	, m_pSourceBar(nullptr)
	, m_pLodChainPanel(nullptr)
	, m_pActionBar(nullptr)
	, m_pCancelButton(nullptr)
	, m_pProgressTimer(nullptr)
	, m_pBatchQueue(nullptr)
	, m_pBatchPauseButton(nullptr)
	, m_pBatchCancelButton(nullptr)
	, m_jobDepth(0)
	, m_stepProgressStart(0)
	, m_stepProgressEnd(100)
	, m_applyingSettings(false)
	, m_batchRunning(false)
	, m_batchPaused(false)
	, m_lastStatusIsError(false)
	// End of Code Modification - LOD Generator Cancel and Batch
{
	setWindowTitle("LOD Generator");
	setMinimumSize(1000, 650);
	resize(1280, 800);
	BuildInterface();
	// Code Modification - LOD Generator Background Tasks: Poll the worker's inner-loop progress.
	m_pProgressTimer = new QTimer(this);
	m_pProgressTimer->setInterval(100);
	connect(m_pProgressTimer, &QTimer::timeout, this, &CLODGeneratorWindow::OnProgressTimer);
	s_pActiveWindow = this;
	// End of Code Modification - LOD Generator Background Tasks
	SetStatus("Waiting for a static CGF source.");
}

CLODGeneratorWindow::~CLODGeneratorWindow()
{
	// Code Modification - LOD Generator Background Tasks: Stop any job; Qt defers this window's deletion
	// until the job's event loop has returned, so only the scripting pointer needs clearing.
	if (m_jobDepth > 0)
	{
		LODGeneratorTasks::RequestCancel();
	}
	if (s_pActiveWindow == this)
	{
		s_pActiveWindow = nullptr;
	}
	// End of Code Modification - LOD Generator Background Tasks
}

void CLODGeneratorWindow::BuildInterface()
{
	QVBoxLayout* pRootLayout = new QVBoxLayout(this);
	pRootLayout->setContentsMargins(6, 6, 6, 6);
	pRootLayout->setSpacing(6);
	pRootLayout->addWidget(BuildSourceBar());

	QSplitter* pMainSplitter = new QSplitter(Qt::Horizontal);
	pMainSplitter->addWidget(BuildSettingsPanel());
	pMainSplitter->addWidget(BuildPreviewPanel());
	pMainSplitter->addWidget(BuildLodChainPanel());
	pMainSplitter->setStretchFactor(0, 0);
	pMainSplitter->setStretchFactor(1, 1);
	pMainSplitter->setStretchFactor(2, 0);
	pMainSplitter->setSizes(QList<int>() << 320 << 620 << 360);
	pRootLayout->addWidget(pMainSplitter, 1);
	pRootLayout->addWidget(BuildTaskPanel());
	pRootLayout->addWidget(BuildActionBar());
}

QWidget* CLODGeneratorWindow::BuildSourceBar()
{
	QGroupBox* pSourceGroup = new QGroupBox("Source File");
	QGridLayout* pLayout = new QGridLayout(pSourceGroup);

	m_pPresetCombo = new QComboBox();
	m_pPresetCombo->addItems(QStringList()
		<< "Fast Preview"
		<< "Balanced"
		<< "Production"
		<< "Hero Asset"
		<< "Architecture"
		<< "Rock / Organic"
		<< "Vegetation"
		<< "Aggressive Distant LOD"
		<< "Voxel Remesh"
		<< "Custom");
	m_pPresetCombo->setCurrentText("Production");

	m_pSourcePathEdit = new QLineEdit();
	m_pSourcePathEdit->setPlaceholderText("Select a static .cgf file or use the current Sandbox selection");
	// Code Modification - LOD Generator Source Safety: The displayed path identifies
	// the object currently held by the preview. Keeping it read-only prevents a typed
	// but unloaded path from redirecting a valid preview into another asset's outputs.
	m_pSourcePathEdit->setReadOnly(true);
	// End of Code Modification - LOD Generator Source Safety
	QPushButton* pBrowseButton = new QPushButton("Browse...");
	QPushButton* pUseSelectedButton = new QPushButton("Use Selected");
	QPushButton* pReloadButton = new QPushButton("Reload");
	QPushButton* pValidateButton = new QPushButton("Validate");

	m_pMaterialPathEdit = new QLineEdit();
	m_pMaterialPathEdit->setReadOnly(true);
	QPushButton* pUseSourceMaterialButton = new QPushButton("Use Source Material");
	m_pReferencePathEdit = new QLineEdit();
	m_pReferencePathEdit->setPlaceholderText("LOD0 by default; an external reference can be selected later");

	pLayout->addWidget(new QLabel("Preset"), 0, 0);
	pLayout->addWidget(m_pPresetCombo, 0, 1);
	pLayout->addWidget(new QLabel("Source CGF"), 1, 0);
	pLayout->addWidget(m_pSourcePathEdit, 1, 1);
	pLayout->addWidget(pBrowseButton, 1, 2);
	pLayout->addWidget(pUseSelectedButton, 1, 3);
	pLayout->addWidget(pReloadButton, 1, 4);
	pLayout->addWidget(pValidateButton, 1, 5);
	pLayout->addWidget(new QLabel("Material"), 2, 0);
	pLayout->addWidget(m_pMaterialPathEdit, 2, 1, 1, 3);
	pLayout->addWidget(pUseSourceMaterialButton, 2, 4, 1, 2);
	pLayout->addWidget(new QLabel("External Reference"), 3, 0);
	pLayout->addWidget(m_pReferencePathEdit, 3, 1, 1, 5);

	m_pSourceSummaryLabel = new QLabel("No source loaded");
	m_pSourceSummaryLabel->setTextInteractionFlags(Qt::TextSelectableByMouse);
	pLayout->addWidget(m_pSourceSummaryLabel, 4, 0, 1, 6);
	pLayout->setColumnStretch(1, 1);

	connect(pBrowseButton, &QPushButton::clicked, this, &CLODGeneratorWindow::OnBrowseSource);
	connect(pUseSelectedButton, &QPushButton::clicked, this, &CLODGeneratorWindow::OnUseSelected);
	connect(pReloadButton, &QPushButton::clicked, this, &CLODGeneratorWindow::OnReloadSource);
	connect(pValidateButton, &QPushButton::clicked, this, &CLODGeneratorWindow::OnValidateSource);
	connect(pUseSourceMaterialButton, &QPushButton::clicked, [this]()
	{
		m_pReferencePathEdit->setText(m_pSourcePathEdit->text());
		SetStatus("LOD0 selected as the material and attribute reference.");
	});
	// Code Modification - LOD Generator Presets: Choosing a preset applies its generation settings.
	connect(m_pPresetCombo, static_cast<void (QComboBox::*)(int)>(&QComboBox::currentIndexChanged),
		this, &CLODGeneratorWindow::OnPresetChanged);
	m_pSourceBar = pSourceGroup; // Locked while a job runs.
	// End of Code Modification - LOD Generator Presets

	return pSourceGroup;
}

QWidget* CLODGeneratorWindow::BuildSettingsPanel()
{
	m_pSettingsTabs = new QTabWidget();
	m_pSettingsTabs->setMinimumWidth(300);
	m_pSettingsTabs->addTab(BuildGeometryTab(), "Geometry");
	m_pSettingsTabs->addTab(BuildAttributesTab(), "Attributes");
	m_pSettingsTabs->addTab(BuildMaterialBakeTab(), "Material Bake");
	m_pSettingsTabs->addTab(BuildExportTab(), "Export");
	m_pSettingsTabs->addTab(BuildBatchTab(), "Batch");
	return m_pSettingsTabs;
}

QWidget* CLODGeneratorWindow::BuildGeometryTab()
{
	QWidget* pContent = new QWidget();
	QVBoxLayout* pLayout = new QVBoxLayout(pContent);

	QGroupBox* pGeneralGroup = new QGroupBox("Geometry Bake Options");
	QFormLayout* pGeneralLayout = new QFormLayout(pGeneralGroup);
	// Code Modification - LOD Generator Geometry Workflow: Expose only complete
	// authoring paths. Voxel Remesh is a topology-changing alternative to the proven
	// attribute-aware decimator, not a second material-processing mode.
	m_pGeometryMethodCombo = AddChoiceSetting(pGeneralLayout, "Geometry Method", QStringList()
		<< "Modern Attribute-Aware"
		<< "Voxel Remesh");
	// End of Code Modification - LOD Generator Geometry Workflow
	m_pLodCountSpin = AddIntegerSetting(pGeneralLayout, "Number of LODs", 3, 1, MAX_STATOBJ_LODS_NUM - 1);
	AddChoiceSetting(pGeneralLayout, "Distribution", QStringList() << "Progressive" << "Linear" << "Custom");
	AddChoiceSetting(pGeneralLayout, "Target Mode", QStringList() << "Percentage" << "Triangle Count" << "Maximum Error" << "Screen Size");
	pLayout->addWidget(pGeneralGroup);

	m_pVisualChangeGroup = new QGroupBox("Visual Change");
	QFormLayout* pVisualLayout = new QFormLayout(m_pVisualChangeGroup);
	AddIntegerSetting(pVisualLayout, "Source Lod", 0, 0, MAX_STATOBJ_LODS_NUM - 1);
	AddDoubleSetting(pVisualLayout, "Pixels per metre", 25.0, 0.01, 10000.0, 2);
	AddIntegerSetting(pVisualLayout, "Views around", 12, 1, 128);
	AddIntegerSetting(pVisualLayout, "View elevations", 3, 1, 32);
	AddDoubleSetting(pVisualLayout, "Silhouette weighting", 5.0, 0.0, 100.0, 2);
	AddDoubleSetting(pVisualLayout, "Vertex weld distance", 0.001, 0.0, 10.0, 6);
	QCheckBox* pObjectHasBase = new QCheckBox("Object has base");
	QCheckBox* pCheckTopology = new QCheckBox("Check topology is correct");
	pCheckTopology->setChecked(true);
	pVisualLayout->addRow(pObjectHasBase);
	pVisualLayout->addRow(pCheckTopology);
	pLayout->addWidget(m_pVisualChangeGroup);

	m_pModernGroup = new QGroupBox("Modern Attribute-Aware");
	QVBoxLayout* pModernLayout = new QVBoxLayout(m_pModernGroup);
	QFormLayout* pWeightsLayout = new QFormLayout();
	// Code Modification - LOD Generator Error Semantics: meshoptimizer interprets this as a fraction of mesh extent, not world units.
	m_pMaximumErrorSpin = AddDoubleSetting(pWeightsLayout, "Maximum Relative Error", 1.0, 0.0, 1.0, 6);
	m_pMaximumErrorSpin->setToolTip(
		"Maximum simplification error relative to the source mesh extent. "
		"0.01 is approximately 1%; 1.0 keeps the permissive default requested for aggressive reduction.");
	// End of Code Modification - LOD Generator Error Semantics
	m_pNormalWeightSpin = AddDoubleSetting(pWeightsLayout, "Normal Weight", 1.0, 0.0, 100.0, 2);
	m_pUvWeightSpin = AddDoubleSetting(pWeightsLayout, "UV Weight", 0.5, 0.0, 100.0, 2);
	AddDoubleSetting(pWeightsLayout, "Vertex Color Weight", 0.2, 0.0, 100.0, 2);
	pModernLayout->addLayout(pWeightsLayout);
	m_pProtectBordersCheck = AddCheckBox(pModernLayout, "Protect Borders", true);
	AddCheckBox(pModernLayout, "Protect Material Borders", true);
	AddCheckBox(pModernLayout, "Protect Hard Edges", true);
	AddCheckBox(pModernLayout, "Protect UV Seams", true);
	m_pPermissiveCheck = AddCheckBox(pModernLayout, "Allow Permissive Collapses", false);
	m_pRegularizeCheck = AddCheckBox(pModernLayout, "Regularize Triangles", false);
	m_pPruneComponentsCheck = AddCheckBox(pModernLayout, "Remove Tiny Components", false);
	AddCheckBox(pModernLayout, "Update Vertex Positions", true);
	AddCheckBox(pModernLayout, "Update Vertex Attributes", true);
	pLayout->addWidget(m_pModernGroup);

	m_pVoxelGroup = new QGroupBox("Voxel Remesh");
	QFormLayout* pVoxelLayout = new QFormLayout(m_pVoxelGroup);
	// Code Modification - LOD Generator Voxel Resolution: Pair the bounded slider
	// with a numeric field so artists can explore the full supported range quickly
	// without losing the ability to enter an exact voxel resolution.
	QWidget* pVoxelResolutionEditor = new QWidget();
	QHBoxLayout* pVoxelResolutionLayout = new QHBoxLayout(pVoxelResolutionEditor);
	pVoxelResolutionLayout->setContentsMargins(0, 0, 0, 0);
	QSlider* pVoxelResolutionSlider = new QSlider(Qt::Horizontal);
	pVoxelResolutionSlider->setRange(16, 256);
	pVoxelResolutionSlider->setValue(96);
	m_pVoxelResolutionSpin = new QSpinBox();
	m_pVoxelResolutionSpin->setRange(16, 256);
	m_pVoxelResolutionSpin->setValue(96);
	m_pVoxelResolutionSpin->setFixedWidth(64);
	pVoxelResolutionLayout->addWidget(pVoxelResolutionSlider, 1);
	pVoxelResolutionLayout->addWidget(m_pVoxelResolutionSpin);
	pVoxelLayout->addRow("Voxel Resolution", pVoxelResolutionEditor);
	connect(pVoxelResolutionSlider, &QSlider::valueChanged, m_pVoxelResolutionSpin, &QSpinBox::setValue);
	connect(
		m_pVoxelResolutionSpin,
		static_cast<void (QSpinBox::*)(int)>(&QSpinBox::valueChanged),
		pVoxelResolutionSlider,
		&QSlider::setValue);
	auto commitVoxelSettings = [this]()
	{
		// Code Modification - LOD Generator Voxel Preview Commit: Every voxel
		// parameter changes the canonical topology. Rebuild an existing preview only
		// after the edit is committed because doing it for every intermediate numeric
		// value would repeatedly stall the editor.
		// Code Modification - LOD Generator Background Tasks: Locking the UI for a job moves focus and emits
		// editingFinished; that is not an edit and must not restart generation inside the running job.
		if (IsBusy())
		{
			return;
		}
		// End of Code Modification - LOD Generator Background Tasks
		const bool refreshExistingPreview = m_hasGeneratedPreview;
		OnGenerationSettingsChanged();
		if (refreshExistingPreview)
		{
			OnGenerateRequested();
		}
		// End of Code Modification - LOD Generator Voxel Preview Commit
	};
	connect(
		pVoxelResolutionSlider,
		&QSlider::sliderReleased,
		this,
		commitVoxelSettings);
	connect(
		m_pVoxelResolutionSpin,
		&QSpinBox::editingFinished,
		this,
		commitVoxelSettings);
	// End of Code Modification - LOD Generator Voxel Resolution
	m_pVoxelSurfaceModeCombo = AddChoiceSetting(
		pVoxelLayout,
		"Surface Mode",
		QStringList() << "Auto" << "Solid" << "Shell");
	m_pVoxelMergeDistanceSpin = AddIntegerSetting(pVoxelLayout, "Merge Distance (Voxels)", 1, 0, 8);
	m_pVoxelShellThicknessSpin = AddIntegerSetting(pVoxelLayout, "Shell Thickness (Voxels)", 1, 1, 8);
	m_pVoxelSmoothingSpin = AddIntegerSetting(pVoxelLayout, "Smoothing Passes", 1, 0, 4);
	m_pVoxelResolutionSpin->setToolTip(
		"Resolution along the longest source axis. Higher values preserve thinner "
		"features but increase preview time and memory.");
	m_pVoxelSurfaceModeCombo->setToolTip(
		"Auto uses a solid volume for closed meshes and a thickened shell for open meshes.");
	m_pVoxelMergeDistanceSpin->setToolTip(
		"Closes gaps and joins components that are separated by approximately this many voxels.");
	pLayout->addWidget(m_pVoxelGroup);
	pLayout->addStretch();

	connect(m_pGeometryMethodCombo, static_cast<void (QComboBox::*)(int)>(&QComboBox::currentIndexChanged),
		this, &CLODGeneratorWindow::OnGeometryMethodChanged);
	for (QSpinBox* pVoxelSpin : {
		m_pVoxelMergeDistanceSpin,
		m_pVoxelShellThicknessSpin,
		m_pVoxelSmoothingSpin })
	{
		connect(
			pVoxelSpin,
			&QSpinBox::editingFinished,
			this,
			commitVoxelSettings);
	}
	connect(
		m_pVoxelSurfaceModeCombo,
		static_cast<void (QComboBox::*)(int)>(&QComboBox::currentIndexChanged),
		this,
		[commitVoxelSettings](int)
		{
			commitVoxelSettings();
		});
	connect(m_pLodCountSpin, static_cast<void (QSpinBox::*)(int)>(&QSpinBox::valueChanged),
		this, &CLODGeneratorWindow::OnLodCountChanged);
	// Code Modification - LOD Generator State Safety: Generated meshes must never
	// survive a setting change because their stored topology would no longer match
	// the values presented by the authoring UI.
	connect(m_pMaximumErrorSpin, static_cast<void (QDoubleSpinBox::*)(double)>(&QDoubleSpinBox::valueChanged),
		this, &CLODGeneratorWindow::OnGenerationSettingsChanged);
	connect(m_pNormalWeightSpin, static_cast<void (QDoubleSpinBox::*)(double)>(&QDoubleSpinBox::valueChanged),
		this, &CLODGeneratorWindow::OnGenerationSettingsChanged);
	connect(m_pUvWeightSpin, static_cast<void (QDoubleSpinBox::*)(double)>(&QDoubleSpinBox::valueChanged),
		this, &CLODGeneratorWindow::OnGenerationSettingsChanged);
	connect(m_pProtectBordersCheck, &QCheckBox::toggled, this, &CLODGeneratorWindow::OnGenerationSettingsChanged);
	connect(m_pPermissiveCheck, &QCheckBox::toggled, this, &CLODGeneratorWindow::OnGenerationSettingsChanged);
	connect(m_pRegularizeCheck, &QCheckBox::toggled, this, &CLODGeneratorWindow::OnGenerationSettingsChanged);
	connect(m_pPruneComponentsCheck, &QCheckBox::toggled, this, &CLODGeneratorWindow::OnGenerationSettingsChanged);
	// End of Code Modification - LOD Generator State Safety
	OnGeometryMethodChanged(m_pGeometryMethodCombo->currentIndex());

	QScrollArea* pScroll = new QScrollArea();
	pScroll->setWidgetResizable(true);
	pScroll->setWidget(pContent);
	return pScroll;
}

QWidget* CLODGeneratorWindow::BuildAttributesTab()
{
	QWidget* pContent = new QWidget();
	QVBoxLayout* pLayout = new QVBoxLayout(pContent);

	pLayout->addWidget(CreateCheckGroup("Preserve Attributes", QStringList()
		<< "Preserve UV0"
		<< "Preserve Additional UV Channels"
		<< "Preserve Vertex Colors"
		<< "Preserve Material IDs"
		<< "Preserve Hard Edges"
		<< "Preserve UV Seams"
		<< "Preserve Material Borders"
		<< "Preserve Subobjects"
		<< "Preserve Pivot and Transforms"));

	QGroupBox* pNormalsGroup = new QGroupBox("Vertex Normals");
	QFormLayout* pNormalsLayout = new QFormLayout(pNormalsGroup);
	// Code Modification - LOD Generator Normal Transfer UI: Expose only the
	// implemented reusable operation. The target always receives interpolated LOD0
	// normals, while tangents are rebuilt from its own topology and UV layout.
	m_pTransferLod0NormalsCheck = new QCheckBox("Transfer LOD0 Vertex Normals");
	m_pTransferLod0NormalsCheck->setChecked(true);
	m_pTransferLod0NormalsCheck->setToolTip(
		"Projects interpolated LOD0 vertex normals onto every generated LOD before "
		"normal-map baking. Tangents remain specific to the target LOD and its UVs.");
	pNormalsLayout->addRow(m_pTransferLod0NormalsCheck);
	connect(
		m_pTransferLod0NormalsCheck,
		&QCheckBox::toggled,
		[this](bool)
		{
			// Code Modification - LOD Generator Normal Transfer Preview: This
			// option changes an authored vertex stream, so refresh an existing
			// chain immediately instead of leaving visually identical stale LODs.
			if (IsBusy()) // Code Modification - LOD Generator Background Tasks: no restart inside a job.
			{
				return;
			}
			if (m_hasGeneratedPreview)
			{
				OnGenerateRequested();
			}
			else
			{
				OnGenerationSettingsChanged();
			}
			// End of Code Modification - LOD Generator Normal Transfer Preview
		});
	// End of Code Modification - LOD Generator Normal Transfer UI
	pLayout->addWidget(pNormalsGroup);
	pLayout->addStretch();

	QScrollArea* pScroll = new QScrollArea();
	pScroll->setWidgetResizable(true);
	pScroll->setWidget(pContent);
	return pScroll;
}

QWidget* CLODGeneratorWindow::BuildMaterialBakeTab()
{
	QWidget* pContent = new QWidget();
	QVBoxLayout* pLayout = new QVBoxLayout(pContent);

	// Code Modification - LOD Generator Simplified Workflow: Baking scope belongs to
	// each LOD row, so the global UI only needs the two workflows artists actually use.
	QGroupBox* pModeGroup = new QGroupBox("Processing");
	QFormLayout* pModeLayout = new QFormLayout(pModeGroup);
	m_pProcessingModeCombo = AddChoiceSetting(pModeLayout, "Mode", QStringList()
		<< "Decimation Only"
		<< "Decimation + Material Bake");
	m_pProcessingModeCombo->setCurrentIndex(1);
	m_pProcessingModeCombo->setToolTip(
		"Decimation Only preserves the original UVs and materials. "
		"Material Bake uses the per-LOD material, resolution, and texture-source plan.");
	pLayout->addWidget(pModeGroup);

	// Code Modification - LOD Generator Billboard LOD: The last LOD can be a set of textured planes instead of
	// a decimated mesh. Mesh keeps the original behaviour; the plane modes always bake their own atlas.
	QGroupBox* pLastLodGroup = new QGroupBox("Last LOD");
	QFormLayout* pLastLodLayout = new QFormLayout(pLastLodGroup);
	m_pLastLodModeCombo = AddChoiceSetting(pLastLodLayout, "Representation", QStringList()
		<< "Mesh (Decimated)"
		<< "Billboard Cloud"
		<< "Billboard Planes"
		<< "Impostor (View Atlas)");
	m_pLastLodModeCombo->setToolTip(
		"Mesh: the last LOD is decimated like the others.\n"
		"Billboard Cloud: outward planes fitted to the visible surface on each side, baked from LOD0.\n"
		"Billboard Planes: one plane or a 2-3 plane star through the centre, front and back baked.\n"
		"Impostor: one camera-facing quad that shows the nearest of many baked views (Illum Impostor shader flag).");
	m_pBillboardPlaneSpin = AddIntegerSetting(pLastLodLayout, "Cloud Planes", 6, 3, 18);
	m_pBillboardPlaneSpin->setToolTip("4 = sides, 5 = sides + top, 6 = box, 10 = box + horizontal diagonals, up to 18.");
	m_pBillboardFidelitySpin = AddDoubleSetting(pLastLodLayout, "Cloud Fidelity", 1.0, 0.0, 1.0, 2);
	m_pBillboardFidelitySpin->setToolTip("1 places each plane on the median visible surface (least parallax); 0 moves it to the centre.");
	m_pBillboardCrossSpin = AddIntegerSetting(pLastLodLayout, "Crossed Planes", 1, 1, 3);
	m_pBillboardCrossSpin->setToolTip("Billboard Planes: 1 single plane facing the broad side, 2 or 3 planes in a star.");
	m_pBillboardBandsCombo = AddChoiceSetting(pLastLodLayout, "Bands", QStringList() << "1" << "2" << "4" << "8" << "16");
	m_pBillboardBandsCombo->setToolTip(
		"Splits each plane into horizontal strips trimmed to the silhouette, so less transparent area is drawn and\n"
		"alpha-tested. 1 keeps whole rectangles. Each band adds 2 triangles.");
	m_pImpostorCoverageCombo = AddChoiceSetting(pLastLodLayout, "View Coverage", QStringList() << "Horizontal" << "Hemisphere" << "Sphere");
	m_pImpostorCoverageCombo->setToolTip(
		"Horizontal: views around the vertical axis, the quad only turns about Z.\n"
		"Hemisphere: side and top views. Sphere: every direction, including from below.");
	m_pImpostorColumnsSpin = AddIntegerSetting(pLastLodLayout, "View Columns", 4, 2, 32);
	m_pImpostorColumnsSpin->setToolTip("Views per atlas row. Hemisphere and Sphere use a square grid of this size.");
	m_pImpostorRowsSpin = AddIntegerSetting(pLastLodLayout, "View Rows", 4, 1, 32);
	m_pImpostorRowsSpin->setToolTip("Horizontal only: rows of views; columns x rows views share the full turn.");
	m_pImpostorCostLabel = new QLabel(pLastLodGroup);
	m_pImpostorCostLabel->setWordWrap(true);
	pLastLodLayout->addRow(m_pImpostorCostLabel);
	m_pBillboardResolutionCombo = AddChoiceSetting(pLastLodLayout, "Atlas Size", QStringList() << "512" << "1024" << "2048" << "4096");
	m_pBillboardResolutionCombo->setCurrentIndex(1);
	m_pBillboardResolutionCombo->setToolTip(
		"One atlas for every plane (albedo + alpha, normal, spec).\n"
		"Approximate GPU memory with mips (BC3 albedo + BC5 normal + BC1 spec): 512 = 0.8 MB, 1024 = 3.3 MB, 2048 = 13 MB, 4096 = 53 MB.");
	pLayout->addWidget(pLastLodGroup);
	connect(m_pLastLodModeCombo, static_cast<void (QComboBox::*)(int)>(&QComboBox::currentIndexChanged), [this](int)
	{
		RefreshLastLodControls();
		OnGenerationSettingsChanged();
	});
	connect(m_pBillboardPlaneSpin, static_cast<void (QSpinBox::*)(int)>(&QSpinBox::valueChanged), this, &CLODGeneratorWindow::OnGenerationSettingsChanged);
	connect(m_pBillboardFidelitySpin, static_cast<void (QDoubleSpinBox::*)(double)>(&QDoubleSpinBox::valueChanged), this, &CLODGeneratorWindow::OnGenerationSettingsChanged);
	connect(m_pBillboardCrossSpin, static_cast<void (QSpinBox::*)(int)>(&QSpinBox::valueChanged), this, &CLODGeneratorWindow::OnGenerationSettingsChanged);
	connect(m_pBillboardResolutionCombo, static_cast<void (QComboBox::*)(int)>(&QComboBox::currentIndexChanged), this, &CLODGeneratorWindow::OnGenerationSettingsChanged);
	connect(m_pImpostorCoverageCombo, static_cast<void (QComboBox::*)(int)>(&QComboBox::currentIndexChanged), [this](int)
	{
		RefreshLastLodControls();
		OnGenerationSettingsChanged();
	});
	connect(m_pImpostorColumnsSpin, static_cast<void (QSpinBox::*)(int)>(&QSpinBox::valueChanged), this, &CLODGeneratorWindow::OnGenerationSettingsChanged);
	connect(m_pBillboardBandsCombo, static_cast<void (QComboBox::*)(int)>(&QComboBox::currentIndexChanged), this, &CLODGeneratorWindow::OnGenerationSettingsChanged);
	connect(m_pImpostorRowsSpin, static_cast<void (QSpinBox::*)(int)>(&QSpinBox::valueChanged), this, &CLODGeneratorWindow::OnGenerationSettingsChanged);
	connect(m_pImpostorColumnsSpin, static_cast<void (QSpinBox::*)(int)>(&QSpinBox::valueChanged), [this](int) { UpdateImpostorCost(); });
	connect(m_pImpostorRowsSpin, static_cast<void (QSpinBox::*)(int)>(&QSpinBox::valueChanged), [this](int) { UpdateImpostorCost(); });
	connect(m_pBillboardResolutionCombo, static_cast<void (QComboBox::*)(int)>(&QComboBox::currentIndexChanged), [this](int) { UpdateImpostorCost(); });
	RefreshLastLodControls();
	// End of Code Modification - LOD Generator Billboard LOD

	m_pBakeOptionsGroup = new QGroupBox("Advanced Bake Options");
	QFormLayout* pBakeLayout = new QFormLayout(m_pBakeOptionsGroup);
	AddDoubleSetting(pBakeLayout, "Ray Test Length", 0.5, 0.0, 100000.0, 4);
	AddDoubleSetting(pBakeLayout, "Ray Start Distance", 0.25, 0.0, 100000.0, 4);
	AddDoubleSetting(pBakeLayout, "Texel Density", 256.0, 1.0, 16384.0, 1);
	m_pAtlasPaddingSpin = AddIntegerSetting(pBakeLayout, "Atlas Padding", 5, 1, 256);
	AddIntegerSetting(pBakeLayout, "Supersampling", 2, 1, 8);
	QCheckBox* pSmoothCage = new QCheckBox("Smooth Cage");
	pBakeLayout->addRow(pSmoothCage);
	QCheckBox* pDilation = new QCheckBox("Dilation Pass");
	pDilation->setChecked(true);
	pBakeLayout->addRow(pDilation);
	QCheckBox* pBakeAlpha = new QCheckBox("Alpha Channel (Automatic from LOD0 Albedo)");
	pBakeAlpha->setChecked(true);
	pBakeAlpha->setEnabled(false);
	pBakeAlpha->setToolTip(
		"Alpha is emitted only when the LOD0 albedo contains non-opaque texels. "
		"The source material's alpha-test threshold is copied automatically.");
	pBakeLayout->addRow(pBakeAlpha);
	pLayout->addWidget(m_pBakeOptionsGroup);

	m_pBakeMapsGroup = CreateCheckGroup("Maps", QStringList()
		<< "Bake Albedo/Diffuse"
		<< "Bake Normal Map"
		<< "Bake Specular"
		<< "Bake Gloss/Roughness"
		<< "Bake Alpha/Opacity (Automatic)"
		<< "Bake Ambient Occlusion"
		<< "Bake Vertex Colors"
		<< "Bake Material ID");
	pLayout->addWidget(m_pBakeMapsGroup);

	m_pBakeOutputGroup = new QGroupBox("Texture Output");
	QFormLayout* pOutputLayout = new QFormLayout(m_pBakeOutputGroup);
	m_pTextureFolderEdit = new QLineEdit("<Source CGF Folder>/textures_lod");
	m_pTextureFolderEdit->setReadOnly(true);
	pOutputLayout->addRow("Texture Folder", m_pTextureFolderEdit);
	QLineEdit* pFilenamePattern = new QLineEdit("[Source]_lod[LodId]_[Map]");
	pOutputLayout->addRow("Filename Pattern", pFilenamePattern);
	QPushButton* pPreviewUv = new QPushButton("Preview UV Atlas");
	QPushButton* pPreviewCage = new QPushButton("Preview Cage");
	pOutputLayout->addRow(pPreviewUv, pPreviewCage);
	pLayout->addWidget(m_pBakeOutputGroup);
	pLayout->addStretch();
	connect(m_pProcessingModeCombo, static_cast<void (QComboBox::*)(int)>(&QComboBox::currentIndexChanged),
		this, &CLODGeneratorWindow::OnProcessingModeChanged);
	OnProcessingModeChanged(m_pProcessingModeCombo->currentIndex());
	// End of Code Modification - LOD Generator Simplified Workflow

	QScrollArea* pScroll = new QScrollArea();
	pScroll->setWidgetResizable(true);
	pScroll->setWidget(pContent);
	return pScroll;
}

QWidget* CLODGeneratorWindow::BuildExportTab()
{
	QWidget* pContent = new QWidget();
	QVBoxLayout* pLayout = new QVBoxLayout(pContent);
	QGroupBox* pOutputGroup = new QGroupBox("Output");
	QFormLayout* pOutputLayout = new QFormLayout(pOutputGroup);
	AddChoiceSetting(pOutputLayout, "Output Mode", QStringList()
		<< "Geometry Only"
		<< "Geometry + Attributes"
		<< "Geometry + Material Bake");
	AddChoiceSetting(pOutputLayout, "CGF Mode", QStringList()
		<< "External _lodN.cgf Files"
		<< "Embedded $lodN Hierarchy"
		<< "Both");
	QLineEdit* pGeometryOutput = new QLineEdit("Same folder as Source CGF");
	pGeometryOutput->setReadOnly(true);
	pOutputLayout->addRow("Geometry Output", pGeometryOutput);
	QLineEdit* pTextureOutput = new QLineEdit("<Source CGF Folder>/textures_lod");
	pTextureOutput->setReadOnly(true);
	pOutputLayout->addRow("Texture Output", pTextureOutput);
	pLayout->addWidget(pOutputGroup);

	QGroupBox* pSafetyGroup = new QGroupBox("Export Safety");
	QVBoxLayout* pSafetyLayout = new QVBoxLayout(pSafetyGroup);
	AddCheckBox(pSafetyLayout, "Preserve LOD0", true);
	AddCheckBox(pSafetyLayout, "Keep Existing LODs", true);
	AddCheckBox(pSafetyLayout, "Write Temporary Files First", true);
	AddCheckBox(pSafetyLayout, "Run Resource Compiler", true);
	AddCheckBox(pSafetyLayout, "Reload Asset After Export", true);
	AddCheckBox(pSafetyLayout, "Add to Parent Material", true);
	AddCheckBox(pSafetyLayout, "Export Debug OBJ", false);
	AddCheckBox(pSafetyLayout, "Generate Validation Report", true);
	pLayout->addWidget(pSafetyGroup);

	QPushButton* pValidateOutput = new QPushButton("Validate Output");
	QPushButton* pOpenFolder = new QPushButton("Open Output Folder");
	QPushButton* pRestoreBackup = new QPushButton("Restore Backup");
	pLayout->addWidget(pValidateOutput);
	pLayout->addWidget(pOpenFolder);
	pLayout->addWidget(pRestoreBackup);
	pLayout->addStretch();
	return pContent;
}

// Code Modification - LOD Generator Batch: Queue of source CGFs processed with Generate All, each with
// an optional settings snapshot assigned through Assign Preset.
QWidget* CLODGeneratorWindow::BuildBatchTab()
{
	QWidget* pContent = new QWidget();
	QVBoxLayout* pLayout = new QVBoxLayout(pContent);
	m_pBatchQueue = new QListWidget();
	m_pBatchQueue->setAlternatingRowColors(true);
	m_pBatchQueue->setSelectionMode(QAbstractItemView::ExtendedSelection);
	m_pBatchQueue->setToolTip(
		"Each entry runs Generate All (preview, bake when enabled, export) with its assigned preset. "
		"Entries without a preset use the settings active when Process Batch starts.");
	pLayout->addWidget(m_pBatchQueue, 1);

	QGridLayout* pButtons = new QGridLayout();
	QPushButton* pAddSelected = new QPushButton("Add Selected Objects");
	QPushButton* pAddFiles = new QPushButton("Add Files...");
	QPushButton* pAddFolder = new QPushButton("Add Folder...");
	QPushButton* pRemove = new QPushButton("Remove");
	QPushButton* pClear = new QPushButton("Clear");
	QPushButton* pAssignPreset = new QPushButton("Assign Preset");
	QPushButton* pProcess = new QPushButton("Process Batch");
	m_pBatchPauseButton = new QPushButton("Pause");
	m_pBatchCancelButton = new QPushButton("Cancel");
	QPushButton* pRetry = new QPushButton("Retry Failed");
	QPushButton* pReport = new QPushButton("Export Report");
	pAssignPreset->setToolTip("Stores the current preset and generation settings on the selected entries (all entries when none is selected).");
	m_pBatchPauseButton->setToolTip("Pauses after the current entry finishes; press again to resume.");
	m_pBatchCancelButton->setToolTip("Cancels the current entry and leaves the remaining entries pending.");
	const QList<QPushButton*> ordered = { pAddSelected, pAddFiles, pAddFolder, pRemove, pClear, pAssignPreset,
		pProcess, m_pBatchPauseButton, m_pBatchCancelButton, pRetry, pReport };
	for (int i = 0; i < ordered.size(); ++i)
	{
		pButtons->addWidget(ordered[i], i / 2, i % 2);
	}
	pLayout->addLayout(pButtons);
	m_batchEditButtons = { pAddSelected, pAddFiles, pAddFolder, pRemove, pClear, pAssignPreset, pProcess, pRetry, pReport };

	connect(pAddSelected, &QPushButton::clicked, this, &CLODGeneratorWindow::OnBatchAddSelected);
	connect(pAddFiles, &QPushButton::clicked, this, &CLODGeneratorWindow::OnBatchAddFiles);
	connect(pAddFolder, &QPushButton::clicked, this, &CLODGeneratorWindow::OnBatchAddFolder);
	connect(pRemove, &QPushButton::clicked, this, &CLODGeneratorWindow::OnBatchRemove);
	connect(pClear, &QPushButton::clicked, this, &CLODGeneratorWindow::ClearBatch);
	connect(pAssignPreset, &QPushButton::clicked, this, &CLODGeneratorWindow::OnBatchAssignPreset);
	connect(pProcess, &QPushButton::clicked, this, &CLODGeneratorWindow::OnBatchProcess);
	connect(m_pBatchPauseButton, &QPushButton::clicked, this, &CLODGeneratorWindow::OnBatchPauseToggled);
	connect(m_pBatchCancelButton, &QPushButton::clicked, this, &CLODGeneratorWindow::OnCancelRequested);
	connect(pRetry, &QPushButton::clicked, this, &CLODGeneratorWindow::OnBatchRetryFailed);
	connect(pReport, &QPushButton::clicked, this, &CLODGeneratorWindow::OnBatchExportReport);
	UpdateBatchButtons();
	return pContent;
}
// End of Code Modification - LOD Generator Batch

QWidget* CLODGeneratorWindow::BuildPreviewPanel()
{
	QWidget* pPanel = new QWidget();
	QVBoxLayout* pLayout = new QVBoxLayout(pPanel);
	pLayout->setContentsMargins(0, 0, 0, 0);

	QHBoxLayout* pToolbar = new QHBoxLayout();
	QToolButton* pMaterialButton = new QToolButton();
	pMaterialButton->setText("Material");
	pMaterialButton->setCheckable(true);
	pMaterialButton->setChecked(true);
	QToolButton* pWireframeButton = new QToolButton();
	pWireframeButton->setText("Wireframe");
	pWireframeButton->setCheckable(true);
	QToolButton* pNormalsButton = new QToolButton();
	pNormalsButton->setText("Normals");
	pNormalsButton->setCheckable(true);
	QToolButton* pOverlayButton = new QToolButton();
	pOverlayButton->setText("LOD0 Overlay");
	pOverlayButton->setCheckable(true);
	QToolButton* pSplitButton = new QToolButton();
	pSplitButton->setText("Split");
	pSplitButton->setCheckable(true);
	QToolButton* pUvButton = new QToolButton();
	pUvButton->setText("UV");
	pUvButton->setCheckable(true);
	QToolButton* pErrorButton = new QToolButton();
	pErrorButton->setText("Error");
	pErrorButton->setCheckable(true);
	QPushButton* pFitButton = new QPushButton("Fit");

	pToolbar->addWidget(pMaterialButton);
	pToolbar->addWidget(pWireframeButton);
	pToolbar->addWidget(pNormalsButton);
	pToolbar->addWidget(pOverlayButton);
	pToolbar->addWidget(pSplitButton);
	pToolbar->addWidget(pUvButton);
	pToolbar->addWidget(pErrorButton);
	// Code Modification - LOD Generator Preview Lighting: Studio rig on by default; off shows the stock preview light.
	m_pStudioLightingButton = new QToolButton();
	m_pStudioLightingButton->setText("Studio Light");
	m_pStudioLightingButton->setToolTip("Key light that follows the camera, with neutral ambient fill. Turn off for the stock fixed preview light.");
	m_pStudioLightingButton->setCheckable(true);
	m_pStudioLightingButton->setChecked(true);
	pToolbar->addWidget(m_pStudioLightingButton);
	// End of Code Modification - LOD Generator Preview Lighting
	pToolbar->addStretch();
	pToolbar->addWidget(pFitButton);
	pLayout->addLayout(pToolbar);

	m_pPreview = new CLODPreviewWidget();
	m_pPreview->setMinimumSize(420, 360);
	pLayout->addWidget(m_pPreview, 1);
	m_pPreviewStatsLabel = new QLabel("No geometry loaded");
	m_pPreviewStatsLabel->setAlignment(Qt::AlignCenter);
	pLayout->addWidget(m_pPreviewStatsLabel);

	connect(pWireframeButton, &QToolButton::toggled, this, &CLODGeneratorWindow::OnWireframeToggled);
	connect(pNormalsButton, &QToolButton::toggled, this, &CLODGeneratorWindow::OnNormalsToggled);
	connect(pFitButton, &QPushButton::clicked, this, &CLODGeneratorWindow::OnFitCamera);
	// Code Modification - LOD Generator Preview Lighting: Toggle the studio rig.
	connect(m_pStudioLightingButton, &QToolButton::toggled, [this](bool enabled) { m_pPreview->SetStudioLighting(enabled); });
	// End of Code Modification - LOD Generator Preview Lighting
	connect(pOverlayButton, &QToolButton::toggled, [this](bool)
	{
		SetStatus("LOD0 Overlay is planned and will become available with generated preview meshes.");
	});
	connect(pSplitButton, &QToolButton::toggled, [this](bool)
	{
		SetStatus("Split Comparison is planned and will become available with generated preview meshes.");
	});
	connect(pUvButton, &QToolButton::toggled, [this](bool)
	{
		SetStatus("UV inspection is planned for the xatlas integration stage.");
	});
	connect(pErrorButton, &QToolButton::toggled, [this](bool)
	{
		SetStatus("Error Heatmap is planned for the geometry backend integration stage.");
	});
	return pPanel;
}

QWidget* CLODGeneratorWindow::BuildLodChainPanel()
{
	QGroupBox* pGroup = new QGroupBox("LOD Chain");
	QVBoxLayout* pLayout = new QVBoxLayout(pGroup);
	m_pLodTree = new QTreeWidget();
	// Code Modification - LOD Generator Per-LOD Authoring: The chain itself is the
	// workflow editor, replacing global selected/shared/independent bake modes.
	m_pLodTree->setColumnCount(eLodColumn_Count);
	m_pLodTree->setHeaderLabels(QStringList()
		<< "LOD"
		<< "Triangles"
		<< "Triangle Target"
		<< "Materials"
		<< "Resolution"
		<< "Texture Source"
		<< "Status");
	m_pLodTree->setRootIsDecorated(false);
	// Code Modification - LOD Generator Chain Readability: Every LOD row uses the
	// same base color. Hover and the active row are the only visual states, avoiding
	// zebra stripes that incorrectly suggest different processing categories.
	m_pLodTree->setAlternatingRowColors(false);
	m_pLodTree->setSelectionMode(QAbstractItemView::SingleSelection);
	m_pLodTree->setSelectionBehavior(QAbstractItemView::SelectRows);
	m_pLodTree->setStyleSheet(
		"QTreeWidget::item { padding: 2px; }"
		"QTreeWidget::item:hover { background: palette(midlight); }"
		"QTreeWidget::item:selected { background: palette(highlight); color: palette(highlighted-text); }"
		"QComboBox[lodRowSelected=\"true\"], QDoubleSpinBox[lodRowSelected=\"true\"] {"
		" background: palette(highlight); color: palette(highlighted-text); }");
	// End of Code Modification - LOD Generator Chain Readability
	m_pLodTree->header()->setSectionResizeMode(QHeaderView::ResizeToContents);
	m_pLodTree->header()->setStretchLastSection(true);
	pLayout->addWidget(m_pLodTree, 1);

	QGridLayout* pButtons = new QGridLayout();
	QPushButton* pAddButton = new QPushButton("Add LOD");
	QPushButton* pRemoveButton = new QPushButton("Remove LOD");
	QPushButton* pAutoButton = new QPushButton("Reset to Auto");
	QPushButton* pResetButton = new QPushButton("Reset Chain");
	pButtons->addWidget(pAddButton, 0, 0);
	pButtons->addWidget(pRemoveButton, 0, 1);
	pButtons->addWidget(pAutoButton, 1, 0);
	pButtons->addWidget(pResetButton, 1, 1);
	pLayout->addLayout(pButtons);

	QGroupBox* pGraphPlaceholder = new QGroupBox("Error Graph / Ramp");
	QVBoxLayout* pGraphLayout = new QVBoxLayout(pGraphPlaceholder);
	QLabel* pGraphLabel = new QLabel("LOD percentages and backend error samples will be plotted here.");
	pGraphLabel->setWordWrap(true);
	pGraphLabel->setAlignment(Qt::AlignCenter);
	pGraphLabel->setMinimumHeight(100);
	pGraphLayout->addWidget(pGraphLabel);
	pLayout->addWidget(pGraphPlaceholder);

	connect(m_pLodTree, &QTreeWidget::itemSelectionChanged, this, &CLODGeneratorWindow::OnLodSelectionChanged);
	connect(pAddButton, &QPushButton::clicked, this, &CLODGeneratorWindow::OnAddLod);
	connect(pRemoveButton, &QPushButton::clicked, this, &CLODGeneratorWindow::OnRemoveLod);
	connect(pAutoButton, &QPushButton::clicked, this, &CLODGeneratorWindow::OnAutoDistribute);
	connect(pResetButton, &QPushButton::clicked, this, &CLODGeneratorWindow::RefreshLodChain);
	// End of Code Modification - LOD Generator Per-LOD Authoring
	m_pLodChainPanel = pGroup; // Code Modification - LOD Generator Background Tasks: locked while a job runs.
	return pGroup;
}

QWidget* CLODGeneratorWindow::BuildTaskPanel()
{
	QFrame* pFrame = new QFrame();
	QHBoxLayout* pLayout = new QHBoxLayout(pFrame);
	m_pStatusLabel = new QLabel();
	m_pProgressBar = new QProgressBar();
	m_pProgressBar->setRange(0, 100);
	m_pProgressBar->setValue(0);
	m_pProgressBar->setTextVisible(true);
	// Code Modification - LOD Generator Cancel: Enabled only while a preview, bake, export or batch runs.
	m_pCancelButton = new QPushButton("Cancel");
	m_pCancelButton->setEnabled(false);
	m_pCancelButton->setToolTip("Stops the running preview, Generate All, bake or batch at the next safe point.");
	connect(m_pCancelButton, &QPushButton::clicked, this, &CLODGeneratorWindow::OnCancelRequested);
	pLayout->addWidget(m_pStatusLabel, 1);
	pLayout->addWidget(m_pProgressBar, 1);
	pLayout->addWidget(m_pCancelButton);
	// End of Code Modification - LOD Generator Cancel
	return pFrame;
}

QWidget* CLODGeneratorWindow::BuildActionBar()
{
	QWidget* pPanel = new QWidget();
	QHBoxLayout* pLayout = new QHBoxLayout(pPanel);
	pLayout->setContentsMargins(0, 0, 0, 0);
	// Code Modification - LOD Generator Simplified Actions: Preview is non-destructive;
	// Generate All owns every expensive bake and file-output step for the chosen mode.
	m_pGenerateButton = new QPushButton("Preview LOD Chain");
	m_pGenerateAllButton = new QPushButton("Generate All");
	pLayout->addWidget(m_pGenerateButton);
	pLayout->addWidget(m_pGenerateAllButton);
	pLayout->addStretch();

	m_pGenerateButton->setEnabled(false);
	m_pGenerateAllButton->setEnabled(false);

	connect(m_pGenerateButton, &QPushButton::clicked, this, &CLODGeneratorWindow::OnGenerateRequested);
	connect(m_pGenerateAllButton, &QPushButton::clicked, this, &CLODGeneratorWindow::OnGenerateAllRequested);
	// End of Code Modification - LOD Generator Simplified Actions
	m_pActionBar = pPanel; // Code Modification - LOD Generator Background Tasks: locked while a job runs.
	return pPanel;
}

void CLODGeneratorWindow::OnBrowseSource()
{
	// Code Modification - LOD Generator Browser Persistence: Prefer the active
	// asset's folder because nearby meshes are the most likely next selection. With
	// no active asset, restore the last folder persisted by a previous editor session.
	const QString initialDirectory = m_sourceValid && !m_loadedSourcePath.isEmpty()
		? QFileInfo(m_loadedSourcePath).absolutePath()
		: GetPersistedSourceDirectory();
	const QString sourcePath = QFileDialog::getOpenFileName(
		this,
		"Select Source CGF",
		initialDirectory,
		"Crytek Geometry (*.cgf)");
	// End of Code Modification - LOD Generator Browser Persistence
	if (!sourcePath.isEmpty())
	{
		LoadSource(sourcePath);
	}
}

void CLODGeneratorWindow::OnUseSelected()
{
	const QString sourcePath = GetSelectedObjectGeometryPath();
	if (sourcePath.isEmpty())
	{
		SetStatus("The selected Sandbox object does not expose a static CGF.", true);
		return;
	}
	LoadSource(sourcePath);
}

void CLODGeneratorWindow::OnReloadSource()
{
	LoadSource(m_pSourcePathEdit->text());
}

void CLODGeneratorWindow::OnValidateSource()
{
	if (!m_sourceValid)
	{
		SetStatus("Source validation failed: load a valid static CGF first.", true);
		return;
	}

	IStatObj* pObject = m_pPreview->GetSourceObject();
	IStatObj::SStatistics statistics;
	pObject->GetStatistics(statistics);
	if (statistics.nIndices <= 0 || statistics.nVertices <= 0)
	{
		SetStatus("Source validation failed: the CGF has no renderable indexed geometry.", true);
		return;
	}

	SetStatus(QString("Source validation passed: %1 vertices, %2 triangles, %3 submeshes.")
		.arg(statistics.nVertices)
		.arg(statistics.nIndices / 3)
		.arg(statistics.nSubMeshCount));
}

void CLODGeneratorWindow::LoadSource(const QString& sourcePath)
{
	m_sourceValid = false;
	m_loadedSourcePath.clear();
	m_sourceTextureResolution = 0;
	m_pSourcePathEdit->setText(QDir::toNativeSeparators(sourcePath));
	m_pPreview->SetSelectedLod(0);
	m_pPreview->ClearGeneratedLods();
	// Code Modification - LOD Generator Asset Relative Load: The engine resolves a CGF's relative material
	// name by trimming its own root length from the file path, so an absolute path in a project outside the
	// engine folder yields a broken material path and an unlit mesh. Loading the asset-relative path keeps
	// material resolution identical to level placement.
	QString loadPath = QDir::fromNativeSeparators(sourcePath);
	if (QFileInfo(loadPath).isAbsolute())
	{
		const QString assetsRoot = QString::fromUtf8(PathUtil::GetGameProjectAssetsPath().c_str()) + "/";
		const QString absolutePath = QFileInfo(loadPath).absoluteFilePath();
		if (absolutePath.startsWith(assetsRoot, Qt::CaseInsensitive))
		{
			loadPath = absolutePath.mid(assetsRoot.length());
		}
	}
	m_pPreview->LoadFile(loadPath, true);
	// End of Code Modification - LOD Generator Asset Relative Load
	m_sourceValid = m_pPreview->GetSourceObject() != nullptr;
	// Code Modification - LOD Generator Default Object Rejection: The 3D engine returns its placeholder
	// object instead of null when a CGF cannot be loaded (missing file, or any "_lod" text in the path).
	// Generating from the placeholder would export its sphere under the requested name.
	const bool loadedPlaceholder = m_sourceValid && m_pPreview->GetSourceObject()->IsDefaultObject();
	if (loadedPlaceholder)
	{
		m_sourceValid = false;
	}
	// End of Code Modification - LOD Generator Default Object Rejection

	if (!m_sourceValid)
	{
		m_pSourceSummaryLabel->setText("Unable to load the selected static CGF");
		m_pMaterialPathEdit->clear();
		m_pLodTree->clear();
		m_pGenerateButton->setEnabled(false);
		m_pGenerateAllButton->setEnabled(false);
		m_hasGeneratedPreview = false;
		// Code Modification - LOD Generator Default Object Rejection: Name the engine rule that rejected the file.
		if (loadedPlaceholder && sourcePath.contains("_lod", Qt::CaseInsensitive))
		{
			SetStatus("The engine refuses to load a CGF whose path contains \"_lod\" (reserved for generated LOD files). Rename the file or folder.", true);
			return;
		}
		// End of Code Modification - LOD Generator Default Object Rejection
		SetStatus("Failed to load the selected static CGF.", true);
		return;
	}

	// Code Modification - LOD Generator Source Safety: Capture the resolved path only
	// after the preview confirms a successful load. Bake and export use this immutable
	// identity instead of reinterpreting display text later in the session.
	const QString normalizedSourcePath = QDir::fromNativeSeparators(sourcePath);
	if (QFileInfo(normalizedSourcePath).isAbsolute())
	{
		m_loadedSourcePath = QFileInfo(normalizedSourcePath).absoluteFilePath();
	}
	else
	{
		const string absolutePath = PathUtil::Make(PathUtil::GetGameProjectAssetsPath(), normalizedSourcePath.toUtf8().constData());
		m_loadedSourcePath = QFileInfo(QString::fromUtf8(absolutePath.c_str())).absoluteFilePath();
	}
	SavePersistedSourceDirectory(m_loadedSourcePath);
	// End of Code Modification - LOD Generator Source Safety

	IStatObj* pObject = m_pPreview->GetSourceObject();
	m_pMaterialPathEdit->setText(pObject->GetMaterial() ? pObject->GetMaterial()->GetName() : "");
	// Code Modification - LOD Generator Source Resolution Cache: Material texture
	// metadata is immutable for the loaded source session, so resolve it once instead
	// of rescanning every texture for every editable LOD row.
	m_sourceTextureResolution = GetMaterialSourceResolution(pObject->GetMaterial());
	// End of Code Modification - LOD Generator Source Resolution Cache
	m_pTextureFolderEdit->setText(QDir::toNativeSeparators(
		QDir(QFileInfo(ResolveSourcePath()).absolutePath()).filePath("textures_lod")));
	if (m_pReferencePathEdit->text().isEmpty())
	{
		m_pReferencePathEdit->setText("LOD0");
	}
	RefreshSourceInformation();
	RefreshLodChain();
	m_pGenerateButton->setEnabled(true);
	m_pGenerateAllButton->setEnabled(true);
	m_hasGeneratedPreview = false;
	SetStatus("Source loaded. Select a LOD to inspect its topology and statistics.");
}

void CLODGeneratorWindow::RefreshSourceInformation()
{
	IStatObj* pObject = m_pPreview->GetSourceObject();
	if (!pObject)
	{
		return;
	}

	IStatObj::SStatistics statistics;
	pObject->GetStatistics(statistics);
	m_existingMaxLod = static_cast<int>(m_pPreview->GetMaxLod());
	m_pSourceSummaryLabel->setText(QString(
		"Triangles: %1  |  Vertices: %2  |  Submeshes: %3  |  Materials: %4  |  Existing LODs: %5")
		.arg(statistics.nIndices / 3)
		.arg(statistics.nVertices)
		.arg(statistics.nSubMeshCount)
		.arg(m_pPreview->GetMaterialCount())
		.arg(m_existingMaxLod));
}

void CLODGeneratorWindow::RefreshLodChain()
{
	m_pLodTree->clear();
	IStatObj* pSource = m_pPreview->GetSourceObject();
	if (!pSource)
	{
		return;
	}

	IStatObj::SStatistics sourceStatistics;
	pSource->GetStatistics(sourceStatistics);
	int sourceTriangles = max(1, sourceStatistics.nIndices / 3);
	// Code Modification - LOD Generator Compound Source Count: Compound CGFs (doors, lids, separate parts)
	// are statistically reported for the root mesh only, while generation merges every visible mesh
	// sub-object. Count the same parts the generator merges so LOD0 is comparable with the generated rows.
	{
		int mergedIndices = 0;
		if (IIndexedMesh* pRootIndexedMesh = pSource->GetIndexedMesh(true))
		{
			mergedIndices += max(0, pRootIndexedMesh->GetIndexCount());
		}
		for (int subObjectIndex = 0; subObjectIndex < pSource->GetSubObjectCount(); ++subObjectIndex)
		{
			IStatObj::SSubObject* pSubObject = pSource->GetSubObject(subObjectIndex);
			if (!pSubObject || pSubObject->bHidden || pSubObject->nType != STATIC_SUB_OBJECT_MESH || !pSubObject->pStatObj)
			{
				continue;
			}
			if (IIndexedMesh* pIndexedMesh = pSubObject->pStatObj->GetIndexedMesh(true))
			{
				mergedIndices += max(0, pIndexedMesh->GetIndexCount());
			}
		}
		if (mergedIndices >= 3)
		{
			sourceTriangles = mergedIndices / 3;
		}
	}
	// End of Code Modification - LOD Generator Compound Source Count
	const int desiredMaxLod = min(MAX_STATOBJ_LODS_NUM - 1, m_pLodCountSpin->value());

	// Code Modification - LOD Generator Per-LOD Authoring: LOD0 is immutable while
	// every companion row remains editable even when an older file already exists.
	QTreeWidgetItem* pSourceItem = new QTreeWidgetItem(m_pLodTree);
	pSourceItem->setData(eLodColumn_Name, eLodRole_Id, 0);
	pSourceItem->setText(eLodColumn_Name, "LOD0");
	pSourceItem->setText(eLodColumn_Triangles, QString::number(sourceTriangles));
	pSourceItem->setText(eLodColumn_Target, "100%");
	pSourceItem->setText(eLodColumn_Materials, QString::number(max(1, static_cast<int>(m_pPreview->GetMaterialCount()))));
	pSourceItem->setText(eLodColumn_Resolution, "Source");
	pSourceItem->setText(eLodColumn_TextureSource, "Reference");
	pSourceItem->setText(eLodColumn_Status, "Source / Locked");

	for (int lod = 1; lod <= desiredMaxLod; ++lod)
	{
		AddPlannedLodRow(lod, powf(0.5f, static_cast<float>(lod)));
	}
	ApplyAutomaticLodSettings();
	OnProcessingModeChanged(m_pProcessingModeCombo ? m_pProcessingModeCombo->currentIndex() : 0);
	// End of Code Modification - LOD Generator Per-LOD Authoring

	if (m_pLodTree->topLevelItemCount() > 0)
	{
		m_pLodTree->setCurrentItem(m_pLodTree->topLevelItem(0));
	}
}

void CLODGeneratorWindow::AddPlannedLodRow(int lod, float ratio)
{
	QTreeWidgetItem* pItem = new QTreeWidgetItem(m_pLodTree);
	pItem->setData(eLodColumn_Name, eLodRole_Id, lod);
	pItem->setData(eLodColumn_Name, eLodRole_TargetRatio, ratio);
	pItem->setText(eLodColumn_Name, QString("LOD%1").arg(lod));
	pItem->setText(eLodColumn_Triangles, "Pending");
	pItem->setText(eLodColumn_Status, lod <= m_existingMaxLod ? "Existing / Will Replace" : "Planned");
	ConfigureLodRow(pItem, lod, ratio);
}

void CLODGeneratorWindow::ConfigureLodRow(QTreeWidgetItem* pItem, int lod, float ratio)
{
	if (!pItem || lod <= 0)
	{
		return;
	}

	const int sourceMaterials = max(1, static_cast<int>(m_pPreview->GetMaterialCount()));
	const int sourceResolution = m_sourceTextureResolution;
	const bool hasAuthoredTexture = sourceResolution > 64;
	const int automaticMaterials = max(1, sourceMaterials >> lod);
	const int automaticResolution = hasAuthoredTexture
		? max(256, sourceResolution >> lod)
		: (lod == 1 ? 1024 : (lod == 2 ? 512 : 256));

	pItem->setData(eLodColumn_Name, eLodRole_TargetRatio, ratio);
	pItem->setData(eLodColumn_Name, eLodRole_MaterialCount, automaticMaterials);
	pItem->setData(eLodColumn_Name, eLodRole_Resolution, clamp_tpl(automaticResolution, 256, 4096));
	pItem->setData(eLodColumn_Name, eLodRole_TextureSourceLod, 0);
	pItem->setData(eLodColumn_Name, eLodRole_MaterialAutomatic, true);
	pItem->setData(eLodColumn_Name, eLodRole_ResolutionAutomatic, true);

	QDoubleSpinBox* pTargetSpin = new QDoubleSpinBox();
	pTargetSpin->setDecimals(1);
	pTargetSpin->setRange(0.1, 100.0);
	pTargetSpin->setSuffix("%");
	pTargetSpin->setValue(ratio * 100.0f);
	pTargetSpin->setToolTip("Percentage of LOD0 triangles retained by this LOD.");
	m_pLodTree->setItemWidget(pItem, eLodColumn_Target, pTargetSpin);

	QComboBox* pMaterialCombo = new QComboBox();
	pMaterialCombo->addItem(QString("Auto (%1)").arg(automaticMaterials), automaticMaterials);
	for (int materialCount = 1; materialCount <= sourceMaterials; ++materialCount)
	{
		pMaterialCombo->addItem(QString::number(materialCount), materialCount);
	}
	pMaterialCombo->setToolTip("Final material and atlas count for this LOD.");
	m_pLodTree->setItemWidget(pItem, eLodColumn_Materials, pMaterialCombo);

	QComboBox* pResolutionCombo = new QComboBox();
	const int clampedAutomaticResolution = pItem->data(eLodColumn_Name, eLodRole_Resolution).toInt();
	pResolutionCombo->addItem(QString("Auto (%1)").arg(clampedAutomaticResolution), clampedAutomaticResolution);
	for (const int resolution : { 256, 512, 1024, 2048, 4096 })
	{
		pResolutionCombo->addItem(QString::number(resolution), resolution);
	}
	pResolutionCombo->setToolTip("Resolution of each texture set generated for this LOD.");
	m_pLodTree->setItemWidget(pItem, eLodColumn_Resolution, pResolutionCombo);

	QComboBox* pTextureSourceCombo = new QComboBox();
	pTextureSourceCombo->addItem("Bake LOD0", 0);
	if (lod > 1)
	{
		pTextureSourceCombo->addItem(QString("Reuse LOD%1").arg(lod - 1), lod - 1);
	}
	m_pLodTree->setItemWidget(pItem, eLodColumn_TextureSource, pTextureSourceCombo);

	connect(pTargetSpin, &QDoubleSpinBox::editingFinished, [this, pItem, pTargetSpin]()
	{
		// Code Modification - LOD Generator Background Tasks: Focus loss while the UI locks for a job is not an edit.
		if (IsBusy() && !m_applyingSettings)
		{
			return;
		}
		// End of Code Modification - LOD Generator Background Tasks
		m_pLodTree->setCurrentItem(pItem);
		if (m_updatingLodConfiguration)
		{
			return;
		}
		pItem->setData(eLodColumn_Name, eLodRole_TargetRatio, static_cast<float>(pTargetSpin->value() / 100.0));
		if (m_hasGeneratedPreview)
		{
			// Code Modification - LOD Generator Background Tasks: Regenerate this row as a cancellable job.
			SLODGeneratorJobScope job(this);
			m_stepProgressStart = 0;
			m_stepProgressEnd = 100;
			// End of Code Modification - LOD Generator Background Tasks
			if (GeneratePreviewLod(pItem))
			{
				m_pLodTree->setCurrentItem(pItem);
				SetStatus(QString("%1 preview updated. No files were written.").arg(pItem->text(eLodColumn_Name)));
			}
		}
		else
		{
			SetStatus("Triangle target updated. Preview LOD Chain will use the new value.");
		}
	});

	connect(pMaterialCombo, static_cast<void (QComboBox::*)(int)>(&QComboBox::currentIndexChanged),
		[this, pItem, pMaterialCombo](int index)
	{
		if (m_updatingLodConfiguration)
		{
			return;
		}
		m_pLodTree->setCurrentItem(pItem);
		pItem->setData(eLodColumn_Name, eLodRole_MaterialAutomatic, index == 0);
		pItem->setData(eLodColumn_Name, eLodRole_MaterialCount, pMaterialCombo->currentData().toInt());
		SetStatus("Material budget updated. Generate All will build the requested atlas sets.");
	});

	connect(pResolutionCombo, static_cast<void (QComboBox::*)(int)>(&QComboBox::currentIndexChanged),
		[this, pItem, pResolutionCombo](int index)
	{
		if (m_updatingLodConfiguration)
		{
			return;
		}
		m_pLodTree->setCurrentItem(pItem);
		pItem->setData(eLodColumn_Name, eLodRole_ResolutionAutomatic, index == 0);
		pItem->setData(eLodColumn_Name, eLodRole_Resolution, pResolutionCombo->currentData().toInt());
		SetStatus("Texture resolution updated. Generate All will use the new value.");
	});

	connect(pTextureSourceCombo, static_cast<void (QComboBox::*)(int)>(&QComboBox::currentIndexChanged),
		[this, pItem, pMaterialCombo, pResolutionCombo, pTextureSourceCombo](int)
	{
		if (m_updatingLodConfiguration)
		{
			return;
		}
		m_pLodTree->setCurrentItem(pItem);
		const int lod = pItem->data(eLodColumn_Name, eLodRole_Id).toInt();
		int sourceLod = pTextureSourceCombo->currentData().toInt();
		if (sourceLod > 0)
		{
			// Code Modification - LOD Generator Canonical Texture Reuse: A LOD that
			// merely reuses another LOD does not own a new texture set. Resolve the
			// chain to the LOD that actually performed the bake so the plan never
			// implies duplicate or progressively downscaled textures.
			sourceLod = ResolveTextureOwnerLod(m_pLodTree, sourceLod);
			pTextureSourceCombo->blockSignals(true);
			pTextureSourceCombo->setItemData(pTextureSourceCombo->currentIndex(), sourceLod);
			pTextureSourceCombo->setItemText(
				pTextureSourceCombo->currentIndex(),
				QString("Reuse LOD%1").arg(sourceLod));
			pTextureSourceCombo->blockSignals(false);
			// End of Code Modification - LOD Generator Canonical Texture Reuse
		}
		pItem->setData(eLodColumn_Name, eLodRole_TextureSourceLod, sourceLod);
		const bool reusePrevious = sourceLod > 0;
		if (reusePrevious)
		{
			QTreeWidgetItem* pSourceItem = m_pLodTree->topLevelItem(sourceLod);
			if (pSourceItem)
			{
				const int inheritedMaterials =
					pSourceItem->data(eLodColumn_Name, eLodRole_MaterialCount).toInt();
				const int inheritedResolution =
					pSourceItem->data(eLodColumn_Name, eLodRole_Resolution).toInt();
				pItem->setData(eLodColumn_Name, eLodRole_MaterialCount, inheritedMaterials);
				pItem->setData(eLodColumn_Name, eLodRole_Resolution, inheritedResolution);
				pMaterialCombo->setItemData(0, inheritedMaterials);
				pMaterialCombo->setItemText(0, QString("Reuse (%1)").arg(inheritedMaterials));
				pMaterialCombo->setCurrentIndex(0);
				pResolutionCombo->setItemData(0, inheritedResolution);
				pResolutionCombo->setItemText(0, QString("Reuse (%1)").arg(inheritedResolution));
				pResolutionCombo->setCurrentIndex(0);
			}
		}
		else
		{
			const int sourceMaterials = max(1, static_cast<int>(m_pPreview->GetMaterialCount()));
			const bool hasAuthoredTexture = m_sourceTextureResolution > 64;
			const int automaticMaterials = max(1, sourceMaterials >> lod);
			const int automaticResolution = clamp_tpl(
				hasAuthoredTexture
					? max(256, m_sourceTextureResolution >> lod)
					: (lod == 1 ? 1024 : (lod == 2 ? 512 : 256)),
				256,
				4096);
			pItem->setData(eLodColumn_Name, eLodRole_MaterialCount, automaticMaterials);
			pItem->setData(eLodColumn_Name, eLodRole_Resolution, automaticResolution);
			pMaterialCombo->setItemData(0, automaticMaterials);
			pMaterialCombo->setItemText(0, QString("Auto (%1)").arg(automaticMaterials));
			pMaterialCombo->setCurrentIndex(0);
			pResolutionCombo->setItemData(0, automaticResolution);
			pResolutionCombo->setItemText(0, QString("Auto (%1)").arg(automaticResolution));
			pResolutionCombo->setCurrentIndex(0);
		}
		pMaterialCombo->setEnabled(!reusePrevious);
		pResolutionCombo->setEnabled(!reusePrevious);
		SetStatus(reusePrevious
			? QString("%1 will reuse LOD%2 UVs, textures, and material.").arg(pItem->text(eLodColumn_Name)).arg(sourceLod)
			: QString("%1 will bake its own material sets directly from LOD0.").arg(pItem->text(eLodColumn_Name)));

		// Code Modification - LOD Generator Nearest Bake Reuse: A reused row always
		// follows the closest preceding LOD that owns a bake. If an intermediate LOD
		// changes from reuse to Bake LOD0, every reused row below it must immediately
		// adopt that newer material, UV set, texture resolution, and texture owner.
		int nearestBakedLod = sourceLod > 0 ? sourceLod : lod;
		for (int downstreamRow = lod + 1; downstreamRow < m_pLodTree->topLevelItemCount(); ++downstreamRow)
		{
			QTreeWidgetItem* pDownstream = m_pLodTree->topLevelItem(downstreamRow);
			const int configuredSource =
				pDownstream->data(eLodColumn_Name, eLodRole_TextureSourceLod).toInt();
			if (configuredSource <= 0)
			{
				nearestBakedLod = downstreamRow;
				continue;
			}
			const int resolvedSource = nearestBakedLod;
			QTreeWidgetItem* pResolvedItem = m_pLodTree->topLevelItem(resolvedSource);
			QComboBox* pDownstreamSource = qobject_cast<QComboBox*>(
				m_pLodTree->itemWidget(pDownstream, eLodColumn_TextureSource));
			QComboBox* pDownstreamMaterials = qobject_cast<QComboBox*>(
				m_pLodTree->itemWidget(pDownstream, eLodColumn_Materials));
			QComboBox* pDownstreamResolution = qobject_cast<QComboBox*>(
				m_pLodTree->itemWidget(pDownstream, eLodColumn_Resolution));
			if (!pResolvedItem || !pDownstreamSource || !pDownstreamMaterials || !pDownstreamResolution)
			{
				continue;
			}
			const int inheritedMaterials =
				pResolvedItem->data(eLodColumn_Name, eLodRole_MaterialCount).toInt();
			const int inheritedResolution =
				pResolvedItem->data(eLodColumn_Name, eLodRole_Resolution).toInt();
			pDownstream->setData(eLodColumn_Name, eLodRole_TextureSourceLod, resolvedSource);
			pDownstream->setData(eLodColumn_Name, eLodRole_MaterialCount, inheritedMaterials);
			pDownstream->setData(eLodColumn_Name, eLodRole_Resolution, inheritedResolution);
			pDownstreamSource->blockSignals(true);
			const int reuseIndex = max(1, pDownstreamSource->currentIndex());
			pDownstreamSource->setItemData(reuseIndex, resolvedSource);
			pDownstreamSource->setItemText(reuseIndex, QString("Reuse LOD%1").arg(resolvedSource));
			pDownstreamSource->setCurrentIndex(reuseIndex);
			pDownstreamSource->blockSignals(false);
			pDownstreamMaterials->setItemData(0, inheritedMaterials);
			pDownstreamMaterials->setItemText(0, QString("Reuse (%1)").arg(inheritedMaterials));
			pDownstreamMaterials->setCurrentIndex(0);
			pDownstreamMaterials->setEnabled(false);
			pDownstreamResolution->setItemData(0, inheritedResolution);
			pDownstreamResolution->setItemText(0, QString("Reuse (%1)").arg(inheritedResolution));
			pDownstreamResolution->setCurrentIndex(0);
			pDownstreamResolution->setEnabled(false);
		}
		// End of Code Modification - LOD Generator Nearest Bake Reuse
	});
}

void CLODGeneratorWindow::ApplyAutomaticLodSettings()
{
	// Code Modification - LOD Generator Smart Defaults: Material count follows the
	// source budget, textured assets halve linear resolution per LOD, and flat-color
	// sources retain a useful 1K first bake instead of inheriting tiny default maps.
	m_updatingLodConfiguration = true;
	for (int row = 1; row < m_pLodTree->topLevelItemCount(); ++row)
	{
		QTreeWidgetItem* pItem = m_pLodTree->topLevelItem(row);
		const int lod = pItem->data(eLodColumn_Name, eLodRole_Id).toInt();
		const float ratio = powf(0.5f, static_cast<float>(lod));
		ConfigureLodRow(pItem, lod, ratio);
	}

	for (int row = 2; row < m_pLodTree->topLevelItemCount(); ++row)
	{
		QTreeWidgetItem* pItem = m_pLodTree->topLevelItem(row);
		QTreeWidgetItem* pPrevious = m_pLodTree->topLevelItem(row - 1);
		const int lod = pItem->data(eLodColumn_Name, eLodRole_Id).toInt();
		const int previousTextureSource =
			pPrevious->data(eLodColumn_Name, eLodRole_TextureSourceLod).toInt();
		const bool canReusePrevious =
			previousTextureSource > 0
				|| (pItem->data(eLodColumn_Name, eLodRole_MaterialCount).toInt() == 1
					&& pPrevious->data(eLodColumn_Name, eLodRole_MaterialCount).toInt() == 1
					&& pItem->data(eLodColumn_Name, eLodRole_Resolution).toInt()
						== pPrevious->data(eLodColumn_Name, eLodRole_Resolution).toInt());
		QComboBox* pTextureSource = qobject_cast<QComboBox*>(
			m_pLodTree->itemWidget(pItem, eLodColumn_TextureSource));
		if (canReusePrevious && pTextureSource && pTextureSource->count() > 1)
		{
			const int bakedTextureSource = previousTextureSource > 0 ? previousTextureSource : lod - 1;
			QTreeWidgetItem* pBakedSource = m_pLodTree->topLevelItem(bakedTextureSource);
			const int inheritedMaterials =
				pBakedSource->data(eLodColumn_Name, eLodRole_MaterialCount).toInt();
			const int inheritedResolution =
				pBakedSource->data(eLodColumn_Name, eLodRole_Resolution).toInt();
			pTextureSource->setItemData(1, bakedTextureSource);
			pTextureSource->setItemText(1, QString("Reuse LOD%1").arg(bakedTextureSource));
			pTextureSource->setCurrentIndex(1);
			pItem->setData(eLodColumn_Name, eLodRole_TextureSourceLod, bakedTextureSource);
			pItem->setData(eLodColumn_Name, eLodRole_MaterialCount, inheritedMaterials);
			pItem->setData(eLodColumn_Name, eLodRole_Resolution, inheritedResolution);
			QComboBox* pMaterials = qobject_cast<QComboBox*>(
				m_pLodTree->itemWidget(pItem, eLodColumn_Materials));
			QComboBox* pResolution = qobject_cast<QComboBox*>(
				m_pLodTree->itemWidget(pItem, eLodColumn_Resolution));
			pMaterials->setItemData(0, inheritedMaterials);
			pMaterials->setItemText(0, QString("Reuse (%1)").arg(inheritedMaterials));
			pMaterials->setCurrentIndex(0);
			pMaterials->setEnabled(false);
			pResolution->setItemData(0, inheritedResolution);
			pResolution->setItemText(0, QString("Reuse (%1)").arg(inheritedResolution));
			pResolution->setCurrentIndex(0);
			pResolution->setEnabled(false);
		}
		else
		{
			pItem->setData(eLodColumn_Name, eLodRole_TextureSourceLod, 0);
		}
	}
	m_updatingLodConfiguration = false;
	// End of Code Modification - LOD Generator Smart Defaults
}

void CLODGeneratorWindow::OnLodSelectionChanged()
{
	const int lod = GetSelectedLod();
	RefreshLodRowAppearance();
	m_pPreview->SetSelectedLod(lod);
	RefreshSelectedLodInformation();
}

void CLODGeneratorWindow::RefreshLodRowAppearance()
{
	if (!m_pLodTree)
	{
		return;
	}

	// Code Modification - LOD Generator Chain Selection: Item widgets are separate
	// Qt controls and do not inherit QTreeWidget's selected-row brush. Mirror the
	// active state explicitly so text and editable cells read as one continuous row.
	QTreeWidgetItem* pSelectedItem = m_pLodTree->currentItem();
	for (int row = 0; row < m_pLodTree->topLevelItemCount(); ++row)
	{
		QTreeWidgetItem* pItem = m_pLodTree->topLevelItem(row);
		const bool selected = pItem == pSelectedItem;
		for (int column = eLodColumn_Target; column <= eLodColumn_TextureSource; ++column)
		{
			QWidget* pEditor = m_pLodTree->itemWidget(pItem, column);
			if (!pEditor)
			{
				continue;
			}
			pEditor->setProperty("lodRowSelected", selected);
			pEditor->style()->unpolish(pEditor);
			pEditor->style()->polish(pEditor);
			pEditor->update();
		}
	}
	// End of Code Modification - LOD Generator Chain Selection
}

void CLODGeneratorWindow::RefreshSelectedLodInformation()
{
	const int lod = GetSelectedLod();
	IStatObj* pObject = m_pPreview->GetDisplayedObject();
	if (!pObject)
	{
		m_pPreviewStatsLabel->setText(QString("LOD%1 is planned but has not been generated yet.").arg(lod));
		return;
	}

	IStatObj::SStatistics statistics;
	pObject->GetStatistics(statistics);
	m_pPreviewStatsLabel->setText(QString(
		"LOD%1  |  Triangles: %2  |  Vertices: %3  |  Submeshes: %4  |  Draw Calls: %5")
		.arg(lod)
		.arg(statistics.nIndices / 3)
		.arg(statistics.nVertices)
		.arg(statistics.nSubMeshCount)
		.arg(statistics.nDrawCalls));
}

int CLODGeneratorWindow::GetSelectedLod() const
{
	QTreeWidgetItem* pItem = m_pLodTree->currentItem();
	return pItem ? pItem->data(eLodColumn_Name, eLodRole_Id).toInt() : 0;
}

void CLODGeneratorWindow::OnWireframeToggled(bool enabled)
{
	m_pPreview->EnableWireframeRendering(enabled);
	m_pPreview->update();
}

void CLODGeneratorWindow::OnNormalsToggled(bool enabled)
{
	m_pPreview->SetShowNormals(enabled);
	m_pPreview->update();
}

void CLODGeneratorWindow::OnFitCamera()
{
	m_pPreview->FitToScreen();
	m_pPreview->update();
}

void CLODGeneratorWindow::OnAddLod()
{
	int highestLod = 0;
	for (int i = 0; i < m_pLodTree->topLevelItemCount(); ++i)
	{
		highestLod = max(highestLod, m_pLodTree->topLevelItem(i)->data(eLodColumn_Name, eLodRole_Id).toInt());
	}
	if (highestLod >= MAX_STATOBJ_LODS_NUM - 1)
	{
		SetStatus("The static-object LOD limit has been reached.", true);
		return;
	}
	AddPlannedLodRow(highestLod + 1, powf(0.5f, static_cast<float>(highestLod + 1)));
	m_pLodCountSpin->blockSignals(true);
	m_pLodCountSpin->setValue(highestLod + 1);
	m_pLodCountSpin->blockSignals(false);
	InvalidateGeneratedGeometry("LOD chain changed. Generate the chain again before exporting.");
	SetStatus(QString("LOD%1 added to the planned chain.").arg(highestLod + 1));
}

void CLODGeneratorWindow::OnRemoveLod()
{
	QTreeWidgetItem* pItem = m_pLodTree->currentItem();
	if (!pItem)
	{
		return;
	}
	const int lod = pItem->data(eLodColumn_Name, eLodRole_Id).toInt();
	if (lod == 0)
	{
		SetStatus("LOD0 is the protected source and cannot be removed.", true);
		return;
	}
	delete pItem;
	m_pLodCountSpin->blockSignals(true);
	m_pLodCountSpin->setValue(max(1, m_pLodTree->topLevelItemCount() - 1));
	m_pLodCountSpin->blockSignals(false);
	InvalidateGeneratedGeometry("LOD chain changed. Generate the chain again before exporting.");
	SetStatus(QString("Planned LOD%1 removed.").arg(lod));
}

void CLODGeneratorWindow::OnAutoDistribute()
{
	ApplyAutomaticLodSettings();
	InvalidateGeneratedGeometry("LOD distribution changed. Generate the chain again before exporting.");
	SetStatus("Triangle, material, resolution, and texture-source settings restored to Auto.");
}

void CLODGeneratorWindow::OnGeometryMethodChanged(int index)
{
	m_pModernGroup->setVisible(index == eGeometryMethod_AttributeAware);
	m_pVisualChangeGroup->setVisible(false);
	m_pVoxelGroup->setVisible(index == eGeometryMethod_VoxelRemesh);

	// Code Modification - LOD Generator Voxel Material Requirement: Remeshing
	// intentionally discards the source topology and UV layout, so it cannot produce
	// a valid Preserve Materials result. Keep the familiar two material modes, but
	// lock Voxel Remesh to the bake path instead of presenting a misleading choice.
	if (m_pProcessingModeCombo)
	{
		if (index != eGeometryMethod_AttributeAware)
		{
			m_pProcessingModeCombo->setCurrentIndex(1);
			m_pProcessingModeCombo->setEnabled(false);
			m_pProcessingModeCombo->setToolTip(
				"Topology remeshing creates a new UV layout, so Material Bake is required.");
		}
		else
		{
			m_pProcessingModeCombo->setEnabled(true);
			m_pProcessingModeCombo->setToolTip(
				"Decimation Only preserves the original UVs and materials. "
				"Material Bake uses the per-LOD material, resolution, and texture-source plan.");
		}
	}
	// End of Code Modification - LOD Generator Voxel Material Requirement
	if (m_pLodTree && m_pLodTree->topLevelItemCount() > 1)
	{
		ApplyAutomaticLodSettings();
		OnProcessingModeChanged(m_pProcessingModeCombo ? m_pProcessingModeCombo->currentIndex() : 1);
	}
	InvalidateGeneratedGeometry("Geometry method changed. Generate the chain again before exporting.");
}

void CLODGeneratorWindow::OnProcessingModeChanged(int index)
{
	if (((m_pGeometryMethodCombo && GeometryMethodRequiresBake(m_pGeometryMethodCombo))
		|| LastLodUsesBillboard()) // Code Modification - LOD Generator Billboard LOD: plane LODs always bake.
		&& index != 1)
	{
		m_pProcessingModeCombo->setCurrentIndex(1);
		return;
	}
	const bool materialBakeEnabled = index == 1;
	if (m_pBakeOptionsGroup)
	{
		m_pBakeOptionsGroup->setEnabled(materialBakeEnabled);
		m_pBakeMapsGroup->setEnabled(materialBakeEnabled);
		m_pBakeOutputGroup->setEnabled(materialBakeEnabled);
	}
	for (int row = 1; m_pLodTree && row < m_pLodTree->topLevelItemCount(); ++row)
	{
		QTreeWidgetItem* pItem = m_pLodTree->topLevelItem(row);
		const bool reusesPrevious = pItem->data(eLodColumn_Name, eLodRole_TextureSourceLod).toInt() > 0;
		QWidget* pMaterials = m_pLodTree->itemWidget(pItem, eLodColumn_Materials);
		QWidget* pResolution = m_pLodTree->itemWidget(pItem, eLodColumn_Resolution);
		QWidget* pTextureSource = m_pLodTree->itemWidget(pItem, eLodColumn_TextureSource);
		if (pMaterials)
		{
			pMaterials->setEnabled(materialBakeEnabled && !reusesPrevious);
		}
		if (pResolution)
		{
			pResolution->setEnabled(materialBakeEnabled && !reusesPrevious);
		}
		if (pTextureSource)
		{
			pTextureSource->setEnabled(materialBakeEnabled);
		}
	}
	SetStatus(materialBakeEnabled
		? "Material Bake enabled. Preview uses the per-LOD automatic plan; Generate All bakes and exports it."
		: "Decimation Only preserves the source UVs, textures, and materials.");
}

void CLODGeneratorWindow::OnGenerationSettingsChanged()
{
	// Code Modification - LOD Generator Background Tasks: A running job keeps its preview; only scripted
	// or batch settings changes may invalidate it.
	if (IsBusy() && !m_applyingSettings)
	{
		return;
	}
	// End of Code Modification - LOD Generator Background Tasks
	InvalidateGeneratedGeometry("Geometry settings changed. Generate the chain again before exporting.");
}

bool CLODGeneratorWindow::GeneratePreviewLod(QTreeWidgetItem* pItem)
{
	if (!pItem || !m_sourceValid)
	{
		return false;
	}

	const int lod = pItem->data(eLodColumn_Name, eLodRole_Id).toInt();
	if (lod <= 0)
	{
		return false;
	}

	// Code Modification - LOD Generator Billboard LOD: The last row may be a plane LOD instead of a decimation.
	if (LastLodUsesBillboard() && IsLastLodRow(m_pLodTree->indexOfTopLevelItem(pItem)))
	{
		return GenerateBillboardLod(pItem, lod, false);
	}
	// End of Code Modification - LOD Generator Billboard LOD
	const float ratio = pItem->data(eLodColumn_Name, eLodRole_TargetRatio).isValid()
		? pItem->data(eLodColumn_Name, eLodRole_TargetRatio).toFloat()
		: powf(0.5f, static_cast<float>(lod));
	IStatObj* pLod0 = m_pPreview->GetSourceObject();
	const int geometryMethod = m_pGeometryMethodCombo->currentIndex();
	IStatObj* pSimplificationSource =
		geometryMethod == eGeometryMethod_VoxelRemesh
			? m_pVoxelCanonicalObject.get()
			: pLod0;
	if (!pSimplificationSource)
	{
		pItem->setText(eLodColumn_Status, "Remesh Source Missing");
		SetStatus("The remesh method has no canonical source. Run Preview LOD Chain again.", true);
		return false;
	}

	IStatObj::SStatistics simplificationStatistics;
	pSimplificationSource->GetStatistics(simplificationStatistics);
	const int simplificationTriangles = max(1, simplificationStatistics.nIndices / 3);
	IStatObj::SStatistics lod0Statistics;
	pLod0->GetStatistics(lod0Statistics);
	const int lod0Triangles = max(1, lod0Statistics.nIndices / 3);
	// Code Modification - LOD Generator Voxel Target Semantics: A coarse voxel
	// reconstruction may already be cheaper than LOD0, while a dense reconstruction
	// may be substantially more expensive. Use the cheaper source as the budget
	// baseline so percentages always reduce the remesh without allowing a generated
	// LOD to exceed the corresponding percentage of the authored LOD0.
	const int targetBaselineTriangles = min(lod0Triangles, simplificationTriangles);
	const int desiredTriangles =
		max(1, static_cast<int>(targetBaselineTriangles * ratio + 0.5f));
	// End of Code Modification - LOD Generator Voxel Target Semantics

	SMeshoptimizerSettings settings;
	// Code Modification - LOD Generator Canonical Voxel Chain: Per-LOD triangle
	// targets are evaluated independently against the cached remesh. This avoids
	// progressive error and guarantees the displayed percentages remain useful
	// even when voxelization has already reduced the original source substantially.
	settings.targetRatio = clamp_tpl(
		static_cast<float>(desiredTriangles) / static_cast<float>(simplificationTriangles),
		0.0001f,
		1.0f);
	settings.maximumError = static_cast<float>(m_pMaximumErrorSpin->value());
	settings.normalWeight = static_cast<float>(m_pNormalWeightSpin->value());
	settings.uvWeight = m_pGeometryMethodCombo->currentIndex() == eGeometryMethod_VoxelRemesh
		? 0.0f
		: static_cast<float>(m_pUvWeightSpin->value());
	settings.protectBorders =
		m_pGeometryMethodCombo->currentIndex() == eGeometryMethod_AttributeAware
		&& m_pProtectBordersCheck->isChecked();
	settings.permissive = m_pPermissiveCheck->isChecked();
	settings.regularize = m_pRegularizeCheck->isChecked();
	settings.pruneComponents = m_pPruneComponentsCheck->isChecked();
	// End of Code Modification - LOD Generator Canonical Voxel Chain

	CMeshoptimizerBackend backend;
	SMeshoptimizerResult result;
	// Code Modification - LOD Generator Background Tasks: Decimate and transfer normals on the worker thread.
	const bool transferNormals = m_pTransferLod0NormalsCheck && m_pTransferLod0NormalsCheck->isChecked();
	IStatObj* pReferenceLod0 = m_pPreview->GetSourceObject();
	bool generated = false;
	bool transferred = true;
	SNormalTransferResult transferResult;
	RunHeavyStep([&]()
	{
		generated = backend.Generate(pSimplificationSource, settings, result);
		if (generated && transferNormals)
		{
			CNormalTransferBackend transferBackend;
			transferred = transferBackend.Transfer(pReferenceLod0, result.pStatObj, transferResult);
		}
		return generated && transferred;
	}, -1, -1);
	if (!generated)
	// End of Code Modification - LOD Generator Background Tasks
	{
		pItem->setText(eLodColumn_Status, "Failed");
		SetStatus(QString("LOD%1 generation failed: %2").arg(lod).arg(result.errorMessage.c_str()), true);
		return false;
	}

	if (transferNormals) // Code Modification - LOD Generator Background Tasks: transfer already ran above.
	{
		if (!transferred)
		{
			pItem->setText(eLodColumn_Status, "Normal Transfer Failed");
			SetStatus(
				QString("LOD%1 normal transfer failed: %2")
					.arg(lod)
					.arg(transferResult.errorMessage.c_str()),
				true);
			return false;
		}
	}

	m_pPreview->SetGeneratedLod(lod, result.pStatObj);
	pItem->setText(eLodColumn_Triangles, QString::number(result.outputTriangles));
	if (result.outputTriangles > desiredTriangles * 1.05f)
	{
		pItem->setText(eLodColumn_Status, QString("Preview / Limited by Error %1").arg(result.resultError, 0, 'g', 4));
	}
	else
	{
		pItem->setText(eLodColumn_Status, QString("Preview / Error %1").arg(result.resultError, 0, 'g', 4));
	}
	return true;
}

void CLODGeneratorWindow::OnGenerateRequested()
{
	// Code Modification - LOD Generator Background Tasks: The slot is a UI entry; the work lives in RunPreviewChain.
	if (!IsBusy())
	{
		RunPreviewChain();
	}
	// End of Code Modification - LOD Generator Background Tasks
}

// Code Modification - LOD Generator Background Tasks: Former OnGenerateRequested body, now cancellable and
// running its backends on the worker thread. Returns whether every planned LOD was generated.
bool CLODGeneratorWindow::RunPreviewChain()
{
	if (!m_sourceValid)
	{
		SetStatus("A valid source CGF is required before generation.", true);
		return false;
	}
	SLODGeneratorJobScope job(this);

	// Code Modification - LOD Generator Preview Selection: Remember the authored
	// LOD being inspected before ClearGeneratedLods temporarily falls back to LOD0.
	// Regeneration is commonly used for A/B comparisons, so changing the inspected
	// row here would hide the exact result the artist requested to refresh.
	const int previouslySelectedLod = GetSelectedLod();
	m_pPreview->ClearGeneratedLods();
	m_pVoxelCanonicalObject = nullptr;
	m_hasGeneratedPreview = false;
	m_pProgressBar->setValue(0);

	// Code Modification - LOD Generator Voxel Canonical Surface: Reconstruct LOD0
	// once per preview request, then decimate every planned LOD directly from this
	// shared surface. The expensive topology repair is therefore not repeated per row.
	const int geometryMethod = m_pGeometryMethodCombo->currentIndex();
	const bool voxelMethod = geometryMethod == eGeometryMethod_VoxelRemesh;
	if (voxelMethod)
	{
		SetStatus("Voxelizing LOD0 and reconstructing the canonical surface...");
		SVoxelRemeshSettings voxelSettings;
		voxelSettings.resolution = m_pVoxelResolutionSpin->value();
		voxelSettings.mergeDistanceVoxels = m_pVoxelMergeDistanceSpin->value();
		voxelSettings.shellThicknessVoxels = m_pVoxelShellThicknessSpin->value();
		voxelSettings.smoothingPasses = m_pVoxelSmoothingSpin->value();
		switch (m_pVoxelSurfaceModeCombo->currentIndex())
		{
		case 1:
			voxelSettings.surfaceMode = EVoxelSurfaceMode::Solid;
			break;
		case 2:
			voxelSettings.surfaceMode = EVoxelSurfaceMode::Shell;
			break;
		default:
			voxelSettings.surfaceMode = EVoxelSurfaceMode::Auto;
			break;
		}

		SVoxelRemeshResult voxelResult;
		CVoxelRemeshBackend voxelBackend;
		IStatObj* pVoxelSource = m_pPreview->GetSourceObject();
		if (!RunHeavyStep([&]() { return voxelBackend.Generate(pVoxelSource, voxelSettings, voxelResult); }, 0, 15))
		{
			if (LODGeneratorTasks::IsCancelRequested())
			{
				SetStatus("Preview cancelled during voxel remesh. No files were written.");
				return false;
			}
			SetStatus(
				QString("Voxel Remesh failed: %1").arg(voxelResult.errorMessage.c_str()),
				true);
			return false;
		}
		m_pVoxelCanonicalObject = voxelResult.pStatObj;
		m_pProgressBar->setValue(15);
	}
	// End of Code Modification - LOD Generator Voxel Canonical Surface

	const int plannedCount = max(0, m_pLodTree->topLevelItemCount() - 1);
	int generatedCount = 0;
	for (int row = 1; row < m_pLodTree->topLevelItemCount(); ++row)
	{
		const int startProgress =
			m_pGeometryMethodCombo->currentIndex() == eGeometryMethod_VoxelRemesh
				? 15
				: 0;
		m_stepProgressStart = plannedCount > 0 ? startProgress + generatedCount * (100 - startProgress) / plannedCount : 0;
		m_stepProgressEnd = plannedCount > 0 ? startProgress + (generatedCount + 1) * (100 - startProgress) / plannedCount : 100;
		const bool generated = GeneratePreviewLod(m_pLodTree->topLevelItem(row));
		if (LODGeneratorTasks::IsCancelRequested())
		{
			m_pLodTree->topLevelItem(row)->setText(eLodColumn_Status, "Cancelled");
			InvalidateGeneratedGeometry("Preview cancelled. No files were written.");
			return false;
		}
		if (!generated)
		{
			return false;
		}
		++generatedCount;
		m_pProgressBar->setValue(
			plannedCount > 0
				? startProgress + generatedCount * (100 - startProgress) / plannedCount
				: 100);
	}

	if (generatedCount == 0)
	{
		SetStatus("No planned LODs were available. Add a LOD or increase Number of LODs.", true);
		return false;
	}

	m_hasGeneratedPreview = true;
	m_pProgressBar->setValue(100);
	QTreeWidgetItem* pRestoredItem = nullptr;
	for (int row = 0; row < m_pLodTree->topLevelItemCount(); ++row)
	{
		QTreeWidgetItem* pCandidate = m_pLodTree->topLevelItem(row);
		if (pCandidate
			&& pCandidate->data(eLodColumn_Name, eLodRole_Id).toInt() == previouslySelectedLod)
		{
			pRestoredItem = pCandidate;
			break;
		}
	}
	if (!pRestoredItem && m_pLodTree->topLevelItemCount() > 1)
	{
		pRestoredItem = m_pLodTree->topLevelItem(1);
	}
	if (pRestoredItem)
	{
		m_pLodTree->setCurrentItem(pRestoredItem);
		const int restoredLod = pRestoredItem->data(eLodColumn_Name, eLodRole_Id).toInt();
		// setCurrentItem does not emit itemSelectionChanged when the same row was
		// already current, while ClearGeneratedLods always resets the viewport.
		m_pPreview->SetSelectedLod(restoredLod);
		RefreshLodRowAppearance();
		RefreshSelectedLodInformation();
	}
	// End of Code Modification - LOD Generator Preview Selection
	SetStatus(
		m_pGeometryMethodCombo->currentIndex() == eGeometryMethod_VoxelRemesh
			? QString("Voxel-remeshed and previewed %1 LOD(s) from one canonical surface. No files were written.")
				.arg(generatedCount)
			: QString("Previewed %1 LOD(s) with the automatic material and texture plan. No files were written.")
				.arg(generatedCount));
	return true;
}
// End of Code Modification - LOD Generator Background Tasks

void CLODGeneratorWindow::OnLodCountChanged(int)
{
	if (m_sourceValid)
	{
		InvalidateGeneratedGeometry("LOD chain updated. Generate the chain to refresh its preview meshes.");
		RefreshLodChain();
	}
}

void CLODGeneratorWindow::InvalidateGeneratedGeometry(const QString& reason)
{
	// Code Modification - LOD Generator State Safety: Central invalidation keeps the
	// preview, export actions, and visible settings consistent after authoring changes.
	if (!m_sourceValid || !m_pPreview)
	{
		return;
	}

	m_pPreview->ClearGeneratedLods();
	m_pPreview->SetSelectedLod(0);
	m_pVoxelCanonicalObject = nullptr;
	m_hasGeneratedPreview = false;
	m_pProgressBar->setValue(0);
	SetStatus(reason);
	// End of Code Modification - LOD Generator State Safety
}

bool CLODGeneratorWindow::BakeMaterialChain()
{
	if (!m_sourceValid)
	{
		SetStatus("A valid source CGF is required before material baking.", true);
		return false;
	}

	if (!m_pProcessingModeCombo || m_pProcessingModeCombo->currentIndex() == 0)
	{
		return true;
	}

	const QFileInfo sourceInfo(ResolveSourcePath());
	const QString textureDirectory = QDir(sourceInfo.absolutePath()).filePath("textures_lod");
	// Code Modification - LOD Generator Per-LOD Bake Plan: Clean only files owned by
	// this source before rebuilding the complete chain, keeping repeated Generate All
	// runs deterministic without touching authored textures in the asset directory.
	CleanGeneratedTextures(
		sourceInfo.absolutePath(),
		textureDirectory,
		sourceInfo.completeBaseName(),
		-1);
	// Code Modification - LOD Generator Final Preview Selection: Material generation
	// replaces preview objects in place, so preserve the artist's inspected LOD and show
	// that same row with its final UVs, normals, material, and textures after generation.
	const int previouslySelectedLod = GetSelectedLod();
	// End of Code Modification - LOD Generator Final Preview Selection
	const int plannedCount = max(1, m_pLodTree->topLevelItemCount() - 1);
	IStatObj* pReferenceLod0 = m_pPreview->GetSourceObject(); // Code Modification - LOD Generator Background Tasks: worker input.
	const bool transferNormals = m_pTransferLod0NormalsCheck && m_pTransferLod0NormalsCheck->isChecked(); // Code Modification - LOD Generator Background Tasks: read once on the UI thread.
	for (int row = 1; row < m_pLodTree->topLevelItemCount(); ++row)
	{
		// Code Modification - LOD Generator Cancel: Stop between LODs and map worker progress to this row.
		if (LODGeneratorTasks::IsCancelRequested())
		{
			SetStatus("Material bake cancelled.");
			return false;
		}
		m_stepProgressStart = ((row - 1) * 100) / plannedCount;
		m_stepProgressEnd = (row * 100) / plannedCount;
		// End of Code Modification - LOD Generator Cancel
		QTreeWidgetItem* pItem = m_pLodTree->topLevelItem(row);
		const int lod = pItem->data(eLodColumn_Name, eLodRole_Id).toInt();
		const int configuredTextureSource =
			pItem->data(eLodColumn_Name, eLodRole_TextureSourceLod).toInt();
		const int textureSourceLod =
			ResolveTextureOwnerLod(m_pLodTree, configuredTextureSource);
		pItem->setData(eLodColumn_Name, eLodRole_TextureSourceLod, textureSourceLod);
		// Code Modification - LOD Generator Billboard LOD: A plane LOD bakes its own atlas from LOD0 and never
		// reuses another LOD's material, whose UVs belong to a different surface.
		if (LastLodUsesBillboard() && IsLastLodRow(row))
		{
			if (!GenerateBillboardLod(pItem, lod, true))
			{
				return false;
			}
			m_pProgressBar->setValue((row * 100) / plannedCount);
			continue;
		}
		// End of Code Modification - LOD Generator Billboard LOD
		const int resolution = pItem->data(eLodColumn_Name, eLodRole_Resolution).toInt();
		const int materialCount = pItem->data(eLodColumn_Name, eLodRole_MaterialCount).toInt();
		IStatObj* pGeneratedLod = m_pPreview->GetGeneratedLod(lod);
		if (!pGeneratedLod)
		{
			SetStatus(QString("LOD%1 has no generated preview. Run Preview LOD Chain first.").arg(lod), true);
			return false;
		}

		if (textureSourceLod > 0)
		{
			QTreeWidgetItem* pPreviousItem = m_pLodTree->topLevelItem(row - 1);
			IStatObj* pPreviousGeometry = m_pPreview->GetGeneratedLod(lod - 1);
			IStatObj* pBakedTextureSource = m_pPreview->GetGeneratedLod(textureSourceLod);
			if (!pPreviousGeometry || !pBakedTextureSource || !pPreviousItem)
			{
				SetStatus(QString("LOD%1 cannot reuse an unavailable LOD%2.").arg(lod).arg(textureSourceLod), true);
				return false;
			}

			const float targetRatio = pItem->data(eLodColumn_Name, eLodRole_TargetRatio).toFloat();
			const float previousRatio = pPreviousItem->data(eLodColumn_Name, eLodRole_TargetRatio).toFloat();
			SMeshoptimizerSettings decimationSettings;
			decimationSettings.targetRatio = clamp_tpl(targetRatio / max(previousRatio, 0.0001f), 0.0001f, 1.0f);
			decimationSettings.maximumError = static_cast<float>(m_pMaximumErrorSpin->value());
			decimationSettings.normalWeight = static_cast<float>(m_pNormalWeightSpin->value());
			decimationSettings.uvWeight = static_cast<float>(m_pUvWeightSpin->value());
			decimationSettings.protectBorders = m_pProtectBordersCheck->isChecked();
			decimationSettings.permissive = m_pPermissiveCheck->isChecked();
			decimationSettings.regularize = m_pRegularizeCheck->isChecked();
			decimationSettings.pruneComponents = m_pPruneComponentsCheck->isChecked();

			SMeshoptimizerResult decimationResult;
			CMeshoptimizerBackend decimationBackend;
			// Code Modification - LOD Generator Reuse Geometry Chain: Geometry remains
			// progressive from the immediately preceding LOD, while material and UV
			// ownership point directly to the canonical baked LOD. These are separate
			// concerns: reusing textures must neither duplicate them nor skip a geometry
			// reduction level.
			// Code Modification - LOD Generator Background Tasks: Decimate and transfer on the worker thread.
			bool decimated = false;
			bool transferred = true;
			SNormalTransferResult transferResult;
			RunHeavyStep([&]()
			{
				decimated = decimationBackend.Generate(pPreviousGeometry, decimationSettings, decimationResult);
				if (decimated && transferNormals)
				{
					CNormalTransferBackend transferBackend;
					transferred = transferBackend.Transfer(pReferenceLod0, decimationResult.pStatObj, transferResult);
				}
				return decimated && transferred;
			}, -1, -1);
			if (LODGeneratorTasks::IsCancelRequested())
			{
				SetStatus("Material bake cancelled.");
				return false;
			}
			if (!decimated)
			// End of Code Modification - LOD Generator Background Tasks
			{
				SetStatus(QString("LOD%1 reuse decimation failed: %2").arg(lod).arg(decimationResult.errorMessage.c_str()), true);
				return false;
			}
			if (transferNormals) // Code Modification - LOD Generator Background Tasks: transfer already ran above.
			{
				if (!transferred)
				{
					SetStatus(
						QString("LOD%1 normal transfer failed: %2")
							.arg(lod)
							.arg(transferResult.errorMessage.c_str()),
						true);
					return false;
				}
			}
			decimationResult.pStatObj->SetMaterial(pBakedTextureSource->GetMaterial());
			decimationResult.pStatObj->Invalidate(false);
			// End of Code Modification - LOD Generator Reuse Geometry Chain
			m_pPreview->SetGeneratedLod(lod, decimationResult.pStatObj);
			pGeneratedLod = decimationResult.pStatObj;
			pItem->setText(eLodColumn_Triangles, QString::number(decimationResult.outputTriangles));
			pItem->setText(eLodColumn_Status, QString("Reuses LOD%1 material").arg(textureSourceLod));
		}
		else
		{
			SetStatus(QString("Building %1 material atlas set(s) for LOD%2 at %3x%3...")
				.arg(materialCount)
				.arg(lod)
				.arg(resolution));
			SXAtlasSettings atlasSettings;
			atlasSettings.resolution = resolution;
			atlasSettings.padding = m_pAtlasPaddingSpin->value();
			atlasSettings.materialCount = materialCount;
			SXAtlasResult atlasResult;
			CXAtlasBackend atlasBackend;
			// Code Modification - LOD Generator Background Tasks: Unwrap, transfer normals and bake on the
			// worker thread as one step; the backends hop to the main thread for engine objects and files.
			SMaterialBakeSettings bakeSettings;
			bakeSettings.lod = lod;
			bakeSettings.resolution = resolution;
			bakeSettings.padding = m_pAtlasPaddingSpin->value();
			bakeSettings.materialCount = materialCount;
			bakeSettings.sourceBaseName = sourceInfo.completeBaseName().toUtf8().constData();
			bakeSettings.sourceDirectory = sourceInfo.absolutePath().toUtf8().constData();
			bakeSettings.textureOutputDirectory = QDir::toNativeSeparators(textureDirectory).toUtf8().constData();
			SMaterialBakeResult bakeResult;
			SNormalTransferResult finalTransferResult;
			bool unwrapped = false;
			bool finalTransferred = true;
			bool baked = false;
			RunHeavyStep([&]()
			{
				unwrapped = atlasBackend.Generate(pGeneratedLod, atlasSettings, atlasResult);
				if (!unwrapped || LODGeneratorTasks::IsCancelRequested())
				{
					return false;
				}
				if (transferNormals)
				{
					CNormalTransferBackend transferBackend;
					finalTransferred = transferBackend.Transfer(pReferenceLod0, atlasResult.pStatObj, finalTransferResult);
					if (!finalTransferred || LODGeneratorTasks::IsCancelRequested())
					{
						return false;
					}
				}
				CMaterialBakeBackend bakeBackend;
				baked = bakeBackend.Generate(pReferenceLod0, atlasResult.pStatObj, bakeSettings, bakeResult);
				return baked;
			}, -1, -1);
			if (LODGeneratorTasks::IsCancelRequested())
			{
				SetStatus(QString("Material bake cancelled at LOD%1.").arg(lod));
				return false;
			}
			// End of Code Modification - LOD Generator Background Tasks
			if (!unwrapped)
			{
				SetStatus(QString("LOD%1 UV generation failed: %2").arg(lod).arg(atlasResult.errorMessage.c_str()), true);
				return false;
			}

			// Code Modification - LOD Generator Final Normal Transfer: XAtlas creates the
			// definitive vertex splits and UV layout used by the exported CGF. Reapply LOD0
			// normals on that final mesh and rebuild its tangents before tangent-space
			// baking, ensuring preview, DDNA projection, and exported geometry agree.
			if (transferNormals) // Code Modification - LOD Generator Background Tasks: transfer already ran above.
			{
				if (!finalTransferred)
				{
					SetStatus(
						QString("LOD%1 final normal transfer failed: %2")
							.arg(lod)
							.arg(finalTransferResult.errorMessage.c_str()),
						true);
					return false;
				}
			}
			// End of Code Modification - LOD Generator Final Normal Transfer

			if (!baked) // Code Modification - LOD Generator Background Tasks: bake already ran above.
			{
				SetStatus(QString("LOD%1 material bake failed: %2").arg(lod).arg(bakeResult.errorMessage.c_str()), true);
				return false;
			}
			m_pPreview->SetGeneratedLod(lod, bakeResult.pStatObj);
			pGeneratedLod = bakeResult.pStatObj;
			pItem->setText(eLodColumn_Status, QString("Baked / %1 material(s)").arg(materialCount));
			m_pMaterialPathEdit->setText(QDir::toNativeSeparators(QString::fromUtf8(bakeResult.materialPath.c_str())));
		}

		IStatObj::SStatistics statistics;
		pGeneratedLod->GetStatistics(statistics);
		pItem->setText(eLodColumn_Triangles, QString::number(statistics.nIndices / 3));
		m_pProgressBar->setValue((row * 100) / plannedCount);
	}
	// End of Code Modification - LOD Generator Per-LOD Bake Plan

	const int restoredLod =
		previouslySelectedLod > 0 && m_pPreview->GetGeneratedLod(previouslySelectedLod)
			? previouslySelectedLod
			: 1;
	m_pPreview->SetSelectedLod(restoredLod);
	for (int row = 0; row < m_pLodTree->topLevelItemCount(); ++row)
	{
		QTreeWidgetItem* pItem = m_pLodTree->topLevelItem(row);
		if (pItem && pItem->data(eLodColumn_Name, eLodRole_Id).toInt() == restoredLod)
		{
			m_pLodTree->setCurrentItem(pItem);
			break;
		}
	}
	m_pProgressBar->setValue(100);
	RefreshSelectedLodInformation();
	SetStatus(QString("Material-baked %1 LOD(s) using the per-LOD plan.").arg(plannedCount));
	return true;
}

void CLODGeneratorWindow::OnGenerateAllRequested()
{
	// Code Modification - LOD Generator Background Tasks: The slot is a UI entry; the work lives in RunGenerateAll.
	if (!IsBusy())
	{
		RunGenerateAll();
	}
	// End of Code Modification - LOD Generator Background Tasks
}

// Code Modification - LOD Generator Background Tasks: Former OnGenerateAllRequested body as one cancellable
// job. Returns true when the chain was generated, baked when requested, and exported.
bool CLODGeneratorWindow::RunGenerateAll()
{
	SLODGeneratorJobScope job(this);
	// Code Modification - LOD Generator Unified Generation: One command owns the
	// complete dependency order so geometry can never be exported before a requested
	// UV/material bake has updated the generated CGFs.
	if (!m_hasGeneratedPreview)
	{
		RunPreviewChain();
	}
	if (!m_hasGeneratedPreview)
	{
		return false;
	}
	if (!BakeMaterialChain())
	{
		if (LODGeneratorTasks::IsCancelRequested())
		{
			// Some LODs may already hold baked materials while others do not; discard the mixed chain.
			InvalidateGeneratedGeometry("Generate All cancelled. No LOD CGF files were written; run Preview LOD Chain again.");
		}
		m_pProgressBar->setValue(0);
		return false;
	}
	if (LODGeneratorTasks::IsCancelRequested())
	{
		InvalidateGeneratedGeometry("Generate All cancelled before export. No LOD CGF files were written.");
		return false;
	}
	return ExportGeneratedLods();
	// End of Code Modification - LOD Generator Unified Generation
}
// End of Code Modification - LOD Generator Background Tasks

void CLODGeneratorWindow::OnExportRequested()
{
	// Code Modification - LOD Generator Background Tasks: The slot is a UI entry; the work lives in ExportGeneratedLods.
	if (!IsBusy())
	{
		ExportGeneratedLods();
	}
	// End of Code Modification - LOD Generator Background Tasks
}

// Code Modification - LOD Generator Background Tasks: Former OnExportRequested body returning its result.
bool CLODGeneratorWindow::ExportGeneratedLods()
{
	if (!m_sourceValid)
	{
		SetStatus("A valid source CGF is required before export.", true);
		return false;
	}

	const QString sourcePath = ResolveSourcePath();
	const QFileInfo sourceInfo(sourcePath);
	if (!sourceInfo.exists() || !sourceInfo.dir().exists())
	{
		SetStatus("The source CGF folder could not be resolved for export.", true);
		return false;
	}

	struct SExportEntry
	{
		int lod;
		IStatObj* pObject;
		QString destination;
		QString temporary;
	};
	QVector<SExportEntry> entries;
	QStringList existingOutputs;
	for (int lod = 1; lod < MAX_STATOBJ_LODS_NUM; ++lod)
	{
		IStatObj* pGenerated = m_pPreview->GetGeneratedLod(lod);
		if (!pGenerated)
		{
			continue;
		}

		const QString destination = sourceInfo.dir().absoluteFilePath(
			QString("%1_lod%2.cgf").arg(sourceInfo.completeBaseName()).arg(lod));
		const QString temporary = sourceInfo.dir().absoluteFilePath(
			QString(".%1_lod%2.lodgen_tmp.cgf").arg(sourceInfo.completeBaseName()).arg(lod));
		entries.push_back({ lod, pGenerated, destination, temporary });
		if (QFileInfo::exists(destination))
		{
			existingOutputs.push_back(QDir::toNativeSeparators(destination));
		}
	}

	if (entries.isEmpty())
	{
		SetStatus("Generate at least one preview LOD before exporting geometry files.", true);
		return false;
	}

	// Code Modification - LOD Generator Export Workflow: Generated companion LODs are expected to be
	// regenerated repeatedly, so avoid interrupting every export with a replacement confirmation.
	// Keep the policy explicit in code so it can be re-enabled later without adding a UI setting.
	constexpr bool kPromptBeforeReplacingExistingLods = false;
	if (kPromptBeforeReplacingExistingLods && !existingOutputs.isEmpty())
	{
		const QMessageBox::StandardButton answer = QMessageBox::warning(
			this,
			"Replace Existing LOD Files",
			QString("The following generated LOD file(s) already exist and will be replaced directly:\n\n%1")
				.arg(existingOutputs.join("\n")),
			QMessageBox::Yes | QMessageBox::Cancel,
			QMessageBox::Cancel);
		if (answer != QMessageBox::Yes)
		{
			SetStatus("Geometry export cancelled. No files were changed.");
			return false;
		}
	}
	// End of Code Modification - LOD Generator Export Workflow

	// Code Modification - LOD Generator Cancel: Export is the only step that replaces files; never start it after a cancel.
	if (LODGeneratorTasks::IsCancelRequested())
	{
		SetStatus("Export cancelled. Existing files were not changed.");
		return false;
	}
	// End of Code Modification - LOD Generator Cancel
	// Code Modification - LOD Generator Export Safety: Stage every CGF before replacing outputs so generation failure cannot leave a partial chain.
	for (const SExportEntry& entry : entries)
	{
		QFile::remove(entry.temporary);
		if (!entry.pObject->SaveToCGF(entry.temporary.toUtf8().constData()))
		{
			for (const SExportEntry& cleanupEntry : entries)
			{
				QFile::remove(cleanupEntry.temporary);
			}
			SetStatus(QString("Failed to stage LOD%1 for export. Existing files were not changed.").arg(entry.lod), true);
			return false;
		}
	}

	for (const SExportEntry& entry : entries)
	{
		if (QFileInfo::exists(entry.destination) && !QFile::remove(entry.destination))
		{
			SetStatus(QString("Could not replace the existing LOD%1 file because it is locked or read-only.").arg(entry.lod), true);
			return false;
		}

		if (!QFile::rename(entry.temporary, entry.destination))
		{
			SetStatus(QString("Could not install the staged LOD%1 file. The generated temporary CGF was preserved.").arg(entry.lod), true);
			return false;
		}
	}
	// End of Code Modification - LOD Generator Export Safety

	// Code Modification - LOD Generator Runtime Refresh: The base CGF owns every
	// *_lodN.cgf object in the runtime cache. Refreshing only the replaced companion
	// leaves Brushes and direct LOD inspection pointing at the previous material, so
	// rebuild the owning chain and synchronize it with the material saved in each CGF.
	IStatObj* pSourceObject = m_pPreview->GetSourceObject();
	if (pSourceObject)
	{
		pSourceObject->Refresh(FRO_GEOMETRY | FRO_FORCERELOAD);
		for (const SExportEntry& entry : entries)
		{
			IStatObj* pRuntimeLod = pSourceObject->GetLodObject(entry.lod, false);
			IMaterial* pExportedMaterial = entry.pObject->GetMaterial();
			if (pRuntimeLod && pExportedMaterial)
			{
				pRuntimeLod->SetMaterial(pExportedMaterial);
			}
		}
	}
	// End of Code Modification - LOD Generator Runtime Refresh

	SetStatus(QString("Exported %1 geometry LOD file(s) beside the source CGF. LOD0 was not modified.").arg(entries.size()));
	return true;
}
// End of Code Modification - LOD Generator Background Tasks

void CLODGeneratorWindow::SetStatus(const QString& text, bool isError)
{
	// Code Modification - LOD Generator Scripting: Keep the last message for batch reports and lodgen.status().
	m_lastStatus = text;
	m_lastStatusIsError = isError;
	// End of Code Modification - LOD Generator Scripting
	// Code Modification - LOD Generator Initialization Safety: Settings tabs emit
	// their initial state while the window is still being assembled, before the task
	// panel creates its status label. Ignore those early presentation-only updates.
	if (!m_pStatusLabel)
	{
		return;
	}
	// End of Code Modification - LOD Generator Initialization Safety

	m_pStatusLabel->setText(text);
	m_pStatusLabel->setStyleSheet(isError ? "color: #e06c75;" : "");
}

QString CLODGeneratorWindow::GetSelectedObjectGeometryPath() const
{
	CBaseObject* pSelectedObject = GetIEditor()->GetSelectedObject();
	if (!pSelectedObject)
	{
		return QString();
	}

	IStatObj* pStatObj = pSelectedObject->GetIStatObj();
	if (!pStatObj || !pStatObj->GetFilePath() || !pStatObj->GetFilePath()[0])
	{
		return QString();
	}

	return QString::fromUtf8(pStatObj->GetFilePath());
}

QString CLODGeneratorWindow::ResolveSourcePath() const
{
	// Code Modification - LOD Generator Source Safety: Output paths must follow the
	// source that actually loaded into memory, never mutable or stale presentation text.
	return m_sourceValid ? m_loadedSourcePath : QString();
	// End of Code Modification - LOD Generator Source Safety
}
// Code Modification - LOD Generator Background Tasks: Job lifetime, UI locking, progress and cancel.
void CLODGeneratorWindow::BeginJob()
{
	if (m_jobDepth++ > 0)
	{
		return;
	}
	LODGeneratorTasks::ResetCancel();
	m_stepProgressStart = 0;
	m_stepProgressEnd = 100;
	SetInteractionLocked(true);
	m_pCancelButton->setEnabled(true);
	m_pProgressTimer->start();
}

void CLODGeneratorWindow::EndJob()
{
	if (--m_jobDepth > 0)
	{
		return;
	}
	m_pProgressTimer->stop();
	LODGeneratorTasks::SetStepProgress(-1.0f);
	m_pCancelButton->setEnabled(false);
	SetInteractionLocked(false);
	UpdateBatchButtons();
}

void CLODGeneratorWindow::SetInteractionLocked(bool locked)
{
	// Everything that could start, edit or discard work is disabled while a job runs. Qt restores each
	// child's own enabled state on unlock, so per-row locks (Reuse rows, Voxel bake lock) survive. The
	// preview stays live for inspection and the Batch tab stays visible for Pause and Cancel.
	for (QWidget* pWidget : { m_pSourceBar, m_pLodChainPanel, m_pActionBar })
	{
		if (pWidget)
		{
			pWidget->setEnabled(!locked);
		}
	}
	for (int tab = 0; m_pSettingsTabs && tab < m_pSettingsTabs->count(); ++tab)
	{
		if (m_pSettingsTabs->tabText(tab) != "Batch")
		{
			m_pSettingsTabs->widget(tab)->setEnabled(!locked);
		}
	}
	UpdateBatchButtons();
}

bool CLODGeneratorWindow::RunHeavyStep(const std::function<bool()>& step, int progressStart, int progressEnd)
{
	if (progressStart >= 0 && progressEnd >= progressStart)
	{
		m_stepProgressStart = progressStart;
		m_stepProgressEnd = progressEnd;
	}
	m_pProgressBar->setValue(m_stepProgressStart);
	LODGeneratorTasks::SetStepProgress(-1.0f);
	bool succeeded = false;
	const bool completed = LODGeneratorTasks::RunInBackground([&]()
	{
		succeeded = step();
	});
	LODGeneratorTasks::SetStepProgress(-1.0f);
	if (!completed)
	{
		SetStatus("An unexpected error stopped the LOD Generator task.", true);
		return false;
	}
	if (succeeded)
	{
		m_pProgressBar->setValue(m_stepProgressEnd);
	}
	return succeeded;
}

void CLODGeneratorWindow::OnProgressTimer()
{
	const float fraction = LODGeneratorTasks::GetStepProgress();
	if (fraction >= 0.0f)
	{
		m_pProgressBar->setValue(m_stepProgressStart
			+ static_cast<int>((m_stepProgressEnd - m_stepProgressStart) * fraction + 0.5f));
	}
}

void CLODGeneratorWindow::OnCancelRequested()
{
	if (!IsBusy())
	{
		return;
	}
	LODGeneratorTasks::RequestCancel();
	m_pCancelButton->setEnabled(false);
	m_pBatchCancelButton->setEnabled(false);
	SetStatus("Cancelling at the next safe point...");
}

void CLODGeneratorWindow::RequestCancel()
{
	OnCancelRequested();
}
// End of Code Modification - LOD Generator Background Tasks

// Code Modification - LOD Generator Presets: Settings snapshots shared by presets, Batch and scripting.
QVariantMap CLODGeneratorWindow::CaptureSettings() const
{
	QVariantMap settings;
	settings["preset"] = m_pPresetCombo->currentText();
	settings["geometryMethod"] = m_pGeometryMethodCombo->currentIndex();
	settings["lodCount"] = m_pLodCountSpin->value();
	settings["maximumError"] = m_pMaximumErrorSpin->value();
	settings["normalWeight"] = m_pNormalWeightSpin->value();
	settings["uvWeight"] = m_pUvWeightSpin->value();
	settings["protectBorders"] = m_pProtectBordersCheck->isChecked();
	settings["permissive"] = m_pPermissiveCheck->isChecked();
	settings["regularize"] = m_pRegularizeCheck->isChecked();
	settings["pruneComponents"] = m_pPruneComponentsCheck->isChecked();
	settings["transferNormals"] = m_pTransferLod0NormalsCheck->isChecked();
	settings["processingMode"] = m_pProcessingModeCombo->currentIndex();
	settings["atlasPadding"] = m_pAtlasPaddingSpin->value();
	settings["voxelResolution"] = m_pVoxelResolutionSpin->value();
	settings["voxelSurface"] = m_pVoxelSurfaceModeCombo->currentIndex();
	settings["voxelMerge"] = m_pVoxelMergeDistanceSpin->value();
	settings["voxelShell"] = m_pVoxelShellThicknessSpin->value();
	settings["voxelSmoothing"] = m_pVoxelSmoothingSpin->value();
	// Code Modification - LOD Generator Billboard LOD: Last-LOD representation travels with presets and batch entries.
	settings["lastLodMode"] = m_pLastLodModeCombo->currentIndex();
	settings["billboardPlanes"] = m_pBillboardPlaneSpin->value();
	settings["billboardFidelity"] = m_pBillboardFidelitySpin->value();
	settings["billboardCrossPlanes"] = m_pBillboardCrossSpin->value();
	settings["billboardResolution"] = m_pBillboardResolutionCombo->currentText().toInt();
	settings["impostorCoverage"] = m_pImpostorCoverageCombo->currentIndex();
	settings["billboardBands"] = m_pBillboardBandsCombo->currentText().toInt();
	settings["impostorColumns"] = m_pImpostorColumnsSpin->value();
	settings["impostorRows"] = m_pImpostorRowsSpin->value();
	// End of Code Modification - LOD Generator Billboard LOD
	return settings;
}

void CLODGeneratorWindow::ApplySettings(const QVariantMap& settings)
{
	if (settings.isEmpty())
	{
		return;
	}
	m_applyingSettings = true;
	{
		// Individual change signals would invalidate and rebuild the chain once per field; block them and
		// refresh once below. The voxel spin stays unblocked so its paired slider follows the value.
		const QSignalBlocker presetBlocker(m_pPresetCombo);
		const QSignalBlocker methodBlocker(m_pGeometryMethodCombo);
		const QSignalBlocker lodCountBlocker(m_pLodCountSpin);
		const QSignalBlocker errorBlocker(m_pMaximumErrorSpin);
		const QSignalBlocker normalBlocker(m_pNormalWeightSpin);
		const QSignalBlocker uvBlocker(m_pUvWeightSpin);
		const QSignalBlocker bordersBlocker(m_pProtectBordersCheck);
		const QSignalBlocker permissiveBlocker(m_pPermissiveCheck);
		const QSignalBlocker regularizeBlocker(m_pRegularizeCheck);
		const QSignalBlocker pruneBlocker(m_pPruneComponentsCheck);
		const QSignalBlocker transferBlocker(m_pTransferLod0NormalsCheck);
		const QSignalBlocker processingBlocker(m_pProcessingModeCombo);
		const QSignalBlocker surfaceBlocker(m_pVoxelSurfaceModeCombo);
		if (settings.contains("preset"))
		{
			const int presetIndex = m_pPresetCombo->findText(settings["preset"].toString());
			if (presetIndex >= 0)
			{
				m_pPresetCombo->setCurrentIndex(presetIndex);
			}
		}
		m_pGeometryMethodCombo->setCurrentIndex(settings.value("geometryMethod", m_pGeometryMethodCombo->currentIndex()).toInt());
		m_pLodCountSpin->setValue(settings.value("lodCount", m_pLodCountSpin->value()).toInt());
		m_pMaximumErrorSpin->setValue(settings.value("maximumError", m_pMaximumErrorSpin->value()).toDouble());
		m_pNormalWeightSpin->setValue(settings.value("normalWeight", m_pNormalWeightSpin->value()).toDouble());
		m_pUvWeightSpin->setValue(settings.value("uvWeight", m_pUvWeightSpin->value()).toDouble());
		m_pProtectBordersCheck->setChecked(settings.value("protectBorders", m_pProtectBordersCheck->isChecked()).toBool());
		m_pPermissiveCheck->setChecked(settings.value("permissive", m_pPermissiveCheck->isChecked()).toBool());
		m_pRegularizeCheck->setChecked(settings.value("regularize", m_pRegularizeCheck->isChecked()).toBool());
		m_pPruneComponentsCheck->setChecked(settings.value("pruneComponents", m_pPruneComponentsCheck->isChecked()).toBool());
		m_pTransferLod0NormalsCheck->setChecked(settings.value("transferNormals", m_pTransferLod0NormalsCheck->isChecked()).toBool());
		m_pProcessingModeCombo->setCurrentIndex(settings.value("processingMode", m_pProcessingModeCombo->currentIndex()).toInt());
		m_pAtlasPaddingSpin->setValue(settings.value("atlasPadding", m_pAtlasPaddingSpin->value()).toInt());
		m_pVoxelResolutionSpin->setValue(settings.value("voxelResolution", m_pVoxelResolutionSpin->value()).toInt());
		m_pVoxelSurfaceModeCombo->setCurrentIndex(settings.value("voxelSurface", m_pVoxelSurfaceModeCombo->currentIndex()).toInt());
		m_pVoxelMergeDistanceSpin->setValue(settings.value("voxelMerge", m_pVoxelMergeDistanceSpin->value()).toInt());
		m_pVoxelShellThicknessSpin->setValue(settings.value("voxelShell", m_pVoxelShellThicknessSpin->value()).toInt());
		m_pVoxelSmoothingSpin->setValue(settings.value("voxelSmoothing", m_pVoxelSmoothingSpin->value()).toInt());
		// Code Modification - LOD Generator Billboard LOD: Restore the last-LOD representation.
		const QSignalBlocker lastLodBlocker(m_pLastLodModeCombo);
		const QSignalBlocker planeBlocker(m_pBillboardPlaneSpin);
		const QSignalBlocker fidelityBlocker(m_pBillboardFidelitySpin);
		const QSignalBlocker crossBlocker(m_pBillboardCrossSpin);
		m_pLastLodModeCombo->setCurrentIndex(settings.value("lastLodMode", m_pLastLodModeCombo->currentIndex()).toInt());
		m_pBillboardPlaneSpin->setValue(settings.value("billboardPlanes", m_pBillboardPlaneSpin->value()).toInt());
		m_pBillboardFidelitySpin->setValue(settings.value("billboardFidelity", m_pBillboardFidelitySpin->value()).toDouble());
		m_pBillboardCrossSpin->setValue(settings.value("billboardCrossPlanes", m_pBillboardCrossSpin->value()).toInt());
		const QSignalBlocker resolutionBlocker(m_pBillboardResolutionCombo);
		const int atlasIndex = m_pBillboardResolutionCombo->findText(QString::number(settings.value("billboardResolution", 1024).toInt()));
		m_pBillboardResolutionCombo->setCurrentIndex(atlasIndex >= 0 ? atlasIndex : 1);
		const QSignalBlocker bandsBlocker(m_pBillboardBandsCombo);
		const int bandsIndex = m_pBillboardBandsCombo->findText(QString::number(settings.value("billboardBands", 1).toInt()));
		m_pBillboardBandsCombo->setCurrentIndex(bandsIndex >= 0 ? bandsIndex : 0);
		const QSignalBlocker coverageBlocker(m_pImpostorCoverageCombo);
		const QSignalBlocker columnsBlocker(m_pImpostorColumnsSpin);
		const QSignalBlocker rowsBlocker(m_pImpostorRowsSpin);
		m_pImpostorCoverageCombo->setCurrentIndex(clamp_tpl(settings.value("impostorCoverage", 0).toInt(), 0, 2));
		m_pImpostorColumnsSpin->setValue(settings.value("impostorColumns", m_pImpostorColumnsSpin->value()).toInt());
		m_pImpostorRowsSpin->setValue(settings.value("impostorRows", m_pImpostorRowsSpin->value()).toInt());
		RefreshLastLodControls();
		// End of Code Modification - LOD Generator Billboard LOD
	}
	// Same visibility, processing-mode lock and chain rebuild the individual handlers would apply.
	OnGeometryMethodChanged(m_pGeometryMethodCombo->currentIndex());
	OnProcessingModeChanged(m_pProcessingModeCombo->currentIndex());
	if (m_sourceValid)
	{
		RefreshLodChain();
	}
	InvalidateGeneratedGeometry("Generation settings changed. Generate the chain again before exporting.");
	m_applyingSettings = false;
}

bool CLODGeneratorWindow::ApplyPreset(const QString& presetName)
{
	const int presetIndex = m_pPresetCombo->findText(presetName, Qt::MatchFixedString);
	if (presetIndex < 0)
	{
		return false;
	}
	const QString canonicalName = m_pPresetCombo->itemText(presetIndex);
	QVariantMap settings = CaptureSettings();
	settings["preset"] = canonicalName;
	for (const SPresetValues& preset : kPresets)
	{
		if (canonicalName != preset.name)
		{
			continue;
		}
		settings["geometryMethod"] = preset.geometryMethod;
		settings["lodCount"] = preset.lodCount;
		settings["maximumError"] = preset.maximumError;
		settings["normalWeight"] = preset.normalWeight;
		settings["uvWeight"] = preset.uvWeight;
		settings["protectBorders"] = preset.protectBorders;
		settings["permissive"] = preset.permissive;
		settings["regularize"] = preset.regularize;
		settings["pruneComponents"] = preset.pruneComponents;
		settings["processingMode"] = preset.processingMode;
	}
	// Custom has no entry: it only records that the current values are hand-tuned.
	ApplySettings(settings);
	SetStatus(QString("Preset \"%1\" applied.").arg(canonicalName));
	return true;
}

void CLODGeneratorWindow::OnPresetChanged(int index)
{
	if (m_applyingSettings || IsBusy() || index < 0)
	{
		return;
	}
	ApplyPreset(m_pPresetCombo->itemText(index));
}

bool CLODGeneratorWindow::SetSetting(const QString& key, const QString& value, QString& error)
{
	static const QMap<QString, QString> keyMap =
	{
		{ "method", "geometryMethod" }, { "lod_count", "lodCount" }, { "max_error", "maximumError" },
		{ "normal_weight", "normalWeight" }, { "uv_weight", "uvWeight" }, { "protect_borders", "protectBorders" },
		{ "permissive", "permissive" }, { "regularize", "regularize" }, { "prune_components", "pruneComponents" },
		{ "transfer_normals", "transferNormals" }, { "processing", "processingMode" }, { "atlas_padding", "atlasPadding" },
		{ "voxel_resolution", "voxelResolution" }, { "voxel_surface", "voxelSurface" }, { "voxel_merge", "voxelMerge" },
		{ "voxel_shell", "voxelShell" }, { "voxel_smoothing", "voxelSmoothing" },
		// Code Modification - LOD Generator Billboard LOD: Script access to the last-LOD representation.
		{ "last_lod_mode", "lastLodMode" }, { "billboard_planes", "billboardPlanes" },
		{ "billboard_fidelity", "billboardFidelity" }, { "billboard_cross", "billboardCrossPlanes" },
		{ "billboard_resolution", "billboardResolution" }, { "impostor_coverage", "impostorCoverage" },
		{ "impostor_columns", "impostorColumns" }, { "impostor_rows", "impostorRows" }, { "billboard_bands", "billboardBands" }
		// End of Code Modification - LOD Generator Billboard LOD
	};
	const QString normalizedKey = key.trimmed().toLower();
	if (!keyMap.contains(normalizedKey))
	{
		error = QString("Unknown setting '%1'. Valid: %2").arg(key, QStringList(keyMap.keys()).join(", "));
		return false;
	}
	const QString internalKey = keyMap[normalizedKey];
	const QString text = value.trimmed().toLower();
	QVariant parsed;
	if (internalKey == "geometryMethod")
	{
		parsed = text == "voxel" || text == "1" ? eGeometryMethod_VoxelRemesh : eGeometryMethod_AttributeAware;
	}
	// Code Modification - LOD Generator Billboard LOD: Accept names or indices for the last-LOD representation.
	else if (internalKey == "lastLodMode")
	{
		parsed = text == "cloud" || text == "1" ? 1 : (text == "planes" || text == "plane" || text == "2" ? 2
			: (text == "impostor" || text == "3" ? 3 : 0));
	}
	else if (internalKey == "impostorCoverage")
	{
		parsed = text == "hemisphere" || text == "1" ? 1 : (text == "sphere" || text == "2" ? 2 : 0);
	}
	// End of Code Modification - LOD Generator Billboard LOD
	else if (internalKey == "processingMode")
	{
		parsed = text == "decimation" || text == "0" ? 0 : 1;
	}
	else if (internalKey == "voxelSurface")
	{
		parsed = text == "solid" || text == "1" ? 1 : (text == "shell" || text == "2" ? 2 : 0);
	}
	else if (internalKey == "protectBorders" || internalKey == "permissive" || internalKey == "regularize"
		|| internalKey == "pruneComponents" || internalKey == "transferNormals")
	{
		parsed = text == "1" || text == "true" || text == "on" || text == "yes";
	}
	else
	{
		bool ok = false;
		const double number = text.toDouble(&ok);
		if (!ok)
		{
			error = QString("Setting '%1' expects a number.").arg(key);
			return false;
		}
		parsed = number;
	}
	QVariantMap settings = CaptureSettings();
	settings[internalKey] = parsed;
	settings["preset"] = "Custom";
	ApplySettings(settings);
	SetStatus(QString("Setting %1 = %2 applied.").arg(normalizedKey, value));
	return true;
}

bool CLODGeneratorWindow::SetLodSetting(int lod, const QString& key, const QString& value, QString& error)
{
	QTreeWidgetItem* pItem = lod > 0 && m_pLodTree ? m_pLodTree->topLevelItem(lod) : nullptr;
	if (!pItem || pItem->data(eLodColumn_Name, eLodRole_Id).toInt() != lod)
	{
		error = QString("LOD%1 is not in the planned chain.").arg(lod);
		return false;
	}
	const QString normalizedKey = key.trimmed().toLower();
	bool ok = false;
	const double number = value.trimmed().toDouble(&ok);
	if (!ok)
	{
		error = QString("LOD setting '%1' expects a number.").arg(key);
		return false;
	}
	// The row editors are driven exactly as an artist would edit them, so their handlers keep the
	// dependent rows and an existing preview consistent.
	m_applyingSettings = true;
	bool applied = true;
	if (normalizedKey == "ratio")
	{
		QDoubleSpinBox* pSpin = qobject_cast<QDoubleSpinBox*>(m_pLodTree->itemWidget(pItem, eLodColumn_Target));
		applied = pSpin != nullptr;
		if (pSpin)
		{
			pSpin->setValue(number);
			Q_EMIT pSpin->editingFinished();
		}
	}
	else if (normalizedKey == "materials" || normalizedKey == "resolution" || normalizedKey == "texture_source")
	{
		const int column = normalizedKey == "materials" ? eLodColumn_Materials
			: (normalizedKey == "resolution" ? eLodColumn_Resolution : eLodColumn_TextureSource);
		QComboBox* pCombo = qobject_cast<QComboBox*>(m_pLodTree->itemWidget(pItem, column));
		int index = -1;
		if (pCombo)
		{
			// 0 selects the automatic entry (Bake LOD0 for texture_source); other values match an entry's data.
			const int requested = static_cast<int>(number);
			index = requested <= 0 ? 0 : -1;
			for (int candidate = 1; index < 0 && candidate < pCombo->count(); ++candidate)
			{
				if (pCombo->itemData(candidate).toInt() == requested)
				{
					index = candidate;
				}
			}
		}
		applied = index >= 0;
		if (applied)
		{
			pCombo->setCurrentIndex(index);
		}
	}
	else
	{
		error = QString("Unknown LOD setting '%1'. Valid: ratio, materials, resolution, texture_source").arg(key);
		m_applyingSettings = false;
		return false;
	}
	m_applyingSettings = false;
	if (!applied)
	{
		error = QString("Value %1 is not available for LOD%2 %3.").arg(value).arg(lod).arg(normalizedKey);
	}
	return applied;
}
// End of Code Modification - LOD Generator Presets

// Code Modification - LOD Generator Scripting: Source, selection, capture and status entry points.
bool CLODGeneratorWindow::LoadSourceFile(const QString& sourcePath)
{
	LoadSource(sourcePath);
	return m_sourceValid;
}

bool CLODGeneratorWindow::LoadSelectedObject()
{
	const QString sourcePath = GetSelectedObjectGeometryPath();
	if (sourcePath.isEmpty())
	{
		SetStatus("The selected Sandbox object does not expose a static CGF.", true);
		return false;
	}
	return LoadSourceFile(sourcePath);
}

bool CLODGeneratorWindow::SelectLod(int lod)
{
	for (int row = 0; m_pLodTree && row < m_pLodTree->topLevelItemCount(); ++row)
	{
		QTreeWidgetItem* pItem = m_pLodTree->topLevelItem(row);
		if (pItem->data(eLodColumn_Name, eLodRole_Id).toInt() == lod)
		{
			m_pLodTree->setCurrentItem(pItem);
			// setCurrentItem is silent when the row is already current.
			m_pPreview->SetSelectedLod(lod);
			RefreshLodRowAppearance();
			RefreshSelectedLodInformation();
			return true;
		}
	}
	return false;
}

// Code Modification - LOD Generator Billboard LOD: Last-LOD plane generation and bake.
bool CLODGeneratorWindow::LastLodUsesBillboard() const
{
	return m_pLastLodModeCombo && m_pLastLodModeCombo->currentIndex() != 0;
}

// Hidden rather than disabled: a parameter that does not apply to the selected representation has no meaning.
void CLODGeneratorWindow::RefreshLastLodControls()
{
	const int mode = m_pLastLodModeCombo->currentIndex();
	QFormLayout* pForm = qobject_cast<QFormLayout*>(m_pBillboardPlaneSpin->parentWidget()->layout());
	const std::pair<QWidget*, bool> fields[] =
	{
		{ m_pBillboardPlaneSpin, mode == 1 }, { m_pBillboardFidelitySpin, mode == 1 }, { m_pBillboardCrossSpin, mode == 2 },
		{ m_pBillboardResolutionCombo, mode != 0 }, { m_pBillboardBandsCombo, mode != 0 },
		{ m_pImpostorCoverageCombo, mode == 3 }, { m_pImpostorColumnsSpin, mode == 3 },
		{ m_pImpostorRowsSpin, mode == 3 && m_pImpostorCoverageCombo->currentIndex() == 0 }, { m_pImpostorCostLabel, mode == 3 }
	};
	for (const auto& field : fields)
	{
		field.first->setVisible(field.second);
		if (QWidget* pLabel = pForm ? pForm->labelForField(field.first) : nullptr)
		{
			pLabel->setVisible(field.second);
		}
	}
	if (mode != 0 && m_pProcessingModeCombo->currentIndex() != 1)
	{
		m_pProcessingModeCombo->setCurrentIndex(1);
	}
	UpdateImpostorCost();
}

// Live cost of the impostor atlas, so the view count and size can be chosen before baking.
void CLODGeneratorWindow::UpdateImpostorCost()
{
	if (!m_pImpostorCostLabel)
	{
		return;
	}
	const bool horizontal = m_pImpostorCoverageCombo->currentIndex() == 0;
	const int columns = m_pImpostorColumnsSpin->value();
	const int rows = horizontal ? m_pImpostorRowsSpin->value() : columns;
	const int atlas = m_pBillboardResolutionCombo->currentText().toInt();
	// BC3 albedo+alpha (1 B/px), BC5 normal (1 B/px), BC1 spec (0.5 B/px), plus a third for the mip chain.
	const double megabytes = static_cast<double>(atlas) * atlas * 2.5 * 4.0 / 3.0 / (1024.0 * 1024.0);
	m_pImpostorCostLabel->setText(QString("%1 views, %2 x %3 px each, about %4 MB of GPU memory. 2 triangles at runtime.")
		.arg(columns * rows).arg(atlas / columns).arg(atlas / rows).arg(megabytes, 0, 'f', 1));
}

bool CLODGeneratorWindow::IsLastLodRow(int row) const
{
	return m_pLodTree && row > 0 && row == m_pLodTree->topLevelItemCount() - 1;
}

bool CLODGeneratorWindow::GenerateBillboardLod(QTreeWidgetItem* pItem, int lod, bool bake)
{
	IStatObj* pLod0 = m_pPreview->GetSourceObject();
	if (!pItem || !pLod0)
	{
		return false;
	}
	SBillboardSettings settings;
	const int lastLodMode = m_pLastLodModeCombo->currentIndex();
	settings.mode = lastLodMode == 3 ? EBillboardMode::Impostor : (lastLodMode == 2 ? EBillboardMode::Planes : EBillboardMode::Cloud);
	settings.impostorCoverage = static_cast<EImpostorCoverage>(m_pImpostorCoverageCombo->currentIndex());
	settings.impostorColumns = m_pImpostorColumnsSpin->value();
	settings.impostorRows = m_pImpostorRowsSpin->value();
	settings.bands = m_pBillboardBandsCombo->currentText().toInt();
	settings.planeCount = m_pBillboardPlaneSpin->value();
	settings.fidelity = static_cast<float>(m_pBillboardFidelitySpin->value());
	settings.crossPlanes = m_pBillboardCrossSpin->value();
	// The plane atlas has its own size: the per-row resolution is sized for a mesh unwrap, which needs far fewer texels.
	settings.resolution = m_pBillboardResolutionCombo->currentText().toInt();
	settings.padding = m_pAtlasPaddingSpin->value();

	SMaterialBakeSettings bakeSettings;
	SMaterialBakeResult bakeResult;
	if (bake)
	{
		const QFileInfo sourceInfo(ResolveSourcePath());
		bakeSettings.lod = lod;
		bakeSettings.resolution = settings.resolution;
		bakeSettings.padding = settings.padding;
		bakeSettings.materialCount = 1;
		bakeSettings.sourceBaseName = sourceInfo.completeBaseName().toUtf8().constData();
		bakeSettings.sourceDirectory = sourceInfo.absolutePath().toUtf8().constData();
		bakeSettings.textureOutputDirectory = QDir::toNativeSeparators(
			QDir(sourceInfo.absolutePath()).filePath("textures_lod")).toUtf8().constData();
		SetStatus(QString("Fitting and baking billboard planes for LOD%1 at %2x%2...").arg(lod).arg(settings.resolution));
	}

	CBillboardBackend backend;
	SBillboardResult result;
	bool generated = false;
	bool baked = !bake;
	RunHeavyStep([&]()
	{
		generated = backend.Generate(pLod0, settings, result);
		if (!generated || !bake || LODGeneratorTasks::IsCancelRequested())
		{
			return generated;
		}
		bakeSettings.projectionDistance = result.projectionDistance;
		bakeSettings.extraStringGenMask = result.extraStringGenMask;
		bakeSettings.publicParams = result.publicParams;
		CMaterialBakeBackend bakeBackend;
		// An impostor bakes onto its per-view proxy quads; the runtime quad then takes the same material.
		baked = bakeBackend.Generate(pLod0, result.pBakeProxy ? result.pBakeProxy : result.pStatObj, bakeSettings, bakeResult);
		if (baked && result.pBakeProxy)
		{
			LODGeneratorTasks::RunOnMainThread([&]()
			{
				result.pStatObj->SetMaterial(bakeResult.pStatObj->GetMaterial());
				bakeResult.pStatObj = result.pStatObj;
			});
		}
		return baked;
	}, -1, -1);
	if (LODGeneratorTasks::IsCancelRequested())
	{
		SetStatus(QString("Billboard LOD%1 cancelled.").arg(lod));
		return false;
	}
	if (!generated || !baked)
	{
		pItem->setText(eLodColumn_Status, "Failed");
		SetStatus(QString("Billboard LOD%1 failed: %2").arg(lod)
			.arg(QString::fromUtf8((!generated ? result.errorMessage : bakeResult.errorMessage).c_str())), true);
		return false;
	}
	// Before the bake an impostor has no frames to show, so the preview shows the view quads instead.
	IStatObj* pObject = bake ? bakeResult.pStatObj.get() : (result.pBakeProxy ? result.pBakeProxy.get() : result.pStatObj.get());
	m_pPreview->SetGeneratedLod(lod, pObject);
	const bool impostor = result.pBakeProxy != nullptr;
	// Bands split a plane into several quads, so count what the mesh really holds.
	IIndexedMesh* pIndexedMesh = pObject ? pObject->GetIndexedMesh() : nullptr;
	const int triangles = pIndexedMesh ? pIndexedMesh->GetIndexCount() / 3 : (impostor ? 2 : result.planeCount * 2);
	pItem->setText(eLodColumn_Triangles, QString::number(triangles));
	const QString kind = impostor ? QString("Impostor / %1 views").arg(result.planeCount) : QString("Billboard / %1 planes").arg(result.planeCount);
	pItem->setText(eLodColumn_Status, bake ? kind + " baked" : kind + " (textures baked by Generate All)");
	if (bake)
	{
		m_pMaterialPathEdit->setText(QDir::toNativeSeparators(QString::fromUtf8(bakeResult.materialPath.c_str())));
	}
	return true;
}
// End of Code Modification - LOD Generator Billboard LOD

// Code Modification - LOD Generator Preview Lighting: Scripted toggle that keeps the toolbar button in sync.
void CLODGeneratorWindow::SetPreviewStudioLighting(bool enable)
{
	if (m_pStudioLightingButton)
	{
		m_pStudioLightingButton->setChecked(enable);
	}
	m_pPreview->SetStudioLighting(enable);
}
// End of Code Modification - LOD Generator Preview Lighting

bool CLODGeneratorWindow::CaptureLod(int lod, const QString& imagePath, int width, int height)
{
	if (!m_sourceValid || !SelectLod(lod) || !m_pPreview->GetDisplayedObject())
	{
		SetStatus(QString("LOD%1 has nothing to capture.").arg(lod), true);
		return false;
	}
	QDir().mkpath(QFileInfo(imagePath).absolutePath());
	const QImage image = m_pPreview->CaptureImage(width, height);
	if (image.isNull() || !image.save(imagePath))
	{
		SetStatus(QString("LOD%1 capture could not be written to %2.").arg(lod).arg(imagePath), true);
		return false;
	}
	SetStatus(QString("LOD%1 captured to %2.").arg(lod).arg(QDir::toNativeSeparators(imagePath)));
	return true;
}

QString CLODGeneratorWindow::DescribeGeneratedLods() const
{
	QStringList parts;
	for (int row = 1; m_pLodTree && row < m_pLodTree->topLevelItemCount(); ++row)
	{
		const QTreeWidgetItem* pItem = m_pLodTree->topLevelItem(row);
		parts << QString("%1:%2").arg(pItem->text(eLodColumn_Name), pItem->text(eLodColumn_Triangles));
	}
	return parts.join(' ');
}

QString CLODGeneratorWindow::GetStatusJson() const
{
	QJsonObject status;
	status["busy"] = IsBusy();
	status["cancelRequested"] = LODGeneratorTasks::IsCancelRequested();
	status["progress"] = m_pProgressBar ? m_pProgressBar->value() : 0;
	status["message"] = m_lastStatus;
	status["error"] = m_lastStatusIsError;
	status["source"] = m_sourceValid ? QDir::toNativeSeparators(m_loadedSourcePath) : QString();
	status["preset"] = m_pPresetCombo ? m_pPresetCombo->currentText() : QString();
	status["previewGenerated"] = m_hasGeneratedPreview;
	status["selectedLod"] = GetSelectedLod();
	// Code Modification - LOD Generator Python Commands: Report which sub-materials LOD0 really draws, so scripts
	// can compare the source material layout with the consolidated LOD materials.
	if (IStatObj* pSource = m_sourceValid && m_pPreview ? m_pPreview->GetSourceObject() : nullptr)
	{
		IMaterial* pMaterial = pSource->GetMaterial();
		status["sourceMaterial"] = pMaterial ? QString::fromUtf8(pMaterial->GetName()) : QString();
		std::set<int> usedIds;
		auto collect = [&usedIds](IStatObj* pObject)
		{
			IIndexedMesh* pIndexedMesh = pObject ? pObject->GetIndexedMesh(true) : nullptr;
			if (CMesh* pMesh = pIndexedMesh ? pIndexedMesh->GetMesh() : nullptr)
			{
				for (const SMeshSubset& subset : pMesh->m_subsets)
				{
					usedIds.insert(subset.nMatID);
				}
			}
		};
		collect(pSource);
		for (int subObject = 0; subObject < pSource->GetSubObjectCount(); ++subObject)
		{
			IStatObj::SSubObject* pSubObject = pSource->GetSubObject(subObject);
			if (pSubObject && !pSubObject->bHidden && pSubObject->nType == STATIC_SUB_OBJECT_MESH)
			{
				collect(pSubObject->pStatObj);
			}
		}
		QJsonArray subMaterials;
		for (int id : usedIds)
		{
			IMaterial* pSub = pMaterial && id < pMaterial->GetSubMtlCount() ? pMaterial->GetSubMtl(id) : nullptr;
			subMaterials.append(QString("%1:%2").arg(id).arg(pSub ? QString::fromUtf8(pSub->GetName()) : QString("?")));
		}
		status["sourceSubMaterials"] = subMaterials;
	}
	// End of Code Modification - LOD Generator Python Commands
	QJsonArray lods;
	for (int row = 0; m_pLodTree && row < m_pLodTree->topLevelItemCount(); ++row)
	{
		const QTreeWidgetItem* pItem = m_pLodTree->topLevelItem(row);
		QJsonObject lod;
		lod["lod"] = pItem->data(eLodColumn_Name, eLodRole_Id).toInt();
		lod["triangles"] = pItem->text(eLodColumn_Triangles);
		lod["targetRatio"] = pItem->data(eLodColumn_Name, eLodRole_TargetRatio).toDouble();
		lod["materials"] = pItem->data(eLodColumn_Name, eLodRole_MaterialCount).toInt();
		lod["resolution"] = pItem->data(eLodColumn_Name, eLodRole_Resolution).toInt();
		lod["textureSource"] = pItem->data(eLodColumn_Name, eLodRole_TextureSourceLod).toInt();
		lod["status"] = pItem->text(eLodColumn_Status);
		lods.append(lod);
	}
	status["lods"] = lods;
	QJsonObject batch;
	batch["running"] = m_batchRunning;
	batch["paused"] = m_batchPaused;
	QJsonArray items;
	for (int row = 0; m_pBatchQueue && row < m_pBatchQueue->count(); ++row)
	{
		const QListWidgetItem* pItem = m_pBatchQueue->item(row);
		QJsonObject item;
		item["source"] = pItem->data(eBatchRole_Path).toString();
		item["preset"] = pItem->data(eBatchRole_Preset).toString();
		item["status"] = pItem->data(eBatchRole_Status).toString();
		item["message"] = pItem->data(eBatchRole_Message).toString();
		item["seconds"] = pItem->data(eBatchRole_Seconds).toDouble();
		item["lods"] = pItem->data(eBatchRole_LodSummary).toString();
		items.append(item);
	}
	batch["items"] = items;
	status["batch"] = batch;
	return QString::fromUtf8(QJsonDocument(status).toJson(QJsonDocument::Compact));
}
// End of Code Modification - LOD Generator Scripting

// Code Modification - LOD Generator Batch: Queue management, processing and report.
QString CLODGeneratorWindow::MakeAbsoluteSourcePath(const QString& sourcePath) const
{
	const QString normalized = QDir::fromNativeSeparators(sourcePath.trimmed());
	if (QFileInfo(normalized).isAbsolute())
	{
		return QFileInfo(normalized).absoluteFilePath();
	}
	const string absolutePath = PathUtil::Make(PathUtil::GetGameProjectAssetsPath(), normalized.toUtf8().constData());
	return QFileInfo(QString::fromUtf8(absolutePath.c_str())).absoluteFilePath();
}

void CLODGeneratorWindow::RefreshBatchItem(QListWidgetItem* pItem)
{
	const QString status = pItem->data(eBatchRole_Status).toString();
	const QString preset = pItem->data(eBatchRole_Preset).toString();
	const QString path = pItem->data(eBatchRole_Path).toString();
	QString text = QString("[%1] %2  |  %3")
		.arg(status, QFileInfo(path).fileName(), preset.isEmpty() ? QString("Current Settings") : preset);
	const double seconds = pItem->data(eBatchRole_Seconds).toDouble();
	if (seconds > 0.0)
	{
		text += QString("  |  %1 s").arg(seconds, 0, 'f', 1);
	}
	pItem->setText(text);
	QString tooltip = QDir::toNativeSeparators(path);
	const QString message = pItem->data(eBatchRole_Message).toString();
	if (!message.isEmpty())
	{
		tooltip += "\n" + message;
	}
	const QString lods = pItem->data(eBatchRole_LodSummary).toString();
	if (!lods.isEmpty())
	{
		tooltip += "\n" + lods;
	}
	pItem->setToolTip(tooltip);
	pItem->setForeground(status == kBatchStatusFailed ? QBrush(QColor(224, 108, 117))
		: status == kBatchStatusDone ? QBrush(QColor(152, 195, 121))
		: QBrush());
}

void CLODGeneratorWindow::UpdateBatchButtons()
{
	if (!m_pBatchQueue)
	{
		return;
	}
	for (QPushButton* pButton : m_batchEditButtons)
	{
		pButton->setEnabled(!IsBusy());
	}
	m_pBatchPauseButton->setEnabled(m_batchRunning);
	m_pBatchPauseButton->setText(m_batchPaused ? "Resume" : "Pause");
	m_pBatchCancelButton->setEnabled(m_batchRunning && !LODGeneratorTasks::IsCancelRequested());
}

int CLODGeneratorWindow::AddBatchPaths(const QStringList& paths)
{
	if (!m_pBatchQueue || m_batchRunning)
	{
		return 0;
	}
	QStringList existing;
	for (int row = 0; row < m_pBatchQueue->count(); ++row)
	{
		existing << m_pBatchQueue->item(row)->data(eBatchRole_Path).toString().toLower();
	}
	int added = 0;
	for (const QString& path : paths)
	{
		const QString absolutePath = MakeAbsoluteSourcePath(path);
		if (!IsBatchSourceCandidate(absolutePath) || existing.contains(absolutePath.toLower()))
		{
			continue;
		}
		QListWidgetItem* pItem = new QListWidgetItem(m_pBatchQueue);
		pItem->setData(eBatchRole_Path, absolutePath);
		pItem->setData(eBatchRole_Status, kBatchStatusPending);
		RefreshBatchItem(pItem);
		existing << absolutePath.toLower();
		++added;
	}
	SetStatus(QString("Added %1 CGF(s) to the batch queue (%2 total).").arg(added).arg(m_pBatchQueue->count()));
	return added;
}

int CLODGeneratorWindow::AddBatchFolder(const QString& folder)
{
	QStringList paths;
	QDirIterator iterator(folder, QStringList() << "*.cgf", QDir::Files, QDirIterator::Subdirectories);
	while (iterator.hasNext())
	{
		paths << iterator.next();
	}
	paths.sort(Qt::CaseInsensitive);
	return AddBatchPaths(paths);
}

void CLODGeneratorWindow::ClearBatch()
{
	if (m_pBatchQueue && !m_batchRunning)
	{
		m_pBatchQueue->clear();
		SetStatus("Batch queue cleared.");
	}
}

int CLODGeneratorWindow::AssignBatchPreset(const QString& presetName, bool selectedOnly)
{
	if (!m_pBatchQueue || m_batchRunning)
	{
		return 0;
	}
	if (!presetName.isEmpty() && !ApplyPreset(presetName))
	{
		SetStatus(QString("Unknown preset \"%1\".").arg(presetName), true);
		return 0;
	}
	// The entry stores the complete current settings, so later edits in the panel do not change it.
	const QVariantMap settings = CaptureSettings();
	QList<QListWidgetItem*> targets = selectedOnly ? m_pBatchQueue->selectedItems() : QList<QListWidgetItem*>();
	if (targets.isEmpty())
	{
		for (int row = 0; row < m_pBatchQueue->count(); ++row)
		{
			targets << m_pBatchQueue->item(row);
		}
	}
	for (QListWidgetItem* pItem : targets)
	{
		pItem->setData(eBatchRole_Preset, settings["preset"].toString());
		pItem->setData(eBatchRole_Settings, settings);
		RefreshBatchItem(pItem);
	}
	SetStatus(QString("Preset \"%1\" assigned to %2 batch entr%3.")
		.arg(settings["preset"].toString()).arg(targets.size()).arg(targets.size() == 1 ? "y" : "ies"));
	return targets.size();
}

void CLODGeneratorWindow::WaitWhileBatchPaused()
{
	if (m_batchPaused && !LODGeneratorTasks::IsCancelRequested())
	{
		SetStatus("Batch paused. Press Resume to continue or Cancel to stop.");
	}
	while (m_batchPaused && !LODGeneratorTasks::IsCancelRequested())
	{
		QEventLoop loop;
		QTimer::singleShot(100, &loop, &QEventLoop::quit);
		loop.exec();
	}
}

bool CLODGeneratorWindow::RunBatch(bool retryFailedOnly)
{
	if (!m_pBatchQueue || IsBusy())
	{
		return false;
	}
	int pendingCount = 0;
	for (int row = 0; row < m_pBatchQueue->count(); ++row)
	{
		QListWidgetItem* pItem = m_pBatchQueue->item(row);
		const QString status = pItem->data(eBatchRole_Status).toString();
		if (retryFailedOnly && (status == kBatchStatusFailed || status == kBatchStatusCancelled))
		{
			pItem->setData(eBatchRole_Status, kBatchStatusPending);
			RefreshBatchItem(pItem);
		}
		if (pItem->data(eBatchRole_Status).toString() == kBatchStatusPending)
		{
			++pendingCount;
		}
	}
	if (pendingCount == 0)
	{
		SetStatus(retryFailedOnly ? "The batch queue has no failed entries." : "The batch queue has no pending entries.", true);
		return false;
	}

	const QVariantMap panelSettings = CaptureSettings();
	int processed = 0;
	int succeeded = 0;
	int failed = 0;
	bool cancelled = false;
	m_batchRunning = true;
	m_batchPaused = false;
	{
		SLODGeneratorJobScope job(this);
		for (int row = 0; row < m_pBatchQueue->count(); ++row)
		{
			QListWidgetItem* pItem = m_pBatchQueue->item(row);
			if (pItem->data(eBatchRole_Status).toString() != kBatchStatusPending)
			{
				continue;
			}
			WaitWhileBatchPaused();
			if (LODGeneratorTasks::IsCancelRequested())
			{
				cancelled = true;
				break;
			}

			pItem->setData(eBatchRole_Status, kBatchStatusProcessing);
			pItem->setData(eBatchRole_Message, QString());
			RefreshBatchItem(pItem);
			m_pBatchQueue->scrollToItem(pItem);
			QElapsedTimer timer;
			timer.start();
			const QVariantMap itemSettings = pItem->data(eBatchRole_Settings).toMap();
			ApplySettings(itemSettings.isEmpty() ? panelSettings : itemSettings);
			bool itemSucceeded = LoadSourceFile(pItem->data(eBatchRole_Path).toString());
			if (itemSucceeded)
			{
				SetStatus(QString("Batch %1/%2: processing %3...")
					.arg(processed + 1).arg(pendingCount).arg(QFileInfo(m_loadedSourcePath).fileName()));
				itemSucceeded = RunGenerateAll();
				pItem->setData(eBatchRole_LodSummary, DescribeGeneratedLods());
			}
			const bool itemCancelled = LODGeneratorTasks::IsCancelRequested();
			pItem->setData(eBatchRole_Status, itemSucceeded ? kBatchStatusDone : (itemCancelled ? kBatchStatusCancelled : kBatchStatusFailed));
			pItem->setData(eBatchRole_Message, m_lastStatus);
			pItem->setData(eBatchRole_Seconds, timer.elapsed() / 1000.0);
			RefreshBatchItem(pItem);
			++processed;
			itemSucceeded ? ++succeeded : ++failed;
			if (itemCancelled)
			{
				cancelled = true;
				break;
			}
		}
	}
	// Per-entry presets must not leak into the panel after the batch.
	if (CaptureSettings() != panelSettings)
	{
		ApplySettings(panelSettings);
	}
	m_batchRunning = false;
	m_batchPaused = false;
	UpdateBatchButtons();
	SetStatus(QString("Batch %1: %2 succeeded, %3 failed%4.")
		.arg(cancelled ? "cancelled" : "finished").arg(succeeded).arg(failed)
		.arg(cancelled ? ", remaining entries left pending" : ""), failed > 0);
	return !cancelled && failed == 0;
}

void CLODGeneratorWindow::SetBatchPaused(bool paused)
{
	if (!m_batchRunning)
	{
		return;
	}
	m_batchPaused = paused;
	UpdateBatchButtons();
	SetStatus(paused ? "Batch will pause after the current entry." : "Batch resumed.");
}

bool CLODGeneratorWindow::ExportBatchReport(const QString& reportPath)
{
	if (!m_pBatchQueue)
	{
		return false;
	}
	QDir().mkpath(QFileInfo(reportPath).absolutePath());
	QFile file(reportPath);
	if (!file.open(QIODevice::WriteOnly | QIODevice::Truncate | QIODevice::Text))
	{
		SetStatus(QString("Could not write the batch report to %1.").arg(QDir::toNativeSeparators(reportPath)), true);
		return false;
	}
	QTextStream stream(&file);
	stream.setCodec("UTF-8");
	stream << "Source,Preset,Status,Seconds,LODs,Message\n";
	for (int row = 0; row < m_pBatchQueue->count(); ++row)
	{
		const QListWidgetItem* pItem = m_pBatchQueue->item(row);
		const QString preset = pItem->data(eBatchRole_Preset).toString();
		stream << CsvField(QDir::toNativeSeparators(pItem->data(eBatchRole_Path).toString())) << ','
		       << CsvField(preset.isEmpty() ? QString("Current Settings") : preset) << ','
		       << CsvField(pItem->data(eBatchRole_Status).toString()) << ','
		       << QString::number(pItem->data(eBatchRole_Seconds).toDouble(), 'f', 2) << ','
		       << CsvField(pItem->data(eBatchRole_LodSummary).toString()) << ','
		       << CsvField(pItem->data(eBatchRole_Message).toString()) << '\n';
	}
	file.close();
	SetStatus(QString("Batch report written to %1.").arg(QDir::toNativeSeparators(reportPath)));
	return true;
}

void CLODGeneratorWindow::OnBatchAddSelected()
{
	QStringList paths;
	const CSelectionGroup* pSelection = GetIEditor()->GetObjectManager()->GetSelection();
	for (int index = 0; pSelection && index < pSelection->GetCount(); ++index)
	{
		CBaseObject* pObject = pSelection->GetObject(index);
		IStatObj* pStatObj = pObject ? pObject->GetIStatObj() : nullptr;
		if (pStatObj && pStatObj->GetFilePath() && pStatObj->GetFilePath()[0])
		{
			paths << QString::fromUtf8(pStatObj->GetFilePath());
		}
	}
	if (paths.isEmpty())
	{
		SetStatus("No selected Sandbox object exposes a static CGF.", true);
		return;
	}
	AddBatchPaths(paths);
}

void CLODGeneratorWindow::OnBatchAddFiles()
{
	const QStringList paths = QFileDialog::getOpenFileNames(this, "Add Source CGFs", GetPersistedSourceDirectory(), "Crytek Geometry (*.cgf)");
	if (!paths.isEmpty())
	{
		SavePersistedSourceDirectory(paths.first());
		AddBatchPaths(paths);
	}
}

void CLODGeneratorWindow::OnBatchAddFolder()
{
	const QString folder = QFileDialog::getExistingDirectory(this, "Add Folder of Source CGFs", GetPersistedSourceDirectory());
	if (!folder.isEmpty())
	{
		AddBatchFolder(folder);
	}
}

void CLODGeneratorWindow::OnBatchRemove()
{
	if (m_batchRunning)
	{
		return;
	}
	const QList<QListWidgetItem*> selected = m_pBatchQueue->selectedItems();
	for (QListWidgetItem* pItem : selected)
	{
		delete pItem;
	}
	SetStatus(QString("Removed %1 batch entr%2.").arg(selected.size()).arg(selected.size() == 1 ? "y" : "ies"));
}

void CLODGeneratorWindow::OnBatchAssignPreset()
{
	AssignBatchPreset(QString(), true);
}

void CLODGeneratorWindow::OnBatchProcess()
{
	RunBatch(false);
}

void CLODGeneratorWindow::OnBatchPauseToggled()
{
	SetBatchPaused(!m_batchPaused);
}

void CLODGeneratorWindow::OnBatchRetryFailed()
{
	RunBatch(true);
}

void CLODGeneratorWindow::OnBatchExportReport()
{
	const QString defaultPath = QDir(GetPersistedSourceDirectory()).filePath("LODGenerator_BatchReport.csv");
	const QString reportPath = QFileDialog::getSaveFileName(this, "Export Batch Report", defaultPath, "CSV Report (*.csv)");
	if (!reportPath.isEmpty())
	{
		ExportBatchReport(reportPath);
	}
}
// End of Code Modification - LOD Generator Batch
// End of Code Modification - LOD Generator
