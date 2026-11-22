"""
Main Interctive console class. In fact it should be full python source code editor with capability
to execute python code in the current environment

Copyright 2001-2016 Crytek GmbH / Crytek Group. All rights reserved.
"""
import os
import sys
from CrySide import QtCore, QtWidgets
from crypy import paths
from crypy.util import jayson

import crypy.tool
from crypy.common.decorators import classproperty
from crypy.ui.multitoolwindow import MultiToolWindow
from crypy.ui.cryicon import CryIcon, SvgIcon
from console.shared import BufferType, ConsoleSettings
from console.widgets.console_output import ConsoleOutput
from console.widgets.editor_widget import ConsoleCodeEditors
from pyqode.core.api.utils import TextHelper


class DataHolder(object):

    def __setattr__(self, key, value):
        if hasattr(self, key):
            super(DataHolder, self).__setattr__(key, value)
        else:
            self.__dict__[key] = value


class RecentFilesManager(QtCore.QObject):
    """
    Manages a list of recent files. The list of files is stored in your
    application QSettings.

    """
    # : Maximum number of files kept in the list.
    max_recent_files = 15
    updated = QtCore.Signal()

    def __init__(self):
        super(RecentFilesManager, self).__init__()

    def clear(self):
        """ Clears recent files in QSettings """
        del ConsoleSettings.recent_files[:]
        self.updated.emit()

    def remove(self, filename):
        """
        Remove a file path from the list of recent files.
        :param filename: Path of the file to remove
        """
        ConsoleSettings.recent_files.remove(filename)
        self.updated.emit()

    def get_recent_files(self):
        """
        Gets the list of recent files. (files that do not exists anymore
        are automatically filtered)
        """
        ret_val = []
        # filter files, remove files that do not exist anymore
        for file_ in ConsoleSettings.recent_files:
            if file_ is not None and os.path.exists(file_):
                if os.path.ismount(file_) and \
                        sys.platform == 'win32' and not file_.endswith('\\'):
                    file_ += '\\'
                if file_ not in ret_val:
                    ret_val.append(file_)
        return ret_val

    def open_file(self, file_):
        """
        Adds a file to the list (and move it to the top of the list if the
        file already exists)

        :param file_: file path to add the list of recent files.

        """
        files = self.get_recent_files()
        try:
            files.remove(file_)
        except ValueError:
            pass
        files.insert(0, file_)
        # discard old files
        del files[self.max_recent_files:]
        ConsoleSettings.recent_files = files
        self.updated.emit()

    def last_file(self):
        """
        Returns the path to the last opened file.
        """
        files = self.get_recent_files()
        try:
            return files[0]
        except IndexError:
            return None


class Console(MultiToolWindow):
    _tool_meta = None

    def __init__(self):
        super(Console, self).__init__()

        self._actions = DataHolder()
        self._status_labels = DataHolder()
        self._actual_editor = None
        self._setup_status_bar_widgets()
        self._setup_actions()
        self._setup_menu()
        self._setup_ui()

        self.setup_recent_files_menu()
        self._on_current_tab_changed()

        # removed the "project" stuff for now
        # if ConsoleSettings.project_path:
        #     self._open_project(ConsoleSettings.project_path)
        # else:
        #     self._open_project(self.default_project_path)

        self._deferred_init()

    @classproperty
    def tool_meta(cls):
        """
        Since the Console window class is used in many different places (environments
        and on top of other standalone tools) it has its own meta data file locally
        in the lib. Here we bend to it.

        :rtype: dict
        """
        if cls._tool_meta is None:
            cls._tool_meta = crypy.tool.get_meta(os.path.dirname(__file__))
            cls._check_tool_meta_paths()
        return cls._tool_meta

    @property
    def default_project_path(self):
        return paths.get_lib()

    def _setup_status_bar_widgets(self):
        self._status_labels.filename = QtWidgets.QLabel()
        self._status_labels.encoding = QtWidgets.QLabel()
        self._status_labels.cursor_pos = QtWidgets.QLabel()
        self.statusBar().addPermanentWidget(self._status_labels.filename, 200)
        self.statusBar().addPermanentWidget(self._status_labels.encoding, 20)
        self.statusBar().addPermanentWidget(self._status_labels.cursor_pos, 20)

    def _setup_actions(self):
        self._actions.new = QtWidgets.QAction(CryIcon(
            "icons:General/File_New.ico"), '&New', self)
        self._actions.new.setShortcut('Ctrl+N')
        self._actions.new.setStatusTip('New Buffer')
        self._actions.new.triggered.connect(self._on_new)

        self._actions.open = QtWidgets.QAction(CryIcon(
            "icons:General/Folder_Open.ico"), '&Open File', self)
        self._actions.open.setShortcut('Ctrl+O')
        self._actions.open.setStatusTip('Open File')
        self._actions.open.triggered.connect(self._on_open)

        # removed the "project" stuff for now
        # self._actions.open_project = QtWidgets.QAction(CryIcon(
        #     "icons:General/Folder_Open_Tree.ico"), 'Open &Project', self)
        # self._actions.open_project.setShortcut('Ctrl+Shift+O')
        # self._actions.open_project.setStatusTip('Open Project Folder')
        # self._actions.open_project.triggered.connect(self._on_open_project)

        self._actions.save = QtWidgets.QAction(CryIcon(
            "icons:General/File_Save.ico"), '&Save', self)
        self._actions.save.setShortcut('Ctrl+S')
        self._actions.save.setStatusTip('Save File')

        self._actions.save_as = QtWidgets.QAction(CryIcon(
            "icons:General/Save_as.ico"), 'Save &As', self)
        self._actions.save_as.setShortcut('Ctrl+Shift+S')
        self._actions.save_as.setStatusTip('Save File As')
        self._actions.save_as.triggered.connect(self._on_save_as)

        self._actions.undo = QtWidgets.QAction(CryIcon(
            "icons:General/History_Undo.ico"), '&Undo', self)
        self._actions.undo.setShortcut('Ctrl+Z')
        self._actions.undo.setStatusTip('Undo')
        self._actions.undo.setEnabled(False)

        self._actions.redo = QtWidgets.QAction(CryIcon(
            "icons:General/History_Redo.ico"), '&Redo', self)
        self._actions.redo.setShortcut('Ctrl+Y')
        self._actions.redo.setStatusTip('Redo')
        self._actions.redo.setEnabled(False)

        self._actions.execute = QtWidgets.QAction(
            CryIcon("icons:Trackview/Play_Sequence.ico"), '&Execute', self)
        self._actions.execute.setShortcut('Ctrl+Enter')
        self._actions.execute.setStatusTip('Execute Tab')

        self._actions.execute_all = QtWidgets.QAction(CryIcon(
            "icons:Trackview/Rewind_Forward.ico"), '&Execute All Tabs', self)
        self._actions.execute_all.setShortcut('Ctrl+Shift+Enter')
        self._actions.execute_all.setStatusTip('Execute All Tabs')

        self._actions.execute_line = QtWidgets.QAction(CryIcon(
            "icons:Trackview/Play_Sequence_Step_Forward.ico"), '&Execute Line', self)
        self._actions.execute_line.setShortcuts(['Enter', 'Ctrl+Return'])
        self._actions.execute_line.setStatusTip('Execute Line')

        self._actions.clear_output = QtWidgets.QAction(CryIcon(
            "icons:Designer/Designer_Remove.ico"), '&Clear Output', self)
        self._actions.clear_output.setShortcut('Ctrl+Shift+C')
        self._actions.clear_output.setStatusTip('Clear Output')

        self._actions.toggle_echo = QtWidgets.QAction(CryIcon(
            "icons:ObjectTypes/Console_Commands.ico"), '&Toggle Command Echo', self)
        self._actions.toggle_echo.setCheckable(True)
        self._actions.toggle_echo.setStatusTip('Toggle command echo in Output window')
        self._actions.toggle_echo.setChecked(True)

        self._actions.close_tab = QtWidgets.QAction(CryIcon(
            'icons:Designer/Designer_Remove.ico'), 'Close Current', self)
        self._actions.close_tab.setShortcut('Ctrl+W')
        self._actions.next_tab = QtWidgets.QAction(CryIcon(
            'icons:General/Arrow_Right.ico'), 'Select Next', self)
        self._actions.next_tab.setShortcut('Ctrl+Tab')
        self._actions.prev_tab = QtWidgets.QAction(CryIcon(
            'icons:General/Arrow_Left.ico'), 'Select Previous', self)
        self._actions.prev_tab.setShortcut('Ctrl+Shift+Tab')

    def _setup_menu(self):
        menu_bar = self.menuBar()
        add_file_action = menu_bar.file_menu.addAction
        add_file_action(self._actions.new)
        add_file_action(self._actions.open)
        add_file_action(self._actions.save)
        add_file_action(self._actions.save_as)
        add_file_action(self._actions.save_as)
        add_file_action(self._actions.close_tab)
        add_file_action(self._actions.next_tab)
        add_file_action(self._actions.prev_tab)

        # removed the "project" stuff for now
        # add_file_action(self._actions.open_project)

        self._menu_edit = menu_bar.addMenu("&Edit")

        exec_menu = menu_bar.addMenu("&Execute")
        exec_menu.addAction(self._actions.execute)
        exec_menu.addAction(self._actions.execute_all)
        exec_menu.addAction(self._actions.execute_line)

        output_menu = menu_bar.addMenu("&Output")
        output_menu.addAction(self._actions.clear_output)
        output_menu.addAction(self._actions.toggle_echo)

    def _setup_ui(self):
        # removed the "project" stuff and extra widgets for now
        # from pyqode.core.widgets.outline import OutlineTreeWidget
        # from console.widgets import PythonTreeView, FileList, BufferList

        # self.outline = OutlineTreeWidget()
        # self.file_list = FileList(self.text_editor)
        # self.buffer_list = BufferList(self.text_editor)
        # self.tree_view = PythonTreeView()
        # self.tree_view.activated.connect(self.on_treeview_activated)

        # self._register_window(self.outline, "Outline")
        # self._register_window(self.file_list, "File List")
        # self._register_window(self.buffer_list, "Buffers")
        # self._register_window(self.tree_view, "Tree View")
        # self._tool_bar.addAction(self._actions.open_project)

        self.console_output = ConsoleOutput(self)
        self._actions.clear_output.triggered.connect(self.console_output.clear)
        self._actions.toggle_echo.toggled.connect(self.console_output.echo_commands)

        self.text_editor = ConsoleCodeEditors(self.console_output, self)

        self.text_editor.setWindowTitle("Editor")
        self.text_editor.currentChanged.connect(self._on_current_tab_changed)
        self.text_editor.editor_created.connect(self._on_editor_create)
        self._actions.execute.triggered.connect(self.text_editor.execute_current)
        self._actions.execute_all.triggered.connect(self.text_editor.execute_all)
        self._actions.execute_line.triggered.connect(self.text_editor.execute_line)

        self._register_window(self.console_output, "Console Output")
        self._register_window(self.text_editor, "Editor")
        self._tool_bar = QtWidgets.QToolBar("Default", self)
        self.addToolBar(QtCore.Qt.TopToolBarArea, self._tool_bar)

        self._tool_bar.addAction(self._actions.new)
        self._tool_bar.addAction(self._actions.open)
        self._tool_bar.addSeparator()
        self._tool_bar.addAction(self._actions.save)
        self._tool_bar.addAction(self._actions.save_as)
        self._tool_bar.addSeparator()
        self._tool_bar.addAction(self._actions.undo)
        self._tool_bar.addAction(self._actions.redo)

        self._exec_tool_bar = QtWidgets.QToolBar("Execute", self)
        self.addToolBar(QtCore.Qt.TopToolBarArea, self._exec_tool_bar)
        self._exec_tool_bar.addAction(self._actions.execute)
        self._exec_tool_bar.addAction(self._actions.execute_all)
        self._exec_tool_bar.addAction(self._actions.execute_line)

        self._output_tool_bar = QtWidgets.QToolBar("Output", self)
        self.addToolBar(QtCore.Qt.TopToolBarArea, self._output_tool_bar)
        self._output_tool_bar.addAction(self._actions.clear_output)
        self._output_tool_bar.addAction(self._actions.toggle_echo)

        self._actions.next_tab.triggered.connect(self.text_editor.next)
        self._actions.prev_tab.triggered.connect(self.text_editor.previous)
        self._actions.close_tab.triggered.connect(self.text_editor.close_current)

        self._actions.save.triggered.connect(self.text_editor.save_current)

    def setup_recent_files_menu(self):
        """ Setup the recent files menu and manager """
        from pyqode.core.widgets.menu_recents import MenuRecentFiles

        self.recent_files_manager = RecentFilesManager()
        self.menu_recents = MenuRecentFiles(self.menuBar().file_menu, title='&Recent Files', recent_files_manager=self.recent_files_manager)
        self.menu_recents.open_requested.connect(self._open_file)
        self.menuBar().file_menu.addMenu(self.menu_recents)

    @QtCore.Slot()
    def _on_editor_create(self, widget):
        if widget.type == BufferType.File:
            self.recent_files_manager.open_file(widget.real_file_path)
            self.menu_recents.update_actions()

    @QtCore.Slot(str)
    def on_tool_visibility_changed(self, widget, visibility):
        for x in self.actions:
            if x.data() == widget and x.isChecked() != visibility:
                x.setChecked(visibility)
                break

    @QtCore.Slot(str)
    def on_treeview_activated(self, index):
        path = self.tree_view.filePath(index)
        if os.path.isfile(path):
            self._open_file(path)

    # removed the "project" stuff for now
    # @QtCore.Slot()
    # def _on_open_project(self):
    #     folder_name = QtWidgets.QFileDialog.getExistingDirectory(self, 'Open Project Folder')
    #     if folder_name != '':
    #         self._open_project(folder_name)
    #         ConsoleSettings.project_path = folder_name
    #
    # def _open_project(self, path):
    #     from pyqode.core.widgets.filesystem_treeview import FileSystemContextMenu
    #     self.tree_view.set_root_path(path)
    #     self.tree_view.set_context_menu(FileSystemContextMenu(self.tree_view))

    @QtCore.Slot(str)
    def _open_file(self, path):
        self.text_editor.open_file(path)

    @QtCore.Slot()
    def _on_new(self):
        self.text_editor.on_new()

    @QtCore.Slot()
    def _on_open(self):
        path = self.default_project_path
        if ConsoleSettings.project_path:
            path = ConsoleSettings.project_path
        filename, _ = QtWidgets.QFileDialog.getOpenFileName(self, 'Open File', path, "Python File (*.py)")
        if filename:
            self._open_file(filename)

    @QtCore.Slot()
    def _on_save(self):
        self.text_editor.save_current()

    @QtCore.Slot()
    def _on_save_as(self):
        self.text_editor.save_current_as()

    def _setup_mnu_edit(self, editor):
        # Replace icons
        current_actions = editor.actions()
        for action in current_actions:
            if action.iconText() == "Undo":
                action.setIcon(CryIcon("icons:General/History_Undo.ico"))
            elif action.iconText() == "Redo":
                action.setIcon(CryIcon("icons:General/History_Redo.ico"))
            elif action.iconText() == "Copy":
                action.setIcon(CryIcon("icons:General/Copy.ico"))
            elif action.iconText() == "Cut":
                action.setIcon(CryIcon("icons:General/Cut.ico"))
            elif action.iconText() == "Paste":
                action.setIcon(CryIcon("icons:General/Paste.ico"))
            elif action.iconText() == "Select all":
                action.setIcon(CryIcon(""))

        self._menu_edit.addActions(current_actions)
        self._menu_edit.addSeparator()
        for menu in editor.menus:
            self._menu_edit.addMenu(menu)

    @QtCore.Slot(QtWidgets.QWidget)
    def _on_current_tab_changed(self, _index=-1):
        editor = self.text_editor.current_editor
        if editor is None:
            return

        if self._actual_editor:
            self._actions.undo.triggered.disconnect(self._actual_editor.undo)
            self._actions.redo.triggered.disconnect(self._actual_editor.redo)
            self._actual_editor.undoAvailable.disconnect(self._actions.undo.setEnabled)
            self._actual_editor.redoAvailable.disconnect(self._actions.redo.setEnabled)
            self._actual_editor.cursorPositionChanged.disconnect(self._on_cursor_pos_changed)

        self._menu_edit.clear()
        self._menu_edit.setEnabled(editor is not None)
        self._setup_mnu_edit(editor)
        self._update_status_bar(editor)
        self._actual_editor = editor

        # removed the "project" stuff for now
        # self.outline.set_editor(editor)

        if self._actual_editor:
            self._actions.undo.triggered.connect(self._actual_editor.undo)
            self._actions.redo.triggered.connect(self._actual_editor.redo)
            self._actual_editor.undoAvailable.connect(self._actions.undo.setEnabled)
            self._actual_editor.redoAvailable.connect(self._actions.redo.setEnabled)
            self._actual_editor.cursorPositionChanged.connect(self._on_cursor_pos_changed)

    def closeEvent(self, event):
        self.text_editor.closeEvent(event)
        self.console_output.close()
        super(Console, self).closeEvent(event)

    @QtCore.Slot()
    def _on_cursor_pos_changed(self):
        if self.text_editor.currentWidget():
            l, c = TextHelper(self.text_editor.current_editor).cursor_position()
            self._status_labels.cursor_pos.setText('%d:%d' % (l + 1, c + 1))

    def _update_status_bar(self, editor=None):
        if editor is None:
            editor = self.text_editor.current_editor

        if editor:
            l, c = TextHelper(editor).cursor_position()
            self._status_labels.cursor_pos.setText('%d:%d' % (l + 1, c + 1))
            self._status_labels.encoding.setText(editor.file.encoding)
            if editor.type == BufferType.Buffer:
                self._status_labels.filename.setText("Python Buffer")
            else:
                self._status_labels.filename.setText(editor.file.path)
        else:
            self._status_labels.cursor_pos.clear()
            self._status_labels.encoding.clear()
            self._status_labels.filename.clear()

    def _focus_editor(self):
        try:
            self.text_editor.current_editor.setFocus()
        except AttributeError:
            pass

    def _deferred_init(self):
        # make sure you can write into the text field without clicking into it.
        QtCore.QTimer(self).singleShot(500, self._focus_editor)


if __name__ == '__main__':
    Console.run_standalone()
