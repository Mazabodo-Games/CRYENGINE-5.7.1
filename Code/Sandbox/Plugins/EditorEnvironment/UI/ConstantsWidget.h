// Copyright 2019-2021 Crytek GmbH / Crytek Group. All rights reserved.

#pragma once

#include <QWidget>
#include <Cry3DEngine/ITimeOfDay.h>
#include <CrySerialization/IArchive.h>

enum class PlaybackMode;

class CController;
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
	// Code Modification - Independent Indirect Lighting: The property tree edits a draft before committing to the level.
	void         OnLevelLoaded();
	void         RefreshLevelSettings();
	bool         IsLevelEditable() const;
	bool         RefreshReflectionStatus();
	ITimeOfDay::SLevelIndirectLightingEdit m_levelEdit;
	Serialization::SContext m_levelEditContext;
	DynArray<char> m_presetState;
	// End of Code Modification - Independent Indirect Lighting

	CController&         m_controller;
	QPropertyTreeLegacy* m_pPropertyTree;
};
