// Copyright 2017-2021 Crytek GmbH / Crytek Group. All rights reserved.

#include "StdAfx.h"
#include "MenuBarUpdater.h"
#include "AbstractMenu.h"
#include "MenuWidgetBuilders.h"

#include <QMenuBar>
#include <QMenu>
#include <QStringList>

// Code Modification - UI Menu Bar: Populate the bar immediately and keep it synchronized with later editor menu registrations.
CMenuBarUpdater::CMenuBarUpdater(CAbstractMenu* pAbstractMenu, QMenuBar* pMenuBar, const std::vector<const char*>& excludedMenus)
	: m_pAbstractMenu(pAbstractMenu)
	, m_pMenuBar(pMenuBar)
{
	for (const char* szTitle : excludedMenus)
	{
		m_excludedTitles.push_back(QLatin1String(szTitle));
	}

	pAbstractMenu->signalActionAdded.Connect([this]() { Rebuild(); }, GetId());
	pAbstractMenu->signalMenuAdded.Connect([this](CAbstractMenu*) { Rebuild(); }, GetId());
	Rebuild();
}

void CMenuBarUpdater::Rebuild()
{
	// Rebuilds create new submenus; retire the old ones without deleting shared command actions.
	const auto oldMenus = m_pMenuBar->findChildren<QMenu*>(QString(), Qt::FindDirectChildrenOnly);
	for (QMenu* pMenu : oldMenus)
	{
		m_pMenuBar->removeAction(pMenu->menuAction());
		pMenu->deleteLater();
	}

	m_pAbstractMenu->Build(MenuWidgetBuilders::CMenuBarBuilder(m_pMenuBar));
	for (QAction* pAction : m_pMenuBar->actions())
	{
		QString title = pAction->text();
		title.remove(QChar('&'));
		if (pAction->menu() && m_excludedTitles.contains(title, Qt::CaseInsensitive))
		{
			m_pMenuBar->removeAction(pAction);
			pAction->menu()->deleteLater();
		}
	}
}

CMenuBarUpdater::~CMenuBarUpdater()
{
	m_pAbstractMenu->signalMenuAdded.DisconnectById(GetId());
	m_pAbstractMenu->signalActionAdded.DisconnectById(GetId());
}
// End of Code Modification - UI Menu Bar

CMenuUpdater::CMenuUpdater(CAbstractMenu* pAbstractMenu, QMenu* pMenu) : m_pAbstractMenu(pAbstractMenu)
{
	auto rebuild = [pAbstractMenu, pMenu]()
	{
		pMenu->clear();
		pAbstractMenu->Build(MenuWidgetBuilders::CMenuBuilder(pMenu));
	};

	pAbstractMenu->signalActionAdded.Connect(rebuild, GetId());
	pAbstractMenu->signalMenuAdded.Connect([rebuild](CAbstractMenu*) { rebuild(); }, GetId());
}

CMenuUpdater::~CMenuUpdater()
{
	m_pAbstractMenu->signalMenuAdded.DisconnectById(GetId());
	m_pAbstractMenu->signalActionAdded.DisconnectById(GetId());
}

// Code Modification - UI Menu Bar: Stop rebuilding the hidden pane menu once its actions are presented in the classic bar.
void CMenuUpdater::UseMenuBar(QMenuBar* pMenuBar, const std::vector<const char*>& excludedMenus)
{
	m_pAbstractMenu->signalMenuAdded.DisconnectById(GetId());
	m_pAbstractMenu->signalActionAdded.DisconnectById(GetId());
	m_pMenuBarUpdater = std::make_unique<CMenuBarUpdater>(m_pAbstractMenu, pMenuBar, excludedMenus);
}
// End of Code Modification - UI Menu Bar
