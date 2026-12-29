// Copyright 2017-2021 Crytek GmbH / Crytek Group. All rights reserved.

#pragma once

#include <QStringList>
#include <memory>
#include <vector>

class CAbstractMenu;

class QMenuBar;
class QMenu;

class CMenuBarUpdater
{
public:
	// UI Menu Bar: Use one updater for full and filtered classic bars.
	CMenuBarUpdater(CAbstractMenu* pAbstractMenu, QMenuBar* pMenuBar, const std::vector<const char*>& excludedMenus);
	~CMenuBarUpdater();
	void Rebuild();

private:
	uintptr_t GetId() const { return (uintptr_t)this; }

private:
	CAbstractMenu* const m_pAbstractMenu;
	// UI Menu Bar: Retain filter titles for explicit refreshes and signal callbacks.
	QMenuBar* const m_pMenuBar;
	QStringList     m_excludedTitles;
};

class CMenuUpdater
{
public:
	CMenuUpdater(CAbstractMenu* pAbstractMenu, QMenu* pMenu);
	~CMenuUpdater();

	// UI Menu Bar: Switch the existing updater to the visible menu without changing editor plugin layouts.
	void UseMenuBar(QMenuBar* pMenuBar, const std::vector<const char*>& excludedMenus);
	CMenuBarUpdater* GetMenuBarUpdater() const { return m_pMenuBarUpdater.get(); }

private:
	uintptr_t GetId() const { return (uintptr_t)this; }

private:
	CAbstractMenu* const m_pAbstractMenu;
	// UI Menu Bar: Scope the classic updater to the same abstract menu lifetime.
	std::unique_ptr<CMenuBarUpdater> m_pMenuBarUpdater;
};
