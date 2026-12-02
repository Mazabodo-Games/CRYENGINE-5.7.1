// Copyright 2015-2021 Crytek GmbH / Crytek Group. All rights reserved.

#pragma once

#include "Controller.h"
#include <AssetSystem/AssetEditor.h>
#include <IEditor.h>

#include <Cry3DEngine/ITimeOfDay.h>

// Code Modification - UI Menu Bar: CEnvironmentEditor now listens for level load events so it can
// auto-open the .env asset that the newly loaded map is using.
class CEnvironmentEditor : public CAssetEditor, public IEditorNotifyListener
// End of Code Modification - UI Menu Bar
{
	Q_OBJECT
public:
	CEnvironmentEditor();
	virtual ~CEnvironmentEditor();

	ITimeOfDay::IPreset* GetPreset() const;
	string               GetPresetFileName() const;
	static ITimeOfDay*   GetTimeOfDay();

private:
	void                                          RegisterActions();
	bool                                          OnUndo()                       { return false; }
	bool                                          OnRedo()                       { return false; }

	virtual const char*                           GetEditorName() const override { return "Environment Editor"; }

	virtual std::unique_ptr<IAssetEditingSession> CreateEditingSession() override;
	virtual bool                                  OnOpenAsset(CAsset* pAsset) override;
	virtual void                                  OnCloseAsset() override;
	virtual void                                  OnDiscardAssetChanges(CEditableAsset& editAsset) override;
	virtual void                                  OnInitialize() override;
	virtual void                                  OnCreateDefaultLayout(CDockableContainer* pSender, QWidget* pAssetBrowser) override;
	virtual void                                  OnFocus() override;

	// Code Modification - UI Menu Bar: Handles level load notifications to auto-open the map's .env.
	virtual void                                  OnEditorNotifyEvent(EEditorNotifyEvent event) override;
	// End of Code Modification - UI Menu Bar

	void                                          TryOpenCurrentLevelPreset();

private:
	ITimeOfDay::IPreset* m_pPreset;
	string               m_presetFileName;
	CController          m_controller;
};
