"""
Copyright 2001-2018 Crytek GmbH / Crytek Group. All rights reserved.
"""
import os
import time

import crypy.file
from crypy.ui import CryIcon
from CrySide import QtCore, QtWidgets
from crypy.ui.widgets.list_view import ListView, CheckableListModel


class FileList(ListView):
    """
    A custom widget holding a list of file paths with drag & drop enabled.
    """
    about_to_build_menu = QtCore.Signal()

    def __init__(self, parent=None, formats=None):
        """
        .. attention:: To use the drag & drop functionality you have to set:
            `self.setAcceptDrops(True)`


        :param QWidget parent: Parent widget.
        :param list formats: A List of strings, detailing which file extensions
            are supported. Default is None, meaning any file extentions.
        """
        super(FileList, self).__init__(parent)
        self.set_formats(formats)
        self._formats = None

        self.right_button_clicked.connect(self._build_context_menu)

        self.context_menu_actions = {
            'single': [QtWidgets.QAction(
                CryIcon("icons:General/Folder_Open_Classic.ico"),
                'Show File in Explorer ...', self,
                triggered=self._on_explore_file_action)],
            'multiple': [],
            'multiple_one_dir': [QtWidgets.QAction(
                CryIcon("icons:General/Folder_Open_Classic.ico"),
                'Show Folder in Explorer ...', self,
                triggered=self._on_explore_folder_action)],
            'any': [QtWidgets.QAction(
                CryIcon("icons:Designer/Designer_Copy.ico"),
                'Copy Paths', self, triggered=self._on_copy_paths_action)],
            'none': []
        }

    """
    .. docgen-meta::
        :ignore-members: dropEvent
                         dragEnterEvent
                         dragMoveEvent
    """

    @property
    def formats(self):
        """
        :rtype: list
        """
        return self._formats

    def set_formats(self, formats):
        """
        Sets the usable file types of this list.
        Also used by the built-in add_path_dialog!

        :param (str, list) formats: Input value as string or
            iterable with strings.
        """
        if formats is None:
            self._formats = None
        else:
            self._formats = crypy.file.get_extension_list(formats)

    def get_selected_file(self):
        """
        :return: The path to the currently selected file in the file list.
        :rtype: str
        """
        string_list = self.get_selected()
        if string_list:
            return string_list[0]
        else:
            return ''

    def get_files(self):
        """
        :return: A list of the paths to all the files currently in the list.
        :rtype: list
        """
        return self.get_items()

    def add(self, files):
        """
        Add a file or list of files.

        :param files: List of files to add
        :type files: list of str or QtCore.QUrl
        """
        if not isinstance(files, (list, tuple, set)):
            files = [files]

        current_items = set(self.get_items())
        new_string_list = []

        for file_path in files:
            file_path = _translate_qt_url(file_path)
            if (file_path not in current_items and
                    self._is_acceptable_format(file_path) and
                    file_path not in new_string_list):
                new_string_list.append(file_path)
        self.append_items(new_string_list)

    def _is_acceptable_format(self, file_path):
        if self._formats is None:
            return True
        file_path = _translate_qt_url(file_path)
        return crypy.file.check_type(file_path, self._formats)

    def _any_acceptable_formats(self, file_path_list):
        for file_path in file_path_list:
            if self._is_acceptable_format(file_path):
                return True
        return False

    def _handle_drag_drop(self, event):
        if (self._allow_changes and event.mimeData().hasUrls() and
                self._any_acceptable_formats(event.mimeData().urls())):
            event.accept()
            return True
        else:
            event.ignore()
            return False

    def dropEvent(self, event):
        if self._handle_drag_drop(event):
            self.add(event.mimeData().urls())

    def dragEnterEvent(self, event):
        self._handle_drag_drop(event)

    def dragMoveEvent(self, event):
        self._handle_drag_drop(event)

    def add_path_dialog(self):
        """
        For convenience this allows to add files with the given formats scheme already
        Just connect it to a button in your layout::

            self.ui.my_add_file_button.connect(self.ui.file_list.add_path_dialog)

        """
        file_filter = ""
        if self._formats:
            file_filter = ' '.join(['*' + x for x in self._formats])
        added_files, _ = QtWidgets.QFileDialog.getOpenFileNames(self, "Add Files", "", file_filter)
        if added_files:
            self.add(added_files)

    def _build_context_menu(self, pos):
        self.about_to_build_menu.emit()

        # Building new menu. Clearing it would delete our actions.
        menu = QtWidgets.QMenu(self)

        selected = self.get_selected()
        if selected:
            if len(selected) == 1:
                for action in self.context_menu_actions['single']:
                    menu.addAction(action)
            else:
                # if all selected in 1 folder: explore to folder
                dirnames = set([os.path.dirname(p.replace('\\', '/').lower()) for p in selected])
                if len(dirnames) == 1:
                    for action in self.context_menu_actions['multiple_one_dir']:
                        menu.addAction(action)

                for action in self.context_menu_actions['multiple']:
                    menu.addAction(action)

            for action in self.context_menu_actions['any']:
                menu.addAction(action)
        else:
            for action in self.context_menu_actions['none']:
                menu.addAction(action)

        menu.popup(pos)

    def _on_explore_file_action(self):
        crypy.file.explore(self.get_selected_file())

    def _on_explore_folder_action(self):
        crypy.file.explore(os.path.dirname(self.get_selected_file()))

    def _on_copy_paths_action(self):
        QtWidgets.QApplication.clipboard().setText('\n'.join(self.get_selected()))


class FileWatchList(FileList):
    # : Signal emitted when a file in the file list is modified. First argument is the path to the file that was modified.
    file_modified = QtCore.Signal(str)

    def __init__(self, parent=None, formats=None):
        super(FileWatchList, self).__init__(parent, formats)
        self.file_watcher = QtCore.QFileSystemWatcher(self)
        self.file_watcher.fileChanged.connect(self._watched_file_changed)
        self.changed.connect(self._refresh_watcher)

    def _watched_file_changed(self, file_path):
        # Some programs delete, and then replace files on disk, instead of overwriting.
        # Give them a few moments to replace the file before determining its actually been deleted.
        # TODO: Do this on another thread, so we don't stall the application.
        ms_waited = 0
        while not os.path.isfile(file_path):
            time.sleep(1.0 / 1000.0)
            ms_waited += 1
            if ms_waited > 50:
                self.remove_file(file_path)
                return

        self.file_modified.emit(file_path)
        self._refresh_watcher()

    def _refresh_watcher(self):
        if self.file_watcher.files():
            self.file_watcher.removePaths(self.file_watcher.files())

        if self.get_files():
            self.file_watcher.addPaths(self.get_files())


class FolderList(FileList):
    def __init__(self, parent):
        super(FolderList, self).__init__(parent, None)

    def _any_acceptable_formats(self, path_list):
        for path in path_list:
            path = _translate_qt_url(path)
            if os.path.isdir(path):
                return True
        return False

    def _handle_drag_drop(self, event):
        if event.mimeData().hasUrls() and self._any_acceptable_formats(event.mimeData().urls()):
            event.accept()
            return True
        else:
            event.ignore()
            return False

    def add_path_dialog(self):
        """
        For convenience this allows to add folders
        Just connect it to a button in your layout::

            self.ui.my_add_folder_button.connect(self.ui.file_list.add_path_dialog)

        """
        folder = QtWidgets.QFileDialog.getExistingDirectory(self, 'Add Directory')
        if folder:
            self.add(folder)


class CheckableFolderView(FolderList):
    checked = QtCore.Signal()

    def __init__(self, parent):
        super(FolderList, self).__init__(parent, None)
        self._get_model().checked.connect(self.checked.emit)

    @property
    def _model_class(self):
        return CheckableListModel

    def get_checked(self):
        """
        Returns the list of currently checked item names.

        :rtype: list
        """
        return self._get_model().get_checked_items()

    def set_checked(self, these):
        self._get_model().set_checked_items(these)


def _translate_qt_url(file_obj):
    if isinstance(file_obj, QtCore.QUrl):
        return file_obj.toString(QtCore.QUrl.RemoveScheme).strip("/")

    return file_obj


if __name__ == '__main__':
    # pylint: disable=ungrouped-imports
    from crypy.ui.widgets import _example_runner
    _example_runner.run_widgets('list_view_example')
