// Copyright 2019-2021 Crytek GmbH / Crytek Group. All rights reserved.

#include "stdafx.h"
#include "ConstantsWidget.h"
#include "EnvironmentEditor.h"

#include <Serialization/QPropertyTreeLegacy/QPropertyTreeLegacy.h>
#include <IUndoObject.h>
#include <AssetSystem/Asset.h> // Code Modification - Property Reset

#include <CrySerialization/IArchiveHost.h>
#include <CryRenderer/IRenderer.h> // Code Modification - Independent Indirect Lighting
#include <CrySystem/IConsole.h> // Code Modification - Independent Indirect Lighting
#include <CrySystem/ISystem.h>

#include <QCloseEvent>
#include <QTimer> // Code Modification - Independent Indirect Lighting
#include <QVBoxLayout>

class CConstantsWidget::CUndoConstPropTreeCommand : public IUndoObject
{
public:
	CUndoConstPropTreeCommand(const CEnvironmentEditor& envEditor, CConstantsWidget* pParentWnd)
		: m_envEditor(envEditor)
		, m_pParentWnd(pParentWnd)
		, m_pPreset(envEditor.GetPreset())
	{
		gEnv->pSystem->GetArchiveHost()->SaveBinaryBuffer(m_undoState, Serialization::SStruct(m_pPreset->GetConstants()));
		CaptureLevelState(m_undoLevel, m_hasUndoLevel); // Code Modification - Independent Indirect Lighting

		m_connection = QObject::connect(m_pParentWnd, &QWidget::destroyed, [this]()
		{
			m_pParentWnd = nullptr;
		});
	}

	~CUndoConstPropTreeCommand()
	{
		if (m_pParentWnd)
		{
			QObject::disconnect(m_connection);
		}
	}
private:
	virtual const char* GetDescription() override { return "Set Environment constant properties"; }

	virtual void        Undo(bool bUndo = true) override
	{
		if (!m_pParentWnd || m_envEditor.GetPreset() != m_pPreset)
		{
			return;
		}

		if (bUndo)
		{
			ITimeOfDay::IPreset* const pPreset = m_envEditor.GetPreset();
			gEnv->pSystem->GetArchiveHost()->SaveBinaryBuffer(m_redoState, Serialization::SStruct(pPreset->GetConstants()));
			CaptureLevelState(m_redoLevel, m_hasRedoLevel); // Code Modification - Independent Indirect Lighting
		}

		ApplyState(m_undoState, m_hasUndoLevel ? &m_undoLevel : nullptr);
	}

	virtual void Redo() override
	{
		if (!m_pParentWnd || m_envEditor.GetPreset() != m_pPreset)
		{
			return;
		}

		ApplyState(m_redoState, m_hasRedoLevel ? &m_redoLevel : nullptr);
	}

	// Code Modification - Independent Indirect Lighting: Include the absence of a level override in undo and redo.
	void CaptureLevelState(ITimeOfDay::SLevelIndirectLighting& settings, bool& hasSettings)
	{
		const auto* pSettings = m_envEditor.GetTimeOfDay()->GetLevelIndirectLighting();
		hasSettings = pSettings != nullptr;
		if (pSettings)
			settings = *pSettings;
	}

	void ApplyState(const DynArray<char>& state, const ITimeOfDay::SLevelIndirectLighting* pLevel)
	{
		ITimeOfDay::IPreset* const pPreset = m_envEditor.GetPreset();
		if (!pPreset)
			return;
		ITimeOfDay* const pTimeOfDay = m_envEditor.GetTimeOfDay();
		const auto* pPrevious = pTimeOfDay->GetLevelIndirectLighting();
		const bool levelChanged = (pPrevious == nullptr) != (pLevel == nullptr)
			|| (pPrevious && pLevel && !(*pPrevious == *pLevel));
		if (levelChanged && pTimeOfDay->SetLevelIndirectLighting(pLevel))
		{
			pTimeOfDay->ConstantsChanged();
			GetIEditor()->SetModifiedFlag();
		}
		gEnv->pSystem->GetArchiveHost()->LoadBinaryBuffer(Serialization::SStruct(pPreset->GetConstants()), state.data(), state.size());
		m_pParentWnd->RefreshLevelSettings();
		m_pParentWnd->OnChanged();
	}

	ITimeOfDay::SLevelIndirectLighting m_undoLevel;
	ITimeOfDay::SLevelIndirectLighting m_redoLevel;
	bool m_hasUndoLevel = false;
	bool m_hasRedoLevel = false;
	// End of Code Modification - Independent Indirect Lighting

	DynArray<char>            m_undoState;
	DynArray<char>            m_redoState;
	const CEnvironmentEditor& m_envEditor;
	CConstantsWidget*         m_pParentWnd;
	QMetaObject::Connection   m_connection;
	ITimeOfDay::IPreset* const m_pPreset;
};

CConstantsWidget::CConstantsWidget(CController& controller)
	: m_levelEditContext(&m_levelEdit) // Code Modification - Independent Indirect Lighting
	, m_controller(controller)
{
	m_pPropertyTree = new QPropertyTreeLegacy(this);
	m_pPropertyTree->setArchiveContext(&m_levelEditContext); // Code Modification - Independent Indirect Lighting
	m_pPropertyTree->setHideSelection(false);
	m_pPropertyTree->setUndoEnabled(false, false);
	m_pPropertyTree->setMinimumWidth(300);

	QVBoxLayout* const pLayout = new QVBoxLayout;
	pLayout->setContentsMargins(QMargins(0, 0, 0, 0));
	pLayout->addWidget(m_pPropertyTree);
	setLayout(pLayout);

	connect(m_pPropertyTree, &QPropertyTreeLegacy::signalChanged, this, &CConstantsWidget::OnChanged);
	connect(m_pPropertyTree, &QPropertyTreeLegacy::signalBeginUndo, this, &CConstantsWidget::OnBeginUndo);
	connect(m_pPropertyTree, &QPropertyTreeLegacy::signalEndUndo, this, &CConstantsWidget::OnEndUndo);

	// Code Modification - Independent Indirect Lighting: Refresh status independently of the level's editable values.
	auto* pStatusTimer = new QTimer(this);
	connect(pStatusTimer, &QTimer::timeout, this, [this]()
	{
		if (!isVisible())
			return;

		// The preset can be attached while the level is still opening.
		if (m_levelEdit.available != IsLevelEditable())
		{
			RefreshLevelSettings();
			m_pPropertyTree->revertNoninterrupting();
		}
		else if (RefreshReflectionStatus())
			m_pPropertyTree->revertNoninterrupting();
		// Code Modification - GI Selector: A console selection of the GI changes which controls apply, so redraw the panel.
		else if (m_controller.GetEditor().GetTimeOfDay()->GetSessionGISelection() != m_sessionGISelection)
		{
			m_sessionGISelection = m_controller.GetEditor().GetTimeOfDay()->GetSessionGISelection();
			m_pPropertyTree->revertNoninterrupting();
		}
		// End of Code Modification - GI Selector
	});
	pStatusTimer->start(250);
	// End of Code Modification - Independent Indirect Lighting

	m_controller.signalAssetOpened.Connect(this, &CConstantsWidget::OnAssetOpened);
	m_controller.signalAssetClosed.Connect(this, &CConstantsWidget::OnAssetClosed);
	m_controller.signalLevelLoaded.Connect(this, &CConstantsWidget::OnLevelLoaded); // Code Modification - Independent Indirect Lighting
	m_controller.signalPlaybackModeChanged.Connect(this, &CConstantsWidget::OnPlaybackModeChanged);

	// Code Modification - Property Reset: Right-clicking a property label or value offers to restore that value, or every value of a
	// group, to its default or to the value last saved.
	m_controller.signalChangesDiscarded.Connect(this, &CConstantsWidget::OnChangesDiscarded);
	m_controller.signalLevelSaved.Connect(this, &CConstantsWidget::CaptureLevelSavedState);
	m_pPropertyTree->addResetSource("Reset to Default", [this](Serialization::IArchive& ar) { SerializeReference(ar, true); });
	m_pPropertyTree->addResetSource("Revert to Saved Value", [this](Serialization::IArchive& ar) { SerializeReference(ar, false); });
	// End of Code Modification - Property Reset

	if (m_controller.GetEditor().GetPreset())
	{
		// The window is opened through Window->Panels->... command
		OnAssetOpened();
	}
}

void CConstantsWidget::OnAssetOpened()
{
	auto& editor = m_controller.GetEditor();
	// Code Modification - Independent Indirect Lighting: Establish independent level and asset snapshots.
	RefreshLevelSettings();
	m_levelGISignature = editor.GetTimeOfDay()->GetLevelGIValuesSignature(); // Code Modification - GI Mode Persistence
	m_presetState.clear();
	gEnv->pSystem->GetArchiveHost()->SaveBinaryBuffer(m_presetState, Serialization::SStruct(editor.GetPreset()->GetConstants()));
	// End of Code Modification - Independent Indirect Lighting
	m_pPropertyTree->attach(Serialization::SStruct(editor.GetPreset()->GetConstants()));
	RestoreTreeState(editor, m_pPropertyTree, "ConstantsTree");

	// Code Modification - Property Reset: An opened preset (also after Discard Changes) matches its file. The level part is kept
	// across preset switches, because switching presets does not save the level.
	CapturePresetSavedState();
	if (!m_savedState.levelValid)
		CaptureLevelSavedState();
	ObserveAsset(editor.GetAssetBeingEdited());
	// End of Code Modification - Property Reset
}

// Code Modification - Property Reset: Reference states for the row context menu and Discard Changes.
std::vector<ICVar*> CConstantsWidget::GetPanelConsoleVariables()
{
	// The panel's GI tuning controls edit these console variables, which the level saves with its GI mode.
	std::vector<ICVar*> variables;
	if (!gEnv->pConsole)
		return variables;
	static const char* const s_prefixes[] = { "e_ti_ProbeGI_", "e_ti_SRC_", "e_ti_SurfelGI_" };
	const char* names[512];
	for (const char* szPrefix : s_prefixes)
	{
		const size_t count = gEnv->pConsole->GetSortedVars(names, CRY_ARRAY_COUNT(names), szPrefix, 1);
		for (size_t i = 0; i < count; ++i)
		{
			if (ICVar* const pCVar = gEnv->pConsole->GetCVar(names[i]))
				variables.push_back(pCVar);
		}
	}
	return variables;
}

void CConstantsWidget::CapturePresetSavedState()
{
	const auto* pPreset = m_controller.GetEditor().GetPreset();
	m_savedState.presetValid = pPreset != nullptr;
	m_savedState.preset.clear();
	if (pPreset)
		gEnv->pSystem->GetArchiveHost()->SaveBinaryBuffer(m_savedState.preset, Serialization::SStruct(const_cast<ITimeOfDay::IPreset*>(pPreset)->GetConstants()));
}

void CConstantsWidget::CaptureLevelSavedState()
{
	ITimeOfDay* const pTimeOfDay = m_controller.GetEditor().GetTimeOfDay();
	const auto* pLevel = pTimeOfDay->GetLevelIndirectLighting();
	m_savedState.hasLevel = pLevel != nullptr;
	m_savedState.level = pLevel ? *pLevel : ITimeOfDay::SLevelIndirectLighting();
	m_savedState.console.clear();
	for (ICVar* pCVar : GetPanelConsoleVariables())
		m_savedState.console[pCVar->GetName()] = pCVar->GetString();
	m_savedState.levelValid = true;
}

void CConstantsWidget::ObserveAsset(CAsset* pAsset)
{
	if (m_pObservedAsset == pAsset)
		return;
	if (m_pObservedAsset)
		m_pObservedAsset->signalChanged.DisconnectObject(this);
	m_pObservedAsset = pAsset;
	if (m_pObservedAsset)
		m_pObservedAsset->signalChanged.Connect(this, &CConstantsWidget::OnObservedAssetChanged);
}

void CConstantsWidget::OnObservedAssetChanged(CAsset& asset, int changeFlags)
{
	// The asset leaves the modified state when its file is written (or reloaded), so the preset matches the file again.
	if ((changeFlags & eAssetChangeFlags_Modified) && !asset.IsModified())
		CapturePresetSavedState();
}

void CConstantsWidget::OnChangesDiscarded()
{
	if (!m_savedState.levelValid)
		return;
	ITimeOfDay* const pTimeOfDay = m_controller.GetEditor().GetTimeOfDay();
	const auto* pCurrent = pTimeOfDay->GetLevelIndirectLighting();
	const bool levelChanged = (pCurrent != nullptr) != m_savedState.hasLevel
		|| (pCurrent && m_savedState.hasLevel && !(*pCurrent == m_savedState.level));
	if (levelChanged)
		pTimeOfDay->SetLevelIndirectLighting(m_savedState.hasLevel ? &m_savedState.level : nullptr);
	for (const auto& saved : m_savedState.console)
	{
		ICVar* const pCVar = gEnv->pConsole ? gEnv->pConsole->GetCVar(saved.first.c_str()) : nullptr;
		if (pCVar && strcmp(pCVar->GetString(), saved.second.c_str()) != 0)
			pCVar->Set(saved.second.c_str());
	}
	// Code Modification - Engine Default Values: Rows that opted in end on their engine default, not on the saved value. Console rows
	// are set by name; other rows write their default into the level settings, which are applied here.
	RefreshLevelSettings();
	if (pTimeOfDay->ApplyEngineDefaultRows(&m_levelEdit) && m_levelEdit.available)
		pTimeOfDay->SetLevelIndirectLighting(&m_levelEdit.settings);
	// End of Code Modification - Engine Default Values
	// The values now match the saved level, so they are not new edits.
	m_levelGISignature = pTimeOfDay->GetLevelGIValuesSignature();
	pTimeOfDay->ConstantsChanged();
	RefreshLevelSettings();
}

void CConstantsWidget::SerializeReference(Serialization::IArchive& ar, bool defaults)
{
	auto& editor = m_controller.GetEditor();
	ITimeOfDay::IPreset* const pPreset = editor.GetPreset();
	if (!pPreset || (!defaults && !m_savedState.presetValid))
		return;

	// The reference is written into the live objects only for the duration of this output pass and restored right after it.
	// Nothing reads them in between: the engine applies constants only on ConstantsChanged, and console values are supplied
	// through consoleValueSource instead of being set.
	ITimeOfDay* const pTimeOfDay = editor.GetTimeOfDay();
	auto* const pArchiveHost = gEnv->pSystem->GetArchiveHost();
	ITimeOfDay::IConstants& constants = pPreset->GetConstants();
	DynArray<char> liveConstants;
	pArchiveHost->SaveBinaryBuffer(liveConstants, Serialization::SStruct(constants));
	const ITimeOfDay::SLevelIndirectLightingEdit liveEdit = m_levelEdit;

	if (defaults)
	{
		constants.Reset();
		m_levelEdit.settings = pTimeOfDay->GetInheritedLevelIndirectLighting();
		m_levelEdit.consoleValueSource = [pTimeOfDay](const char* szName, string& value)
		{
			if (const char* szDefault = pTimeOfDay->GetLevelGIDefaultValue(szName))
			{
				value = szDefault;
				return true;
			}
			// Debug views are not saved with the level, and their registered default is off.
			const size_t length = strlen(szName);
			if (length > 6 && stricmp(szName + length - 6, "_Debug") == 0)
			{
				value = "0";
				return true;
			}
			return false;
		};
	}
	else
	{
		pArchiveHost->LoadBinaryBuffer(Serialization::SStruct(constants), m_savedState.preset.data(), m_savedState.preset.size());
		if (m_savedState.levelValid)
		{
			m_levelEdit.settings = m_savedState.hasLevel ? m_savedState.level : pTimeOfDay->GetInheritedLevelIndirectLighting();
			m_levelEdit.consoleValueSource = [this](const char* szName, string& value)
			{
				const auto it = m_savedState.console.find(szName);
				if (it == m_savedState.console.end())
					return false;
				value = it->second;
				return true;
			};
		}
		else
		{
			// Without a level snapshot only the preset values can be compared.
			m_levelEdit.consoleValueSource = [](const char*, string&) { return false; };
		}
	}
	m_levelEdit.inheritedVoxelCloudShadows = constants.GetTotalIlluminationAdvParams().volumetricCloudShadows;

	const Serialization::SStruct referenceSerializer(constants);
	referenceSerializer(ar);

	pArchiveHost->LoadBinaryBuffer(Serialization::SStruct(constants), liveConstants.data(), liveConstants.size());
	m_levelEdit = liveEdit;
}
// End of Code Modification - Property Reset

// Code Modification - Independent Indirect Lighting: Detach the archive before the widget-owned context is destroyed.
CConstantsWidget::~CConstantsWidget()
{
	m_controller.signalLevelLoaded.DisconnectObject(this);
	// Code Modification - Property Reset: The reset sources call back into this widget.
	m_controller.signalChangesDiscarded.DisconnectObject(this);
	m_controller.signalLevelSaved.DisconnectObject(this);
	m_pPropertyTree->clearResetSources();
	ObserveAsset(nullptr);
	// End of Code Modification - Property Reset
	m_pPropertyTree->setArchiveContext(nullptr);
}

void CConstantsWidget::OnAssetClosed()
{
	// Code Modification - Property Reset: The closed asset may be removed, and its saved preset no longer applies.
	ObserveAsset(nullptr);
	m_savedState.presetValid = false;
	// End of Code Modification - Property Reset
	m_levelEdit.available = false; // Code Modification - Independent Indirect Lighting
	SaveTreeState(m_controller.GetEditor(), m_pPropertyTree, "ConstantsTree");
	m_pPropertyTree->detach();
}

// Code Modification - Independent Indirect Lighting: Refresh the draft when two levels share a preset instance.
void CConstantsWidget::OnLevelLoaded()
{
	RefreshLevelSettings();
	m_levelGISignature = m_controller.GetEditor().GetTimeOfDay()->GetLevelGIValuesSignature(); // Code Modification - GI Mode Persistence: Values just loaded are not edits.
	CaptureLevelSavedState(); // Code Modification - Property Reset: A loaded level is its own saved state.
	m_pPropertyTree->revert();
}
// End of Code Modification - Independent Indirect Lighting

void CConstantsWidget::OnBeginUndo()
{
	GetIEditor()->GetIUndoManager()->Begin();
	GetIEditor()->GetIUndoManager()->RecordUndo(new CUndoConstPropTreeCommand(m_controller.GetEditor(), this));
}

void CConstantsWidget::OnEndUndo(bool acceptUndo)
{
	if (acceptUndo)
	{
		GetIEditor()->GetIUndoManager()->Accept("Update Environment Constants");
	}
	else
	{
		GetIEditor()->GetIUndoManager()->Cancel();
	}
}

void CConstantsWidget::OnChanged()
{
	auto& editor = m_controller.GetEditor();
	ITimeOfDay* const pTimeOfDay = editor.GetTimeOfDay();
	if (!editor.GetPreset())
		return;
	bool changed = false;

	// Code Modification - Independent Indirect Lighting: Level controls apply to the open map even while another preset is displayed.
	if (m_levelEdit.available && IsLevelEditable())
	{
		const auto* pAuthored = pTimeOfDay->GetLevelIndirectLighting();
		const auto previous = pAuthored ? *pAuthored : pTimeOfDay->GetInheritedLevelIndirectLighting();
		if (!(previous == m_levelEdit.settings))
		{
			if (previous.diffuseMode != m_levelEdit.settings.diffuseMode)
				m_levelEdit.settings.preserveLegacyFullDiffuse = false;
			if (previous.reflections != m_levelEdit.settings.reflections
				|| (m_levelEdit.settings.reflections == ITimeOfDay::EReflectionMethod::Default
					&& previous.ssDepthTrace != m_levelEdit.settings.ssDepthTrace))
				m_levelEdit.settings.preserveLegacyReflectionComposition = false;
			if (pTimeOfDay->SetLevelIndirectLighting(&m_levelEdit.settings))
			{
				changed = true;
				GetIEditor()->SetModifiedFlag();
				// Code Modification - Property Reset: Flag the open preset too, so its Discard Changes is offered for these values.
				if (auto* pAsset = editor.GetAssetBeingEdited())
					pAsset->SetModified(true);
				// End of Code Modification - Property Reset
			}
		}
		// Code Modification - GI Mode Persistence: GI mode controls edit console values that the level saves, so a change to them
		// must mark the level as modified even when the indirect lighting settings themselves are unchanged.
		const uint32 giSignature = pTimeOfDay->GetLevelGIValuesSignature();
		if (giSignature != m_levelGISignature)
		{
			m_levelGISignature = giSignature;
			if (pTimeOfDay->GetLevelIndirectLighting())
				GetIEditor()->SetModifiedFlag();
			// Code Modification - Property Reset: Same as above for the GI tuning console values.
			if (auto* pAsset = editor.GetAssetBeingEdited())
				pAsset->SetModified(true);
			// End of Code Modification - Property Reset
		}
		// End of Code Modification - GI Mode Persistence
	}
	if (editor.GetPreset() == &pTimeOfDay->GetCurrentPreset())
	{
		DynArray<char> presetState;
		gEnv->pSystem->GetArchiveHost()->SaveBinaryBuffer(presetState, Serialization::SStruct(editor.GetPreset()->GetConstants()));
		if (presetState.size() != m_presetState.size()
			|| (presetState.size() && memcmp(presetState.data(), m_presetState.data(), presetState.size()) != 0))
		{
			m_presetState.swap(presetState);
			changed = true;
			editor.GetAssetBeingEdited()->SetModified(true);
		}
	}
	if (changed)
		pTimeOfDay->ConstantsChanged();
	RefreshLevelSettings();
	m_pPropertyTree->revert();
	// End of Code Modification - Independent Indirect Lighting
}

// Code Modification - Independent Indirect Lighting: Read the level's own values on attach and after undo.
void CConstantsWidget::RefreshLevelSettings()
{
	auto& editor = m_controller.GetEditor();
	ITimeOfDay* const pTimeOfDay = editor.GetTimeOfDay();
	m_levelEdit.available = IsLevelEditable();
	if (m_levelEdit.available)
	{
		const auto* pSettings = pTimeOfDay->GetLevelIndirectLighting();
		m_levelEdit.settings = pSettings ? *pSettings : pTimeOfDay->GetInheritedLevelIndirectLighting();
		m_levelEdit.inheritedVoxelCloudShadows = pTimeOfDay->GetCurrentPreset().GetConstants().GetTotalIlluminationAdvParams().volumetricCloudShadows;
	}
	RefreshReflectionStatus();
}

bool CConstantsWidget::IsLevelEditable() const
{
	auto& editor = m_controller.GetEditor();
	const auto* pPreset = editor.GetPreset();
	return pPreset && GetIEditor()->IsDocumentReady();
}

bool CConstantsWidget::RefreshReflectionStatus()
{
	if (!m_levelEdit.available || !GetIEditor()->IsDocumentReady() || !gEnv->pConsole)
		return false;

	const auto readInt = [](const char* name, int fallback = 0)
	{
		const auto* pCVar = gEnv->pConsole->GetCVar(name);
		return pCVar ? pCVar->GetIVal() : fallback;
	};
	const int mode = readInt("e_svoTI_IntegrationMode");
	const auto method = ITimeOfDay::ResolveReflectionMethod(readInt("e_svoTI_ReflectionMethod", -1), mode);
	const bool rayTracingSelected = method == ITimeOfDay::EReflectionMethod::RayTracing;
	const auto* pDepthTrace = gEnv->pConsole->GetCVar("e_svoTI_SSDepthTrace");
	const bool depthTraceRequested = pDepthTrace && pDepthTrace->GetFVal() > 0.0f;
	const bool renderActive = readInt("e_svoTI_Apply") && readInt("e_svoTI_Active") && readInt("e_svoRender");

	ISvoRenderer::SReflectionStatus status;
	if (renderActive && (rayTracingSelected || depthTraceRequested) && gEnv->pRenderer)
	{
		if (const auto* pSvoRenderer = gEnv->pRenderer->GetISvoRenderer())
			status = pSvoRenderer->GetReflectionStatus();
	}
	const bool statusMatches = renderActive && status.method == static_cast<uint8>(method) && status.diffuseMode == mode;

	string backend;
	if (rayTracingSelected || m_levelEdit.settings.reflections == ITimeOfDay::EReflectionMethod::RayTracing)
	{
		backend = "Inactive";
		if (rayTracingSelected && renderActive)
		{
			switch (statusMatches ? status.backend : ISvoRenderer::EReflectionBackend::WarmingUp)
			{
			case ISvoRenderer::EReflectionBackend::DXR:       backend = "Hardware DXR"; break;
			case ISvoRenderer::EReflectionBackend::Software:  backend = "Software"; break;
			case ISvoRenderer::EReflectionBackend::WarmingUp: backend = "Warming up"; break;
			default:                                        backend = "Unavailable"; break;
			}
		}
	}

	const char* depthTraceText = "Off";
	if (depthTraceRequested)
	{
		const auto state = statusMatches ? status.depthTrace
			: renderActive ? ISvoRenderer::EDepthTraceState::WarmingUp : ISvoRenderer::EDepthTraceState::Unavailable;
		switch (state)
		{
		case ISvoRenderer::EDepthTraceState::Active:            depthTraceText = "Active"; break;
		case ISvoRenderer::EDepthTraceState::WaitingForHistory: depthTraceText = "Waiting for history"; break;
		case ISvoRenderer::EDepthTraceState::Unavailable:       depthTraceText = "Unavailable"; break;
		default:                                               depthTraceText = "Warming up"; break;
		}
	}
	const bool ssrEnabled = readInt("r_SSReflections") > 0;
	const char* ssrText = ssrEnabled ? "Enabled" : "Off";
	// A temporary console override can make the captured SSR value differ from the level's saved checkbox.
	if (!ssrEnabled && depthTraceRequested && readInt("e_svoTI_SSDepthTraceDisablesSSReflections")
		&& m_controller.GetEditor().GetTimeOfDay()->GetInheritedLevelIndirectLighting().ssr > 0)
	{
		const bool legacyPolicy = readInt("e_svoTI_ReflectionMethod", -1) < 0 || readInt("e_svoTI_LegacyReflectionComposition");
		if ((statusMatches && status.depthTrace == ISvoRenderer::EDepthTraceState::Active) || (legacyPolicy && renderActive && mode >= 2))
			ssrText = "Suppressed by Depth Trace";
	}
	const string screenTrace = string().Format("SSR %s / Depth Trace %s", ssrText, depthTraceText);
	const bool changed = backend != m_levelEdit.reflectionBackendStatus || screenTrace != m_levelEdit.screenTraceStatus;
	m_levelEdit.reflectionBackendStatus = backend;
	m_levelEdit.screenTraceStatus = screenTrace;
	return changed;
}
// End of Code Modification - Independent Indirect Lighting

void CConstantsWidget::OnPlaybackModeChanged(PlaybackMode newMode)
{
	m_pPropertyTree->setEnabled(newMode == PlaybackMode::Edit);
}

void CConstantsWidget::closeEvent(QCloseEvent* pEvent)
{
	pEvent->accept();

	m_controller.signalAssetOpened.DisconnectObject(this);
	m_controller.signalAssetClosed.DisconnectObject(this);
	m_controller.signalLevelLoaded.DisconnectObject(this); // Code Modification - Independent Indirect Lighting
	m_controller.signalPlaybackModeChanged.DisconnectObject(this);
	// Code Modification - Property Reset
	m_controller.signalChangesDiscarded.DisconnectObject(this);
	m_controller.signalLevelSaved.DisconnectObject(this);
	// End of Code Modification - Property Reset
}
