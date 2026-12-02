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

// Code Modification - UI Menu Bar: Required for CEnvironmentPresetsWidget.
#include <AssetSystem/Browser/AssetBrowserWidget.h>
// End of Code Modification - UI Menu Bar

#include <Cry3DEngine/I3DEngine.h>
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
	{
		// Saved layout navigation will replace this asset-relative default if available.
		if (!pOwner->GetAssetBeingEdited())
		{
			SelectAsset("Libs/Environmentpresets");
		}
	}

	virtual const char* GetEditorName() const override { return "Environment Presets Browser"; }

protected:
	virtual void showEvent(QShowEvent* pEvent) override
	{
		CAssetBrowserWidget::showEvent(pEvent);
		// Override the tab title that the dockable factory wrapper sets to "Asset Browser".
		// QToolWindowArea listens to windowTitleChanged and updates the tab text automatically.
		setWindowTitle(tr("Presets"));
	}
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
	// Code Modification - UI Menu Bar: Only classic mode registers the level-load listener.
	if (IsSandboxClassicUiEnabled())
	{
		GetIEditor()->UnregisterNotifyListener(this);
	}
	// End of Code Modification - UI Menu Bar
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

	// Code Modification - UI Menu Bar: Restore the Presets panel and follow the loaded level's active environment preset.
	if (IsSandboxClassicUiEnabled())
	{
		// Keep the layout key stable for existing dock layouts.
		RegisterDockableWidget("Asset Browser", [this]()
		{
			auto* pWidget = new Private_EnvironmentEditor::CEnvironmentPresetsWidget(this);
			pWidget->Initialize();
			return pWidget;
		}, true, false);

		UsePaneTitleForAssets();
		GetIEditor()->RegisterNotifyListener(this);
		// Open a default after callers have had a chance to open an explicitly requested asset.
		QTimer::singleShot(0, this, [this]()
		{
			if (!GetAssetBeingEdited())
			{
				TryOpenCurrentLevelPreset();
			}
		});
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
	if (event == eNotify_OnEndSceneOpen || event == eNotify_OnEndLoad)
	{
		TryOpenCurrentLevelPreset();
	}
}

void CEnvironmentEditor::TryOpenCurrentLevelPreset()
{
	ITimeOfDay* const pTimeOfDay = GetTimeOfDay();
	const char* const szPresetName = pTimeOfDay ? pTimeOfDay->GetCurrentPresetName() : nullptr;
	if (!szPresetName || !szPresetName[0])
	{
		return;
	}

	CAsset* const pAsset = CAssetManager::GetInstance()->FindAssetForFile(szPresetName);
	if (pAsset && pAsset != GetAssetBeingEdited() && CanOpenAsset(pAsset))
	{
		OpenAsset(pAsset);
	}
}
