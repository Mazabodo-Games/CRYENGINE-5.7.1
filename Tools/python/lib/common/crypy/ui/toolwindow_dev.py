"""
Copyright 2001-2017 Crytek GmbH / Crytek Group. All rights reserved.
"""
import os
import sys

import crypy.tool
import crypy.paths
import crypy.path_iter
import crypy.ui.util
from crypy import log
from CrySide import QtWidgets
from .stylemanager import StyleManager
from crypy.util import five


QT_FOR_PYTHON_DOCS_URL = 'https://doc.qt.io/qtforpython/api.html'
CRYPY_UI_WIKI_URL = 'https://crywiki.intern.crytek.de/display/TA/crypy.ui'
CRYPY_UI_DOCS_URL = 'http://python/crypy/crypy.ui.html#module-crypy-ui'
_MSG_NO_META_FOUND = ('The proposed meta data file could not be found!:\n\n'
                      '  %s\n\nRun CADTnip anyway?')


class Icons(object):
    def __init__(self):
        self.edit = crypy.ui.CryIcon('icons:General/Edit.ico')
        self.python = crypy.ui.CryIcon('icons:General/Python.ico')
        self.folder = crypy.ui.CryIcon('icons:General/Folder.ico')
        self.new = crypy.ui.CryIcon('icons:General/File_New.ico')
        self.ui = crypy.ui.CryIcon('icons:ObjectTypes/node_flowgraph_ui.ico')
        self.docs = crypy.ui.CryIcon("icons:Tools/Go_To_Documentation.ico")


class DevMenu(QtWidgets.QMenu):
    def __init__(self, title, parent, main_instance):
        super(DevMenu, self).__init__(parent)

        self.main_instance = main_instance
        self.setTitle(title)

        self.style_menu = self.addMenu("&Styles")
        self.style_menu.aboutToShow.connect(self.build_style_menu)
        self.addSeparator()

        self.ico = Icons()

        self.addAction(self.ico.edit, '&Edit "%s" module code' %
                       self.main_instance.tool_name, self.edit_script)
        self.qt_menu = self.addMenu(self.ico.ui, 'Qt Designs')
        self.qt_menu.aboutToShow.connect(self.build_qt_menu)
        self.addAction(self.ico.edit, 'Edit Meta Data in CADTnip', self.edit_meta)
        self.addSeparator()

        self._add_bunch(self.ico.python, 'Open ', (
            ('QDialog Examples', self.show_dialog_examples),
            ('IconTool', self.show_icon_tool),
            ('Python Console', self.open_console)))

        self._add_bunch(self.ico.folder, 'Explore ', (
            ('Script Dir ...', self.explore_script),
            ('Settings Dir ...', self.explore_settings)))

        self._add_bunch(self.ico.docs, 'Goto ', (
            ('Qt for Python Docs', self.open_qt_docs_page),
            ('crypy.ui Wiki page', self.open_crypy_ui_wiki),
            ('crypy.ui Docs', self.open_crypy_ui_docs)))

    def _add_bunch(self, ico, prefix, names_funcs_tuple):
        for name, func in names_funcs_tuple:
            self.addAction(ico, prefix + name, func)
        self.addSeparator()

    def explore_settings(self):
        import crypy.file
        crypy.file.explore(crypy.paths.get_cry_appdata_local('settings'))

    def explore_script(self):
        import crypy.file
        modpath = os.path.dirname(self._get_module_path())
        crypy.file.explore(modpath)

    def build_style_menu(self):
        self.style_menu.clear()

        reload_style_action = self.style_menu.addAction("Reload")
        reload_style_action.triggered.connect(StyleManager().reload_current_style)

        self.style_menu.addSeparator()

        for name, style in five.iteritems(StyleManager().known_styles):
            style_action = self.style_menu.addAction(name)

            def on_triggered(s=name):
                StyleManager().switch_style(s)

            style_action.triggered.connect(on_triggered)
            style_action.setCheckable(True)
            style_action.setChecked(StyleManager().active_style == style)

    def edit_script(self):
        """
        Opens the python script of the current tool window for editing.
        """
        import crypy.user_apps.choice

        module_path = self._get_module_path()
        if module_path:
            if module_path.endswith('.pyc'):
                module_path = module_path[:-1]
            log.debug('editing %s' % module_path)
            crypy.user_apps.choice.call(module_path, 'code')

    def _get_main_module(self):
        return sys.modules.get(self.main_instance.__class__.__module__)

    def _get_module_path(self):
        module = self._get_main_module()

        if not module:
            log.error("Module could not be determined!")
            return
        if not hasattr(module, '__file__'):
            log.error('Module "%s" has no __file__ attribute given!' % module.__name__)
            return

        return module.__file__

    def _on_edit_ui(self):
        """
        Opens the used ui file in Qt Designer if both are found.
        """
        ui_filepath = self.sender().data()
        crypy.ui.util.edit_ui_file(ui_filepath)

    def _on_create_ui(self):
        """
        Opens the used ui file in Qt Designer if both are found.
        """
        from shutil import copy
        import crypy.file
        target_path = self.sender().data()
        uifile = crypy.paths.get_crypy('ui', 'resources', 'empty.ui')
        copy(uifile, target_path)
        crypy.file.write_enable(target_path)
        crypy.ui.util.edit_ui_file(target_path)

    def open_console(self):
        """
        Imports and runs the Interactive Python Consol in this python environment.
        """
        import console
        console.Console.run()

    def build_qt_menu(self):
        """
        Finds potential and currently available ui-filenames and makes
        menu entries for those to be created and/or edited.
        """
        self.qt_menu.clear()
        check_files, potential_uis, present_uis = set(), set(), set()
        # main_instance might be a multitoolwindow without ui_filepath
        try:
            check_files.add(self.main_instance.ui_filepath)
        except AttributeError:
            pass

        # get potential paths from found crytoolwindow_subclasses
        for subclass in crypy.ui.util.get_ui_filereader_subclasses():
            check_files.add(subclass.get_ui_filepath())

        # get paths from ui files lying around in the tools directory
        _lower_paths = set(os.path.normcase(p) for p in check_files)
        for item in crypy.path_iter.ext(os.path.dirname(self._get_module_path()), 'ui'):
            if not os.path.normcase(item.path) in _lower_paths:
                check_files.add(item.path)

        # sort ui files to be created and the ones to edit
        for uipath in check_files:
            path, base = os.path.split(uipath)
            uipath = os.path.normpath(os.path.join(path.lower(), base))
            if os.path.isfile(uipath):
                present_uis.add((base, uipath))
            else:
                potential_uis.add((base, uipath))
        # add them to the menu
        for uilist, mode, func, icon in (
                (potential_uis, 'Create', self._on_create_ui, self.ico.new),
                (present_uis, 'Edit', self._on_edit_ui, self.ico.edit)):
            for base, uipath in sorted(uilist):
                action = self.qt_menu.addAction(
                    icon, '%s .ui-file "%s"' % (mode, base), func)
                action.setData(uipath)

        if self.qt_menu.isEmpty():
            action = self.qt_menu.addAction(self.ico.new, 'No Qt Designer files handle!')
            action.setEnabled(False)

    def show_dialog_examples(self):
        path = crypy.paths.get_python_apps('Examples', 'QDialogExamples')
        crypy.paths.add_to_sys_path(path)
        import qdialog_examples
        qdialog_examples.QDialogExamples.run()

    def show_icon_tool(self):
        path = crypy.paths.get_python_apps('icontool')
        crypy.paths.add_to_sys_path(path)
        import icontool
        icontool.IconTool.run()

    def edit_meta(self):
        """
        Call CADTnip with found tool_meta.json path.
        """
        meta_path = self.main_instance.find_source_dir_file(crypy.tool.TOOL_META_FILENAME)
        meta_path, _ = crypy.tool.resolve_tool_meta_path(meta_path)
        if not os.path.isfile(meta_path):
            from crypy.util import msgbox
            msg = _MSG_NO_META_FOUND % meta_path.replace('\\', '/')
            log.error(msg)
            if msgbox.canceled(msg, 'No meta file found!', self):
                return

        path = crypy.paths.get_python_apps('cadtnip', 'CADTnip.exe')
        crypy.ui.util.start_process_detached(path, [meta_path])

    def open_qt_docs_page(self):
        import webbrowser
        webbrowser.open_new_tab(QT_FOR_PYTHON_DOCS_URL)

    def open_crypy_ui_wiki(self):
        import webbrowser
        webbrowser.open_new_tab(CRYPY_UI_WIKI_URL)

    def open_crypy_ui_docs(self):
        import webbrowser
        webbrowser.open_new_tab(CRYPY_UI_DOCS_URL)
