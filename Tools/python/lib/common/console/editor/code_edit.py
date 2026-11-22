"""
Copyright 2001-2016 Crytek GmbH / Crytek Group. All rights reserved.
"""
import os
import sys
import traceback
from CrySide import QtCore, QtWidgets, QtGui
from crypy import environment
from pyqode.core.api.code_edit import CodeEdit
from pyqode.python.managers.file import PyFileManager
from console.shared import BufferSaveData, BufferType, Executor, ConsoleSettings


class PythonCodeEditor(CodeEdit):
    """
    Extends PyCodeEditBase with a set of hardcoded modes and panels specifics
    to a python code editor widget.
    """

    # : Signal emitted when the dirty state changed
    dirty_changed = QtCore.Signal(QtWidgets.QWidget, bool)
    # : Signal emitted when title of the editor has changed
    title_updated = QtCore.Signal(QtWidgets.QWidget)

    def __init__(self, parent=None, data=None):
        """
        :param parent: Parent Qt object passed on to super class.
        :param BufferSaveData data: Data to display in the editor widget.
        """
        self.parent_tab_widget = parent
        if not data:
            data = BufferSaveData()

        self._data = data
        interpreter, args = self._get_intepreter_and_args()

        super(PythonCodeEditor, self).__init__(parent=parent, create_default_actions=True)
        self.file = PyFileManager(self)

        self.backend.start(self._get_server_file(), interpreter, args, reuse=True)
        self.setLineWrapMode(self.NoWrap)
        self.select_line_on_copy_empty = False

        self._setup_finished = False

    def _finish_setup(self):
        from pyqode.core import panels
        from pyqode.core import modes
        from pyqode.python import modes as pymodes
        from pyqode.python import panels as pypanels
        from pyqode.python.folding import PythonFoldDetector
        from pyqode.python.backend.workers import defined_names
        from pyqode.core.api.panel import Panel
        from pyqode.core.api.syntax_highlighter import ColorScheme
        from console.editor.modes import advanced_code_completion
        from console.editor.modes.editor_exec import EditorExec
        from console.editor.modes import editor_save

        # install those modes first as they are required by other modes/panels
        self.modes.append(modes.OutlineMode(defined_names))

        # panels
        #  self.panels.append(panels.SearchAndReplacePanel(),
        #                     panels.SearchAndReplacePanel.Position.BOTTOM)

        # get, init and set visibility of optional panels
        # TODO: put this to the actual menus!
        for name in 'Folding', 'LineNumber', 'Checker':
            setting = getattr(ConsoleSettings, 'panel_' + name.lower())
            if setting:
                panel_class = getattr(panels, name + 'Panel')
                panel = panel_class()
                self.panels.append(panel)
                panel.setVisible(setting)

        self.panels.append(panels.GlobalCheckerPanel(),
                           Panel.Position.RIGHT)
        self.add_separator()

        if os.path.exists(self.real_file_path):
            self.file.open(self.real_file_path)
            self.moveCursor(QtGui.QTextCursor.Start)

        # modes
        self.modes.append(EditorExec())

        # generic
        # self.modes.append(modes.ExtendedSelectionMode())
        self.modes.append(modes.CaseConverterMode())
        self.modes.append(modes.CaretLineHighlighterMode())
        self.modes.append(modes.FileWatcherMode())
        rm_mode = modes.RightMarginMode()
        rm_mode.position = 100
        self.modes.append(rm_mode)
        self.modes.append(modes.ZoomMode())
        self.modes.append(modes.SymbolMatcherMode())

        mode = advanced_code_completion.AdvancedCodeCompletionMode()
        mode.show_tooltips = True
        self.modes.append(mode)

        self.modes.append(modes.OccurrencesHighlighterMode())
        self.modes.append(modes.SmartBackSpaceMode())
        # python specifics
        self.modes.append(pymodes.PyAutoIndentMode())
        self.modes.append(pymodes.PyAutoCompleteMode())
        self.modes.append(pymodes.PyFlakesChecker())
        self.modes.append(pymodes.PEP8CheckerMode())
        self.modes.append(pymodes.CalltipsMode())
        self.modes.append(pymodes.PyIndenterMode())
        self.modes.append(pymodes.GoToAssignmentsMode())

        if self._data.type == BufferType.Buffer:
            self.modes.append(editor_save.EditorSave(self.real_file_path))

        self.modes.append(pymodes.CommentsMode())
        self.modes.append(pymodes.PythonSH(
            self.document(), color_scheme=ColorScheme("qt")))

        self.syntax_highlighter.fold_detector = PythonFoldDetector()
        self.panels.append(pypanels.QuickDocPanel(), Panel.Position.BOTTOM)
        self.panels.append(panels.EncodingPanel(), Panel.Position.TOP)
        self.panels.append(panels.ReadOnlyPanel(), Panel.Position.TOP)

        self.actionExecute = QtWidgets.QAction('&Execute', self)
        self.actionExecute.setShortcut('Ctrl+Enter')
        self.actionExecute.setStatusTip('Execute Tab')
        self.actionExecute.triggered.connect(self.execute_whole)

        self.actionExecuteLine = QtWidgets.QAction('&Execute Line', self)
        self.actionExecuteLine.setShortcut('Enter')
        self.actionExecuteLine.setStatusTip('Execute Line')
        self.actionExecuteLine.triggered.connect(self.execute_line)

        self.syntax_highlighter.color_scheme = ColorScheme('darcula')

        for direction, func in [('Up', self.move_lines_up), ('Down', self.move_lines_down)]:
            action = QtWidgets.QAction('Move Lines %s' % direction, self)
            action.setShortcut('Ctrl+Shift+%s' % direction)
            action.triggered.connect(func)
            self.add_action(action)

        self._setup_finished = True

    @staticmethod
    def _get_server_file():
        return os.path.join(os.path.dirname(__file__), 'backend', 'server.py')

    @staticmethod
    def _get_intepreter_and_args():
        interpreter = "\"%s\"" % environment.python_interpreter()
        args = ["-s"] + sys.path
        return interpreter, args

    def save(self, path=None):
        if self.type == BufferType.Buffer:
            self.save_as()
        else:
            if not path:
                path = self.file.path
            self.file.save(path)
            if self.file.path != path:
                self.file.open(path)
            self._emit_dirty_changed(False)
        return True

    def save_as(self):
        save_file_name, _ = QtWidgets.QFileDialog.getSaveFileName(self, 'Save file as', "", "Python File (*.py)")
        # first step was to save buffer to file, but now we have to change editor mode to file instead of buffer.
        if not save_file_name:
            return
        if self.type == BufferType.Buffer and os.path.exists(self.real_file_path):
            os.remove(self.real_file_path)

        self._data.name = save_file_name

        from console.editor.modes import editor_save
        if self._data.type == BufferType.Buffer:
            self._data.type = BufferType.File
            self.modes.remove(editor_save.EditorSave)
            self.title_updated.emit(self)

        self.save(save_file_name)

    def _reset_stylesheet(self):
        """ Resets stylesheet"""
        self.setStyleSheet('.PythonCodeEditor { font-family: "%s"; font-size: %dpt; }'
                           % (self._font_family, self._font_size + self._zoom_level))
        self.repaint()

    @property
    def serialized_data(self):
        return self._data

    @property
    def type(self):
        """
        Type of content of a editor.

        :rtype: BufferType
        """
        return self._data.type

    @property
    def guid(self):
        """
        Document guid

        :rtype: str
        """
        return self._data.guid

    @property
    def real_file_path(self):
        """
        For normal files, it returns path to dhe file on a dic,
        For Python Buffers it returns path to backup file where things are saved to.

        :rtype: str
        """
        if self._data.type == BufferType.Buffer:
            return os.path.join(self.parent_tab_widget.config_storage, "%s.py" % self._data.guid)
        else:
            return self._data.name

    @property
    def display_name(self):
        """
        Display name for current editor document

        :rtype: str
        """
        if self._data.type == BufferType.Buffer:
            return self._data.name
        else:
            return os.path.basename(self._data.name)

    @display_name.setter
    def display_name(self, value):
        """
        Display name for current editor document

        :rtype: str
        """
        if self._data.type == BufferType.Buffer:
            self._data.name = value
            self.title_updated.emit(self)

    @property
    def menus(self):
        return self._menus

    def execute_line(self):
        cursor = self.textCursor()
        if cursor.selectedText():
            self._execute(cursor.selection().toPlainText())
        else:
            self._execute(cursor.block().text().strip())

    def execute_whole(self):
        self._execute(self.toPlainText())

    def _execute(self, code):
        """
        Fix to not print traceback from this very code here.
        """
        try:
            Executor().execute(code)
        except Exception:
            err_type, err_value, tb_obj = sys.exc_info()

            tb_listing = traceback.format_exception(err_type, err_value, tb_obj)
            if len(tb_listing) > 5:
                tb_listing = [tb_listing[0]] + tb_listing[4:]
            else:
                tb_listing = [tb_listing[-1]]
            sys.stderr.write(''.join(tb_listing))

    @property
    def dirty(self):
        if not self.file.path:
            return False  # for not saved tabs not check dirty
        return self.document().isModified()

    def clone(self):
        return None

    def __repr__(self):
        return 'PythonCodeEditor(path=%r)' % self.file.path

    def _emit_dirty_changed(self, state):
        self.dirty_changed.emit(self, state)

    def move_lines_down(self):
        self._move_lines(True)

    def move_lines_up(self):
        self._move_lines(False)

    @QtCore.Slot()
    def _move_lines(self, move_down=True):
        from pyqode.core.api.utils import TextHelper
        amount = [-1, 1][move_down]

        th = TextHelper(self)
        this_range = th.selection_range()
        if this_range[0] == 0 and not move_down:
            return
        if this_range[1] == self.blockCount() - 1 and move_down:
            return

        # get selected, remove
        th.select_lines(*this_range)
        cursor = self.textCursor()
        cursor.beginEditBlock()
        sel = cursor.selectedText()
        cursor.removeSelectedText()

        # move cursor
        nr = th.current_line_nbr()
        new_nr = nr + amount
        self.setTextCursor(th._move_cursor_to(new_nr))

        # check line contents
        tomove = th.current_line_text()
        if tomove:
            th.select_whole_line(new_nr)
            cursor = self.textCursor()
            cursor.removeSelectedText()
            th.set_line_text(nr, tomove)
            self.setTextCursor(th._move_cursor_to(new_nr))

        # insert original, wrap up
        th.insert_text(sel)
        th.select_lines(this_range[0] + amount, this_range[1] + amount)
        cursor.endEditBlock()

    def showEvent(self, event):
        if not self._setup_finished:
            self._setup_finished = True
            QtCore.QTimer(self).singleShot(250, self._finish_setup)
        super(PythonCodeEditor, self).showEvent(event)

    def setPlainText(self, txt, mimetype='text/x-python', encoding='utf-8'):
        """
        Extends QCodeEdit.setPlainText to allow user to setPlainText without
        mimetype (since the python syntax highlighter does not use it).
        """
        try:
            self.syntax_highlighter.docstrings[:] = []
            self.syntax_highlighter.import_statements[:] = []
        except AttributeError:
            pass
        super(PythonCodeEditor, self).setPlainText(txt, mimetype, encoding)


def _debug_test_editor():
    import hashlib
    # import console
    from crypy import paths

    class Demo(QtWidgets.QMainWindow):
        def __init__(self):
            super(Demo, self).__init__()

            self.config_storage = os.path.join(
                paths.get_cry_appdata_local("PyConsole"),
                hashlib.sha1(environment.host_name()).hexdigest())
            paths.create_if_not_exists(self.config_storage)

            w = QtWidgets.QWidget(self)
            self.setCentralWidget(w)
            layout = QtWidgets.QVBoxLayout(w)
            w.setLayout(layout)

            self.pce = PythonCodeEditor(self)
            layout.addWidget(self.pce)

    app = QtWidgets.QApplication([])
    win = Demo()
    # console.Console.run()
    win.show()
    app.exec_()


if __name__ == '__main__':
    _debug_test_editor()
