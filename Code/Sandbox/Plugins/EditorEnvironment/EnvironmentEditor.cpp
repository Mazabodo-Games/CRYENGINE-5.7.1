// Copyright 2015-2021 Crytek GmbH / Crytek Group. All rights reserved.

#include "stdafx.h"
#include "EnvironmentEditor.h"

#include "UI/ConstantsWidget.h"
#include "UI/CurveEditorWidget.h"
#include "UI/VariablesWidget.h"

#include <AssetSystem/EditableAsset.h>
#include <AssetSystem/AssetManager.h>
#include <EditorFramework/PersonalizationManager.h>
#include <EditorFramework/Events.h>
#include <FileUtils.h>
#include <Menu/AbstractMenu.h>
#include <PathUtils.h>

// Code Modification - UI Menu Bar: Required for CEnvironmentPresetsWidget.
#include <AssetSystem/Browser/AssetBrowserWidget.h>
// End of Code Modification - UI Menu Bar

#include <Cry3DEngine/I3DEngine.h>
#include <CrySystem/ISystem.h>
#include <QDir>
#include <QFileInfo>
#include <QMenu>
#include <QTimer>

namespace Private_EnvironmentEditor
{

class CSession final : public IAssetEditingSession
{
public:
	CSession(const char* szPresetPath, ITimeOfDay::IPreset* pPreset)
		: m_presetPath(szPresetPath)
		, m_pPreset(pPreset)
	{
		CRY_ASSERT(m_pPreset);
	}

	virtual const char* GetEditorName() const { return "Environment Editor"; }

	virtual bool        OnSaveAsset(IEditableAsset& asset)
	{
		asset.SetFiles({ m_presetPath });
		ITimeOfDay* const pTimeOfDay = GetIEditor()->Get3DEngine()->GetTimeOfDay();
		return pTimeOfDay->SavePreset(m_presetPath);
	}

	virtual void DiscardChanges(IEditableAsset& asset)
	{
		ITimeOfDay* const pTimeOfDay = GetIEditor()->Get3DEngine()->GetTimeOfDay();
		pTimeOfDay->DiscardPresetChanges(m_presetPath);
	}

	virtual bool OnCopyAsset(INewAsset& asset)
	{
		const string dataFilePath = PathUtil::RemoveExtension(asset.GetMetadataFile());

		ITimeOfDay* const pTimeOfDay = GetIEditor()->Get3DEngine()->GetTimeOfDay();
		if (!pTimeOfDay->ExportPreset(m_presetPath, dataFilePath) || !pTimeOfDay->LoadPreset(dataFilePath))
		{
			return false;
		}

		ITimeOfDay::IPreset& preset = pTimeOfDay->GetCurrentPreset();
		CSession session(dataFilePath, &preset);
		return session.OnSaveAsset(asset);
	}

	ITimeOfDay::IPreset* GetPreset()
	{
		return m_pPreset;
	}

private:
	const string               m_presetPath;
	ITimeOfDay::IPreset* const m_pPreset;
};

// Code Modification - UI Menu Bar: Customised asset browser for the Environment Editor.
// Shows "Presets" as the tab name and navigates to the environment presets folder on first open.
class CEnvironmentPresetsWidget final : public CAssetBrowserWidget
{
public:
	CEnvironmentPresetsWidget(CAssetEditor* pOwner)
		: CAssetBrowserWidget(pOwner)
		, m_pOwner(pOwner)
	{
		// Saved layout navigation will replace this asset-relative default if available.
		if (!pOwner->GetAssetBeingEdited())
		{
			SelectAsset("Libs/Environmentpresets");
		}

		// Code Modification - Level Environment Preset Highlight: The level preset is selected from code, so the thumbnail
		// list never gets keyboard focus and only the stock selected fill (rgb(35,35,35), almost the panel colour) is drawn;
		// the focus frame of a clicked tile never appears. A frame in the editor's highlight colour keeps the preset used by
		// the map recognisable. Scoped to this browser so the other asset browsers keep their look.
		setStyleSheet("QThumbnailsView > QListView::item:selected { background-color: rgb(35,35,35); border: 1px solid rgb(97,172,236); }");
		// End of Code Modification - Level Environment Preset Highlight
	}

	virtual const char* GetEditorName() const override { return "Environment Presets Browser"; }

	// Code Modification - Level Environment Preset: Select the edited asset after the saved browser state and model are applied.
	void SetLayout(const QVariantMap& state) override
	{
		CAssetBrowserWidget::SetLayout(state);
		QueuePresetSelection();
	}

	void QueuePresetSelection()
	{
		if (m_selectionQueued)
			return;
		m_selectionQueued = true;
		QTimer::singleShot(0, this, [this]()
		{
			m_selectionQueued = false;
			auto* asset = m_pOwner->GetAssetBeingEdited();
			if (!asset)
				return;
			SelectAsset(*asset);
			// Code Modification - Level Environment Preset Highlight: Presets folders with many tiles would otherwise leave the selection off screen.
			ScrollToSelected();
			// End of Code Modification - Level Environment Preset Highlight
			const auto selection = GetSelectedAssets();
			if (selection.size() == 1 && selection.front() == asset)
				CryLog("Environment Presets selected: %s", asset->GetFile(0).c_str());
		});
	}
	// End of Code Modification - Level Environment Preset

	// Code Modification - Environment Presets Menu: Present browser commands in the owner's menu bar.
	void Initialize() override
	{
		CDockableEditor::Initialize();
	}

	QMenu* GetPaneMenu() const override
	{
		return IsSandboxClassicUiEnabled() ? nullptr : CDockableEditor::GetPaneMenu();
	}

	QMenu* GetPresetsMenu() const
	{
		return CDockableEditor::GetPaneMenu();
	}
	// End of Code Modification - Environment Presets Menu

protected:
	virtual void showEvent(QShowEvent* pEvent) override
	{
		CAssetBrowserWidget::showEvent(pEvent);
		// Override the tab title that the dockable factory wrapper sets to "Asset Browser".
		// QToolWindowArea listens to windowTitleChanged and updates the tab text automatically.
		setWindowTitle(tr("Presets"));
		// Code Modification - Level Environment Preset: A tab shown after level startup must locate the already-open asset.
		QueuePresetSelection();
	}

private:
	// Code Modification - Level Environment Preset: Resolve the current asset when the queued selection runs.
	CAssetEditor* const m_pOwner;
	bool m_selectionQueued = false;
};
// End of Code Modification - UI Menu Bar

}

REGISTER_VIEWPANE_FACTORY(CEnvironmentEditor, "Environment Editor", "Tools", false);

CEnvironmentEditor::CEnvironmentEditor()
	: CAssetEditor("Environment")
	, m_pPreset(nullptr)
	, m_controller(*this)
{
	RegisterActions();
	AddToMenu({ CEditor::MenuItems::SaveAs, CEditor::MenuItems::EditMenu, CEditor::MenuItems::Undo, CEditor::MenuItems::Redo });
}

// Code Modification - UI Menu Bar: Unregister the level load listener on destruction.
CEnvironmentEditor::~CEnvironmentEditor()
{
	// Code Modification - Level Environment Preset: Disconnect both inputs used to synchronize the editor with the level.
	CAssetManager::GetInstance()->signalScanningCompleted.DisconnectObject(this);
	GetIEditor()->UnregisterNotifyListener(this);
	// End of Code Modification - Level Environment Preset
}
// End of Code Modification - UI Menu Bar

void CEnvironmentEditor::RegisterActions()
{
	RegisterAction("general.undo", &CEnvironmentEditor::OnUndo);
	RegisterAction("general.redo", &CEnvironmentEditor::OnRedo);
}

std::unique_ptr<IAssetEditingSession> CEnvironmentEditor::CreateEditingSession()
{
	using Private_EnvironmentEditor::CSession;

	const string& filename = GetAssetBeingEdited()->GetFile(0);
	return std::make_unique<CSession>(filename, m_pPreset);
}

ITimeOfDay::IPreset* CEnvironmentEditor::GetPreset() const
{
	return m_pPreset;
}

void CEnvironmentEditor::OnInitialize()
{
	// Code Modification - UI Menu Bar: Replace the hamburger pane menu with a classic visible QMenuBar at the top of the editor. Help menu excluded to match the 5.5.2 GameSDK environment editor style.
	EnableMenuBar(true);
	// End of Code Modification - UI Menu Bar

	RegisterDockableWidget("Constants", [=]() { return new CConstantsWidget(m_controller); }, true, false);
	RegisterDockableWidget("Variables", [=]() { return new CVariablesWidget(m_controller); }, true, false);
	RegisterDockableWidget("Curve Editor", [=]() { return new CCurveEditorWidget(m_controller); }, true, false);

	// Code Modification - Level Environment Preset: Load the assigned preset regardless of the pane menu style.
	GetIEditor()->RegisterNotifyListener(this);
	CAssetManager::GetInstance()->signalScanningCompleted.Connect(this, &CEnvironmentEditor::QueueCurrentLevelPreset);
	QueueCurrentLevelPreset();
	// End of Code Modification - Level Environment Preset

	// Code Modification - UI Menu Bar: Restore the Presets panel in classic mode.
	if (IsSandboxClassicUiEnabled())
	{
		// Code Modification - Environment Presets Menu: Keep the editor and its embedded browser on one menu row.
		auto* pPresetsMenu = new QMenu(tr("Presets"), this);
		pPresetsMenu->menuAction()->setEnabled(false);
		GetRootMenu()->AddAction(pPresetsMenu->menuAction());
		// End of Code Modification - Environment Presets Menu

		// Keep the layout key stable for existing dock layouts.
		RegisterDockableWidget("Asset Browser", [this, pPresetsMenu]()
		{
			auto* pWidget = new Private_EnvironmentEditor::CEnvironmentPresetsWidget(this);
			// Code Modification - Level Environment Preset: Guard the docked browser lifetime when following an opened asset.
			m_pPresetsBrowser = pWidget;
			pWidget->Initialize();
			// Code Modification - Environment Presets Menu: Reuse the browser's dynamic menus and selection-dependent commands.
			pPresetsMenu->menuAction()->setEnabled(true);
			connect(pPresetsMenu, &QMenu::aboutToShow, pWidget, [pPresetsMenu, pWidget]()
			{
				pPresetsMenu->clear();
				pPresetsMenu->addActions(pWidget->GetPresetsMenu()->actions());
			});
			connect(pWidget, &QObject::destroyed, pPresetsMenu, [pPresetsMenu]()
			{
				pPresetsMenu->clear();
				pPresetsMenu->menuAction()->setEnabled(false);
			});
			// End of Code Modification - Environment Presets Menu
			return pWidget;
		}, true, false);

		UsePaneTitleForAssets();
	}
	// End of Code Modification - UI Menu Bar
}

void CEnvironmentEditor::OnCreateDefaultLayout(CDockableContainer* pSender, QWidget* pAssetBrowser)
{
	QWidget* pConstantsTab = pSender->SpawnWidget("Constants", pAssetBrowser, QToolWindowAreaReference::Right);
	QWidget* pVariablesTab = pSender->SpawnWidget("Variables", pConstantsTab, QToolWindowAreaReference::Right);
	pSender->SpawnWidget("Curve Editor", pVariablesTab, QToolWindowAreaReference::Right);
	pSender->SetSplitterSizes(pConstantsTab, { 1, 1, 1, 4 });

	if (m_pPreset)
	{
		m_controller.signalAssetOpened();
	}
}

bool CEnvironmentEditor::OnOpenAsset(CAsset* pAsset)
{
	using Private_EnvironmentEditor::CSession;

	const string& filename = pAsset->GetFile(0);

	if (!GetTimeOfDay()->PreviewPreset(filename))
	{
		return false;
	}

	m_pPreset = &GetTimeOfDay()->GetCurrentPreset();
	m_presetFileName = filename;
	m_controller.OnOpenAsset();
	// Code Modification - Level Environment Preset: Keep the visible thumbnail in sync when opening a map or a preset.
	if (m_pPresetsBrowser)
		m_pPresetsBrowser->QueuePresetSelection();

	return true;
}

void CEnvironmentEditor::OnCloseAsset()
{
	m_pPreset = nullptr;
	m_presetFileName.clear();
	m_controller.OnCloseAsset();
}

string CEnvironmentEditor::GetPresetFileName() const
{
	return m_presetFileName;
}

ITimeOfDay* CEnvironmentEditor::GetTimeOfDay()
{
	ITimeOfDay* pTimeOfDay = gEnv->p3DEngine->GetTimeOfDay();
	assert(pTimeOfDay); //pTimeOfDay always exists
	return pTimeOfDay;
}

void CEnvironmentEditor::OnDiscardAssetChanges(CEditableAsset& editAsset)
{
	CRY_ASSERT(GetAssetBeingEdited());
	CRY_ASSERT(GetAssetBeingEdited()->GetEditingSession());

	// Code Modification - Property Reset: Several panel values live in the level and in console variables rather than in the preset
	// file, so reloading the file alone left them changed. Revert them before the preset is reloaded and the panels rebuilt.
	m_controller.signalChangesDiscarded();
	// End of Code Modification - Property Reset
	GetAssetBeingEdited()->GetEditingSession()->DiscardChanges(editAsset);

	CAsset* const pAsset = GetAssetBeingEdited();
	OnOpenAsset(pAsset);
}

void CEnvironmentEditor::OnFocus()
{
	CAssetEditor::OnFocus();

	if (!m_presetFileName.empty())
	{
		GetTimeOfDay()->PreviewPreset(m_presetFileName);
	}
}

// Code Modification - UI Menu Bar: Auto-open the .env asset used by the current map so the user
// does not have to locate it manually in the Presets browser.
void CEnvironmentEditor::OnEditorNotifyEvent(EEditorNotifyEvent event)
{
	if (event == eNotify_OnEndLoad)
		QueueCurrentLevelPreset();
}

// Code Modification - Level Environment Preset: Run after scene initialization and avoid repeated preview during scanning.
void CEnvironmentEditor::QueueCurrentLevelPreset()
{
	if (m_levelPresetQueued)
		return;
	m_levelPresetQueued = true;
	QTimer::singleShot(0, this, [this]()
	{
		m_levelPresetQueued = false;
		TryOpenCurrentLevelPreset();
	});
}

void CEnvironmentEditor::TryOpenCurrentLevelPreset()
{
	auto* manager = CAssetManager::GetInstance();
	if (manager->IsScanning() || !GetIEditor()->GetLevelName()[0])
		return;

	ITimeOfDay* const timeOfDay = GetTimeOfDay();
	const auto assetRoot = QDir(QString::fromUtf8(PathUtil::GetGameProjectAssetsPath().c_str()));
	const auto resolve = [this, manager, &assetRoot](const char* reference) -> CAsset*
	{
		if (!reference || !*reference)
			return nullptr;
		auto path = QDir::cleanPath(QDir::fromNativeSeparators(QString::fromUtf8(reference)));
		if (QDir::isAbsolutePath(path))
			path = assetRoot.relativeFilePath(path);
		if (auto* asset = manager->FindAssetForFile(path.toUtf8().constData()))
		{
			if (CanOpenAsset(asset))
				return asset;
		}
		if (path.startsWith('%'))
			return nullptr;

		// A moved project preset is safe to infer only when its filename is unique among project environment assets.
		const auto filename = QFileInfo(path).fileName();
		const auto matches = manager->GetAssetsFromDirectory("", [this, &filename](CAsset* asset)
		{
			return CanOpenAsset(asset) && !asset->IsImmutable() && asset->GetFilesCount() > 0
				&& QFileInfo(QString::fromUtf8(asset->GetFile(0))).fileName().compare(filename, Qt::CaseInsensitive) == 0;
		});
		return matches.size() == 1 ? matches.front().get() : nullptr;
	};

	auto* asset = resolve(timeOfDay->GetDefaultPresetName());
	if (!asset || asset->IsImmutable())
	{
		// A built-in runtime default can mask a project preset recorded by the level.
		const string dataPath = PathUtil::Make(GetIEditor()->GetLevelPath(), "LevelData/TimeOfDay.xml");
		const auto timeOfDayXml = GetISystem()->LoadXmlFromFile(dataPath.c_str());
		const auto presets = timeOfDayXml ? timeOfDayXml->findChild("Presets") : XmlNodeRef();
		for (int i = 0; presets && i < presets->getChildCount(); ++i)
		{
			const auto node = presets->getChild(i);
			if (node->isTag("Preset") && node->haveAttr("Default"))
			{
				const char* name = node->getAttr("Name");
				if (name && *name)
				{
					const string reference = PathUtil::ReplaceExtension(name, "env");
					if (auto* authored = resolve(reference.c_str()))
						asset = authored;
				}
				break;
			}
		}
		if (!asset)
			asset = resolve(timeOfDay->GetCurrentPresetName());
	}
	if (asset && asset == GetAssetBeingEdited())
	{
		// A level reload can replace the runtime preset object without changing its asset.
		OnOpenAsset(asset);
	}
	else if (asset && OpenAsset(asset))
	{
		CryLog("Environment Editor opened level preset: %s", asset->GetFile(0).c_str());
	}
}
// End of Code Modification - Level Environment Preset
