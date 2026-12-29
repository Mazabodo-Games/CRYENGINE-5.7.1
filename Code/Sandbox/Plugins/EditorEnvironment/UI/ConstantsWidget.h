// Copyright 2019-2021 Crytek GmbH / Crytek Group. All rights reserved.

#pragma once

#include <QWidget>
#include <Cry3DEngine/ITimeOfDay.h>
#include <CrySerialization/IArchive.h>
// Property Reset
#include <map>
#include <vector>

enum class PlaybackMode;

class CAsset; // Property Reset
class CController;
struct ICVar; // Property Reset
class QPropertyTreeLegacy;

class CConstantsWidget : public QWidget
{
public:
	CConstantsWidget(CController& controller);
	~CConstantsWidget() override;
	void OnChanged();

private:
	class CUndoConstPropTreeCommand;

	virtual void closeEvent(QCloseEvent* pEvent) override;

	void         OnAssetOpened();
	void         OnAssetClosed();

	void         OnBeginUndo();
	void         OnEndUndo(bool acceptUndo);
	void         OnPlaybackModeChanged(PlaybackMode newMode);
	// Independent Indirect Lighting: The property tree edits a draft before committing to the level.
	void         OnLevelLoaded();
	void         RefreshLevelSettings();
	bool         IsLevelEditable() const;
	bool         RefreshReflectionStatus();
	ITimeOfDay::SLevelIndirectLightingEdit m_levelEdit;
	Serialization::SContext m_levelEditContext;
	DynArray<char> m_presetState;
	uint32 m_levelGISignature = 0; // GI Mode Persistence: Last seen GI tuning, to notice panel edits.
	uint32 m_sessionGISelection = 0; // GI Selector: Last seen console selection, to redraw the panel.

	// Property Reset: The state Discard Changes and Revert to Saved Value return to. The preset part follows the
	// preset file (opened or saved); the level part follows the level (loaded or saved), because the two are saved separately.
	struct SSavedState
	{
		DynArray<char>                     preset;
		bool                               presetValid = false;
		ITimeOfDay::SLevelIndirectLighting level;
		bool                               hasLevel = false;
		std::map<string, string>           console;
		bool                               levelValid = false;
	};
	void        CapturePresetSavedState();
	void        CaptureLevelSavedState();
	void        ObserveAsset(CAsset* pAsset);
	void        OnObservedAssetChanged(CAsset& asset, int changeFlags);
	void        OnChangesDiscarded();
	void        SerializeReference(Serialization::IArchive& ar, bool defaults);
	static std::vector<ICVar*> GetPanelConsoleVariables();
	SSavedState m_savedState;
	CAsset*     m_pObservedAsset = nullptr;

	CController&         m_controller;
	QPropertyTreeLegacy* m_pPropertyTree;
};
