// Copyright 2016-2021 Crytek GmbH / Crytek Group. All rights reserved.

#pragma once

#include "QtViewPane.h"
#include "IEditor.h"

class QWidget;

namespace Designer
{

class DesignerDockable : public CDockableWidget
{
public:
	DesignerDockable(QWidget* pParent = nullptr);
	~DesignerDockable();

	const char* GetPaneTitle() const { return "Designer Tool"; }
	// Code Modification - UI Menu Bar: Suppress hamburger menu.
	virtual QMenu* GetPaneMenu() const override { return IsSandboxClassicUiEnabled() ? nullptr : IPane::GetPaneMenu(); }
	// End of Code Modification - UI Menu Bar

private:
	void SetupUI();
};

}
