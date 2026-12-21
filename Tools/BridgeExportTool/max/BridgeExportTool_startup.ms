-- Copyright 2026 Mazabodo. Custom addition to CRYENGINE 5.7.1, shared with the CRYENGINE community.
-- Anyone interested is welcome to use and improve it.

-- Bridge Export Tool: 3ds Max 2022-2024 startup script.
-- Copied to <user scripts>\startup by Install_BridgeExportTool.ps1. It points Python at the tool folder,
-- registers the action and adds it to a main menu and the viewport quad menu (Max 2025+ menus use a
-- different API and are not handled here).

global BridgeExportTool_Root = @"F:\Daily_Life_With_Yuzuha Project Files\Project Tools\_CPP\5.7.1\Bridge Export Tool"

python.Execute ("import sys\n" + \
    "for p in (r'" + BridgeExportTool_Root + "\\max', r'" + BridgeExportTool_Root + "'):\n" + \
    "    if p not in sys.path: sys.path.insert(0, p)\n")

macroScript BridgeExportTool category:"Bridge Export Tool" buttonText:"Bridge Export Tool" tooltip:"Send props to the CRYENGINE Sandbox"
(
    python.Execute "import bridge_export_tool; bridge_export_tool.show_window()"
)

fn BridgeExportTool_AddMenus =
(
    -- Main menu: one "Bridge Export Tool" menu with the window action. Max saves menus between sessions,
    -- so it is created only once.
    if (menuMan.findMenu "Bridge Export Tool") == undefined do
    (
        local menu = menuMan.createMenu "Bridge Export Tool"
        menu.addItem (menuMan.createActionItem "BridgeExportTool" "Bridge Export Tool") -1
        local mainBar = menuMan.getMainMenuBar()
        mainBar.addItem (menuMan.createSubMenuItem "Bridge Export Tool" menu) -1
    )

    -- Viewport right-click quad menu, first quadrant, unless already there.
    local quad = menuMan.getViewportRightClickMenu #nonePressed
    if quad != undefined do
    (
        local quadMenu = quad.getMenu 1
        local found = false
        for i = 1 to quadMenu.numItems() do
            if (quadMenu.getItem i).getTitle() == "Bridge Export Tool" do found = true
        if not found do quadMenu.addItem (menuMan.createActionItem "BridgeExportTool" "Bridge Export Tool") -1
    )
    menuMan.updateMenuBar()
)

try (BridgeExportTool_AddMenus()) catch (format "Bridge Export Tool: menus not added (%)\n" (getCurrentException()))
