// Code Modification - LOD Generator: Implement the complete Qt workflow shell with a real CGF preview and inspectable LOD chain.
#include "StdAfx.h"
#include "LODGeneratorWindow.h"
#include "LODPreviewWidget.h"
#include "MeshoptimizerBackend.h"
#include "VoxelRemeshBackend.h"
#include "NormalTransferBackend.h"
#include "XAtlasBackend.h"
#include "MaterialBakeBackend.h"

#include <Cry3DEngine/IStatObj.h>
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
{
	setWindowTitle("LOD Generator");
	setMinimumSize(1000, 650);
	resize(1280, 800);
	BuildInterface();
	SetStatus("Waiting for a static CGF source.");
}

CLODGeneratorWindow::~CLODGeneratorWindow()
{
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

QWidget* CLODGeneratorWindow::BuildBatchTab()
{
	QWidget* pContent = new QWidget();
	QVBoxLayout* pLayout = new QVBoxLayout(pContent);
	QListWidget* pQueue = new QListWidget();
	pQueue->setAlternatingRowColors(true);
	pLayout->addWidget(pQueue, 1);

	QGridLayout* pButtons = new QGridLayout();
	const QStringList labels = QStringList()
		<< "Add Selected Objects"
		<< "Add Files..."
		<< "Add Folder..."
		<< "Remove"
		<< "Clear"
		<< "Assign Preset"
		<< "Process Batch"
		<< "Pause"
		<< "Cancel"
		<< "Retry Failed"
		<< "Export Report";
	for (int i = 0; i < labels.size(); ++i)
	{
		pButtons->addWidget(new QPushButton(labels[i]), i / 2, i % 2);
	}
	pLayout->addLayout(pButtons);
	return pContent;
}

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
	QPushButton* pCancelButton = new QPushButton("Cancel");
	pCancelButton->setEnabled(false);
	pLayout->addWidget(m_pStatusLabel, 1);
	pLayout->addWidget(m_pProgressBar, 1);
	pLayout->addWidget(pCancelButton);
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
	m_pPreview->LoadFile(sourcePath, true);
	m_sourceValid = m_pPreview->GetSourceObject() != nullptr;

	if (!m_sourceValid)
	{
		m_pSourceSummaryLabel->setText("Unable to load the selected static CGF");
		m_pMaterialPathEdit->clear();
		m_pLodTree->clear();
		m_pGenerateButton->setEnabled(false);
		m_pGenerateAllButton->setEnabled(false);
		m_hasGeneratedPreview = false;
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
	const int sourceTriangles = max(1, sourceStatistics.nIndices / 3);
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
		m_pLodTree->setCurrentItem(pItem);
		if (m_updatingLodConfiguration)
		{
			return;
		}
		pItem->setData(eLodColumn_Name, eLodRole_TargetRatio, static_cast<float>(pTargetSpin->value() / 100.0));
		if (m_hasGeneratedPreview)
		{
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
	if (m_pGeometryMethodCombo
		&& GeometryMethodRequiresBake(m_pGeometryMethodCombo)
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
	if (!backend.Generate(pSimplificationSource, settings, result))
	{
		pItem->setText(eLodColumn_Status, "Failed");
		SetStatus(QString("LOD%1 generation failed: %2").arg(lod).arg(result.errorMessage.c_str()), true);
		return false;
	}

	if (m_pTransferLod0NormalsCheck && m_pTransferLod0NormalsCheck->isChecked())
	{
		SNormalTransferResult transferResult;
		CNormalTransferBackend transferBackend;
		if (!transferBackend.Transfer(m_pPreview->GetSourceObject(), result.pStatObj, transferResult))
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
	if (!m_sourceValid)
	{
		SetStatus("A valid source CGF is required before generation.", true);
		return;
	}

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
		if (!voxelBackend.Generate(m_pPreview->GetSourceObject(), voxelSettings, voxelResult))
		{
			SetStatus(
				QString("Voxel Remesh failed: %1").arg(voxelResult.errorMessage.c_str()),
				true);
			return;
		}
		m_pVoxelCanonicalObject = voxelResult.pStatObj;
		m_pProgressBar->setValue(15);
	}
	// End of Code Modification - LOD Generator Voxel Canonical Surface

	const int plannedCount = max(0, m_pLodTree->topLevelItemCount() - 1);
	int generatedCount = 0;
	for (int row = 1; row < m_pLodTree->topLevelItemCount(); ++row)
	{
		if (!GeneratePreviewLod(m_pLodTree->topLevelItem(row)))
		{
			return;
		}
		++generatedCount;
		const int startProgress =
			m_pGeometryMethodCombo->currentIndex() == eGeometryMethod_VoxelRemesh
				? 15
				: 0;
		m_pProgressBar->setValue(
			plannedCount > 0
				? startProgress + generatedCount * (100 - startProgress) / plannedCount
				: 100);
	}

	if (generatedCount == 0)
	{
		SetStatus("No planned LODs were available. Add a LOD or increase Number of LODs.", true);
		return;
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
}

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
	for (int row = 1; row < m_pLodTree->topLevelItemCount(); ++row)
	{
		QTreeWidgetItem* pItem = m_pLodTree->topLevelItem(row);
		const int lod = pItem->data(eLodColumn_Name, eLodRole_Id).toInt();
		const int configuredTextureSource =
			pItem->data(eLodColumn_Name, eLodRole_TextureSourceLod).toInt();
		const int textureSourceLod =
			ResolveTextureOwnerLod(m_pLodTree, configuredTextureSource);
		pItem->setData(eLodColumn_Name, eLodRole_TextureSourceLod, textureSourceLod);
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
			if (!decimationBackend.Generate(pPreviousGeometry, decimationSettings, decimationResult))
			{
				SetStatus(QString("LOD%1 reuse decimation failed: %2").arg(lod).arg(decimationResult.errorMessage.c_str()), true);
				return false;
			}
			if (m_pTransferLod0NormalsCheck && m_pTransferLod0NormalsCheck->isChecked())
			{
				SNormalTransferResult transferResult;
				CNormalTransferBackend transferBackend;
				if (!transferBackend.Transfer(m_pPreview->GetSourceObject(), decimationResult.pStatObj, transferResult))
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
			if (!atlasBackend.Generate(pGeneratedLod, atlasSettings, atlasResult))
			{
				SetStatus(QString("LOD%1 UV generation failed: %2").arg(lod).arg(atlasResult.errorMessage.c_str()), true);
				return false;
			}

			// Code Modification - LOD Generator Final Normal Transfer: XAtlas creates the
			// definitive vertex splits and UV layout used by the exported CGF. Reapply LOD0
			// normals on that final mesh and rebuild its tangents before tangent-space
			// baking, ensuring preview, DDNA projection, and exported geometry agree.
			if (m_pTransferLod0NormalsCheck && m_pTransferLod0NormalsCheck->isChecked())
			{
				SNormalTransferResult transferResult;
				CNormalTransferBackend transferBackend;
				if (!transferBackend.Transfer(m_pPreview->GetSourceObject(), atlasResult.pStatObj, transferResult))
				{
					SetStatus(
						QString("LOD%1 final normal transfer failed: %2")
							.arg(lod)
							.arg(transferResult.errorMessage.c_str()),
						true);
					return false;
				}
			}
			// End of Code Modification - LOD Generator Final Normal Transfer

			SMaterialBakeSettings bakeSettings;
			bakeSettings.lod = lod;
			bakeSettings.resolution = resolution;
			bakeSettings.padding = m_pAtlasPaddingSpin->value();
			bakeSettings.materialCount = materialCount;
			bakeSettings.sourceBaseName = sourceInfo.completeBaseName().toUtf8().constData();
			bakeSettings.sourceDirectory = sourceInfo.absolutePath().toUtf8().constData();
			bakeSettings.textureOutputDirectory = QDir::toNativeSeparators(textureDirectory).toUtf8().constData();

			SMaterialBakeResult bakeResult;
			CMaterialBakeBackend bakeBackend;
			if (!bakeBackend.Generate(m_pPreview->GetSourceObject(), atlasResult.pStatObj, bakeSettings, bakeResult))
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
	// Code Modification - LOD Generator Unified Generation: One command owns the
	// complete dependency order so geometry can never be exported before a requested
	// UV/material bake has updated the generated CGFs.
	if (!m_hasGeneratedPreview)
	{
		OnGenerateRequested();
	}
	if (!m_hasGeneratedPreview)
	{
		return;
	}
	if (!BakeMaterialChain())
	{
		m_pProgressBar->setValue(0);
		return;
	}
	OnExportRequested();
	// End of Code Modification - LOD Generator Unified Generation
}

void CLODGeneratorWindow::OnExportRequested()
{
	if (!m_sourceValid)
	{
		SetStatus("A valid source CGF is required before export.", true);
		return;
	}

	const QString sourcePath = ResolveSourcePath();
	const QFileInfo sourceInfo(sourcePath);
	if (!sourceInfo.exists() || !sourceInfo.dir().exists())
	{
		SetStatus("The source CGF folder could not be resolved for export.", true);
		return;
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
		return;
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
			return;
		}
	}
	// End of Code Modification - LOD Generator Export Workflow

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
			return;
		}
	}

	for (const SExportEntry& entry : entries)
	{
		if (QFileInfo::exists(entry.destination) && !QFile::remove(entry.destination))
		{
			SetStatus(QString("Could not replace the existing LOD%1 file because it is locked or read-only.").arg(entry.lod), true);
			return;
		}

		if (!QFile::rename(entry.temporary, entry.destination))
		{
			SetStatus(QString("Could not install the staged LOD%1 file. The generated temporary CGF was preserved.").arg(entry.lod), true);
			return;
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
}

void CLODGeneratorWindow::SetStatus(const QString& text, bool isError)
{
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
// End of Code Modification - LOD Generator
