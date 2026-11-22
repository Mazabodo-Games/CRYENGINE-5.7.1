"""
This module contains the splittable tab widget API

Copyright 2001-2016 Crytek GmbH / Crytek Group. All rights reserved.
"""
import os
import sys
import hashlib
import traceback

from crypy import log
from CrySide import QtCore, QtGui, QtWidgets
from crypy import paths, environment

from console.editor.code_edit import PythonCodeEditor
from console.shared import BufferSaveData, BufferType, ConsoleSettings
from pyqode.core.widgets.draggable_tab_bar import DraggableTabBar


class NoScrollTabBar(DraggableTabBar):
    tab_renamed = QtCore.Signal(QtWidgets.QWidget, str)

    def wheelEvent(self, _event):  # just do nothing on wheel here...
        return

    def mouseDoubleClickEvent(self, event):
        if event.button() == QtCore.Qt.LeftButton:
            index = self.tabAt(event.pos())
            text, ok = QtWidgets.QInputDialog.getText(self, "Set Tab Name", "Set Tab Name", text=self.tabText(index))
            if ok:
                self.parent().widget(index).display_name = text
            event.accept()


class ConsoleCodeEditors(QtWidgets.QTabWidget):
    _config_file_name = "config"
    _config_file_ext = ".json"

    tab_closed = QtCore.Signal(QtWidgets.QWidget)
    tab_renamed = QtCore.Signal(QtWidgets.QWidget, str)
    editor_created = QtCore.Signal(QtWidgets.QWidget)

    def __init__(self, console, parent=None):
        super(ConsoleCodeEditors, self).__init__(parent)
        self.console = console
        self.config_host_name = environment.host_name().encode('utf8')
        self.config_storage = os.path.join(
            paths.get_cry_appdata_local("PyConsole"),
            hashlib.sha1(self.config_host_name).hexdigest())
        paths.create_if_not_exists(self.config_storage)
        self.config_path = os.path.join(self.config_storage, self._config_file_name + self._config_file_ext)

        tab_bar = NoScrollTabBar(self)
        tab_bar.setContextMenuPolicy(QtCore.Qt.CustomContextMenu)
        tab_bar.customContextMenuRequested.connect(self._show_tab_context_menu)
        tab_bar.tab_move_request.connect(self._on_tab_move_request)
        self.tabCloseRequested.connect(self._on_tab_close_requested)

        self.setTabBar(tab_bar)
        self.setAcceptDrops(True)
        self.setUsesScrollButtons(True)

        self._tabs_reordering = False

        self.blockSignals(True)
        self.currentChanged.connect(self._on_change)

        self._plus_widget = self._add_plus_tab()

        if not self.load_state():
            self._add_editor(BufferSaveData())

        self.blockSignals(False)
        self.tab_closed.connect(self._on_tab_closed)
        self.setAcceptDrops(True)

    @property
    def tab_count(self):
        return self.count() - 1

    @property
    def tab_indices(self):
        for index in range(self.tab_count):
            yield index

    @QtCore.Slot(QtWidgets.QWidget)
    def _on_tab_renamed(self, widget):
        index = self.indexOf(widget)
        self.tabBar().setTabText(index, widget.display_name)
        self.save_state()
        self.tab_renamed.emit(widget, widget.display_name)

    def open_file(self, path):
        if path:
            file_index = self._is_file_opened(path)
            if file_index == -1:
                data = BufferSaveData()
                data.type = BufferType.File
                data.name = path
                self._add_editor(data)
            else:
                self.setCurrentIndex(file_index)

    def save_state(self):
        import jsonpickle
        # # serializing is just array with dict info
        tab_data = [self.widget(index).serialized_data for index in self.tab_indices]
        tab_data.append({'selected_tab': self.currentIndex(),
                         'host_name': self.config_host_name})

        jsonpickle.set_encoder_options('json', sort_keys=False, indent=2)
        state_data = jsonpickle.encode(tab_data)

        with open(self.config_path, "w") as file_obj:
            file_obj.write(state_data)

    def load_state(self):
        if not os.path.isfile(self.config_path):
            return False
        _init_jsonpickle()
        import jsonpickle
        something_loaded = False
        selected_tab = None

        try:
            with open(self.config_path) as file_obj:
                for data in jsonpickle.decode(file_obj.read()):
                    if isinstance(data, BufferSaveData):
                        _, index = self._create_editor(buffer_data=data)
                        if index != -1:
                            something_loaded = True
                    elif selected_tab is None:
                        selected_tab = data.get('selected_tab', 0)
        except Exception:
            log.error(traceback.format_exc().strip())
            log.error('Could not load_state from config file! (%s)' % self.config_path)

        self.setCurrentIndex(min(selected_tab, self.tab_count - 1) or 0)
        return something_loaded

    def execute_all(self):
        for index in self.tab_indices:
            self.widget(index).execute_whole()

    def execute_current(self):
        self.current_editor.execute_whole()

    def execute_line(self):
        self.current_editor.execute_line()

    @property
    def current_editor(self):
        """
        :rtype: PythonCodeEditor
        """
        widget = self.currentWidget()
        if isinstance(widget, PythonCodeEditor):
            return widget
        else:
            log.error('Current editor is not of type "PythonCodeEditor"! %s' % widget)

    def closeEvent(self, e):
        self.save_state()
        super(ConsoleCodeEditors, self).closeEvent(e)
        for index in range(self.tab_count, -1, -1):
            current_widget = self.widget(index)
            current_widget.close()

    def dragEnterEvent(self, e):
        m = e.mimeData()
        if m.hasUrls():
            # has urls,so need to go trough all of them and chekc if they are python files
            for x in m.urls():
                if (os.path.splitext(x.toLocalFile())[1]).lower() == ".py":
                    e.accept()
                    return
        e.ignore()

    def dropEvent(self, e):
        m = e.mimeData()
        should_accept = False
        if m.hasUrls():
            # has urls,so need to go trough all of them and chekc if they are python files
            for x in m.urls():
                cur_path = x.toLocalFile()
                if (os.path.splitext(cur_path)[1]).lower() == ".py":
                    self.open_file(cur_path)
                    should_accept = True
        if should_accept:
            e.accept()
        else:
            e.ignore()

    def _add_plus_tab(self):
        widget = QtWidgets.QWidget()
        index = self.addTab(widget, "+")
        self.tabBar().setTabButton(
            index, QtWidgets.QTabBar.ButtonPosition.RightSide, None)
        return widget

    def _is_file_opened(self, path):
        """
        Returns -1 if file not opened, otherwise returns index of the tab.
        :rtype: int
        """
        lower_path = path.replace("\\", "/").lower()
        for index in self.tab_indices:
            try:
                widget = self.widget(index)
                if widget.file.path.replace("\\", "/").lower() == lower_path:
                    return index
            except Exception:
                pass
        return -1

    def _add_editor(self, buffer_data, index=None):
        """
        Adds an editor widget and emits signals.

        :param BufferSaveData buffer_data:
        :param int index:
        :rtype: int
        """
        main_edit, index = self._create_editor(buffer_data, index)
        if index != -1:
            self.editor_created.emit(main_edit)
            self.setCurrentIndex(index)
            self.save_state()
            return index

    def _create_editor(self, buffer_data, index=None):
        """
        Just creates a new editor without signaling anything.
        """
        if buffer_data.type == BufferType.File and not os.path.isfile(buffer_data.name):
            return None, -1

        main_edit = PythonCodeEditor(parent=self, data=buffer_data)
        main_edit.title_updated.connect(self._on_tab_renamed)
        main_edit.zoom_level = ConsoleSettings.zoom_level
        main_edit.mouse_wheel_activated.connect(self._get_zoom_level)
        main_edit._reset_stylesheet()

        if not index:
            index = self.tab_count

        self.blockSignals(True)
        self.insertTab(index, main_edit)
        self.blockSignals(False)
        return main_edit, index

    def _show_tab_context_menu(self, position):
        if self.count():
            self._menu_pos = position
            act_tab = self.widget(self.tab_under_menu())
            if act_tab is self._plus_widget or not act_tab.type == BufferType.Buffer:
                return
            self._create_tab_bar_menu().popup(self.tabBar().mapToGlobal(position))

    @QtCore.Slot()
    def _on_change(self, index):  # changed!
        if self._tabs_reordering:
            return
        if index == self.tab_count:
            self._add_buffer_tab()

    def _add_buffer_tab(self):
        self._add_editor(BufferSaveData())

    def _on_tab_move_request(self, widget, new_index):
        self._tabs_reordering = True
        parent = widget.parent_tab_widget
        if new_index == parent.count() - 1:
            new_index -= 1
        index = parent.indexOf(widget)
        text = parent.tabText(index)
        icon = parent.tabIcon(index)
        parent.removeTab(index)
        widget.parent_tab_widget = self
        self.insertTab(new_index, widget, icon, text)
        self.setCurrentIndex(new_index)
        widget.setFocus()
        if parent.count() == 0:
            parent.last_tab_closed.emit()
        self._tabs_reordering = False
        self.save_state()

    def tab_under_menu(self):
        return self.tabBar().tabAt(self._menu_pos)

    def _collect_dirty_tabs(self, skip=None):
        widgets = []
        filenames = []
        for i in self.tab_indices:
            widget = self.widget(i)
            try:
                if widget.type == BufferType.File and widget.dirty and widget != skip:
                    widgets.append(widget)
                    filenames.append(widget.file.path)
            except AttributeError:
                pass
        return widgets, filenames

    def _try_close_dirty_tabs(self, exept=None):
        widgets, filenames = self._collect_dirty_tabs(skip=exept)
        if filenames:
            return True

        from pyqode.core.dialogs.unsaved_files import DlgUnsavedFiles
        dlg = DlgUnsavedFiles(self, files=filenames)
        if dlg.exec_() == dlg.Accepted:
            if not dlg.discarded:
                for item in dlg.listWidget.selectedItems():
                    filename = item.text()
                    widget = None
                    for widget in widgets:
                        if widget.real_file_path == filename:
                            break
                    if widget != exept:
                        widget.save()
                        self.remove_tab(self.indexOf(widget))
            return True
        return False

    def _create_tab_bar_menu(self):
        context_mnu = QtWidgets.QMenu(self)
        for name, slot, icon in[('Close', self.close_current, 'window-close'),
                                ('Close others', self.close_others, 'tab-close-other'),
                                ('Close all', self.close_all, 'project-development-close-all'),
                                (None, None, None)]:

            if name is None and slot is None:
                qaction = QtWidgets.QAction(self)
                qaction.setSeparator(True)
            else:
                qaction = QtWidgets.QAction(name, self)
                qaction.triggered.connect(slot)
                if icon:
                    qaction.setIcon(QtGui.QIcon.fromTheme(icon))
            context_mnu.addAction(qaction)
        context_mnu.addSeparator()
        act_tab = self.widget(self.tab_under_menu())
        if act_tab.type == BufferType.Buffer:
            qaction = QtWidgets.QAction("Save to File", self)
            qaction.triggered.connect(act_tab.save_as)
            context_mnu.addAction(qaction)
        else:
            qaction = QtWidgets.QAction("Save", self)
            qaction.triggered.connect(act_tab.save)
            context_mnu.addAction(qaction)
            qaction = QtWidgets.QAction("Save As", self)
            qaction.triggered.connect(act_tab.save_as)
            context_mnu.addAction(qaction)

        self._context_mnu = context_mnu
        return context_mnu

    def save_current(self):
        self.current_editor.save()

    def save_current_as(self):
        self.current_editor.save_as()

    def _on_tab_closed(self, widget):
        if widget.type == BufferType.Buffer:
            if os.path.exists(widget.real_file_path):
                os.remove(widget.real_file_path)

    @QtCore.Slot()
    def on_new(self):
        self._add_buffer_tab()

    @QtCore.Slot()
    def close_current(self):
        """
        Closes the active editor
        """
        self.tabCloseRequested.emit(self.currentIndex())

    @QtCore.Slot()
    def close_others(self):
        """
        Closes every editors tabs except the current one.
        """
        current_widget = self.widget(self.tab_under_menu())
        self._try_close_dirty_tabs(exept=current_widget)
        i = 0
        while self.count() > 2:
            widget = self.widget(i)
            if widget != current_widget:
                self.remove_tab(i)
            else:
                i = 1

    @QtCore.Slot()
    def close_all(self):
        """
        Closes all editors
        """
        if self._try_close_dirty_tabs():
            while self.count():
                widget = self.widget(0)
                self.remove_tab(0)
                self.tab_closed.emit(widget)
            return True
        return False

    def _on_tab_close_requested(self, index):
        from pyqode.core.dialogs.unsaved_files import DlgUnsavedFiles
        widget = self.widget(index)
        dirty = widget.dirty
        if not dirty:
            self.remove_tab(index)
        else:
            # unsaved widget
            dlg = DlgUnsavedFiles(self, files=[widget.real_file_path])
            if dlg.exec_() == dlg.Accepted:
                rm = True
                if not dlg.discarded:
                    try:
                        rm = widget.save()
                    except OSError:
                        pass
                if rm:
                    self.remove_tab(index)

    @staticmethod
    def _close_widget(widget):
        """
        Closes the given widgets and handles cases where the widget has been
        clone or is a clone of another widget
        """
        if widget is None:
            return
        try:
            widget.syntax_highlighter.setParent(None)
        except AttributeError:
            pass  # not a QPlainTextEdit subclass

        try:
            # only clear current editor if it does not have any other clones
            widget.close(clear=True)
        except (AttributeError, TypeError):
            # not a CodeEdit
            widget.close()

    def remove_tab(self, index):
        """
        Overrides removeTab to emit tab_closed and last_tab_closed signals.

        :param index: index of the tab to remove.
        """
        if self.count() == 2 and index == 0:
            self._add_buffer_tab()  # adding empty tab
            self.setCurrentIndex(1)
        elif index == self.count() - 2:
            self.setCurrentIndex(index - 1)

        widget = self.widget(index)
        self._close_widget(widget)
        self.tab_closed.emit(widget)
        self.removeTab(index)
        self.save_state()

    default_directory = os.path.expanduser('~')
    dirty_changed = QtCore.Signal(bool)

    def addTab(self, widget, *args):
        try:
            if widget.type == BufferType.File:
                widget.dirty_changed.connect(self._on_dirty_changed)
        except Exception:
            pass

        if hasattr(widget, "display_name"):
            return super(ConsoleCodeEditors, self).addTab(widget, widget.display_name, *args)
        else:
            return super(ConsoleCodeEditors, self).addTab(widget, *args)

    def insertTab(self, index, widget, *args):
        try:
            if widget.type == BufferType.File:
                widget.dirty_changed.connect(self._on_dirty_changed)
        except Exception:
            pass
        return super(ConsoleCodeEditors, self).insertTab(index, widget, widget.display_name)

    def _on_dirty_changed(self, widget, dirty):
        """
        Adds a star in front of a dirt tab and emits dirty_changed.
        """
        index = self.indexOf(widget)
        title = self.tabText(index)
        title = title.replace('* ', '')
        if dirty:
            self.setTabText(index, "* " + title)
        else:
            self.setTabText(index, title)
        self.dirty_changed.emit(dirty)

    def next(self):
        index = self.currentIndex() + 1
        if index == self.tab_count:
            index = 0
        self.setCurrentIndex(index)

    def previous(self):
        index = self.currentIndex() or self.tab_count
        self.setCurrentIndex(index - 1)

    def _get_zoom_level(self, event):
        if event.modifiers() == QtCore.Qt.ControlModifier:
            editor = self.sender()
            if isinstance(editor, PythonCodeEditor):
                ConsoleSettings.zoom_level = editor.zoom_level


def _init_jsonpickle():
    if 'jsonpickle' not in sys.modules:
        import jsonpickle.handlers

        class BufferTypeHandler(jsonpickle.handlers.BaseHandler):

            def flatten(self, obj, data):
                data["name"] = obj.name
                return data

            def restore(self, obj):
                return BufferType[obj["name"]]

        BufferTypeHandler.handles(BufferType)
        jsonpickle.register(BufferTypeHandler, jsonpickle.handlers.BaseHandler)