"""
Copyright 2001-2018 Crytek GmbH / Crytek Group. All rights reserved.
"""
import crypy.p4
import crypy.util.str
from CrySide import QtCore, QtWidgets

from crypy.ui.widgets.file_tree_view import FileTreeView
from crypy.ui.models.perforce import PerforceModel
from crypy.ui.widgets.path_field import DirectoryField, AbstractPathWidget
from crypy.util import five


class PickP4FolderDialog(QtWidgets.QDialog):
    def __init__(self, workspace, parent=None, start_path=None):
        super(PickP4FolderDialog, self).__init__(parent)
        self.path = ''
        self._start_path = start_path
        self.workspace = _get_workspace_nfo(workspace)
        print('PickP4FolderDialog workspace: %s' % self.workspace['client'])
        self._setup_ui()

        if start_path:
            QtCore.QTimer(self).singleShot(100, self._select_start_path)

    def _setup_ui(self):
        self.set_title('PickP4FolderDialog')
        self._base_layout = QtWidgets.QVBoxLayout()
        self.setLayout(self._base_layout)
        self._file_tree_view = P4DirTreeView(self, self.workspace)
        self._base_layout.addWidget(self._file_tree_view)
        self._current_path_info = DirectoryField(self, label='Current Path:')
        self._current_path_info.setMinimumWidth(500)
        self._current_path_info.explore_option = False
        self._current_path_info.changable = False
        self._base_layout.addWidget(self._current_path_info)

        self._buttons_layout = QtWidgets.QHBoxLayout()
        self._base_layout.addLayout(self._buttons_layout)
        self._ok_button = QtWidgets.QPushButton("OK", self)
        self._cancel_button = QtWidgets.QPushButton("Cancel", self)
        self._cancel_button.clicked.connect(self.reject)
        self._cancel_button.setMinimumSize(100, 25)
        self._ok_button.clicked.connect(self._on_ok)
        self._ok_button.setMinimumSize(100, 25)
        self._buttons_layout.addWidget(self._ok_button)
        self._buttons_layout.addWidget(self._cancel_button)
        self._buttons_layout.setAlignment(QtCore.Qt.AlignRight)

        self._file_tree_view.item_selection_changed.connect(self._selection_changed)
        self._selection_changed()

    def set_title(self, title):
        self.setWindowTitle(title)

    @QtCore.Slot()
    def _on_ok(self):
        current_path = self._get_current_path()
        if current_path:
            self.path = current_path
            self.accept()
        else:
            QtWidgets.QMessageBox.critical(self, "Path not valid", 'Path is not valid, '
                                           'please select path in a treeview')

    @QtCore.Slot()
    def _selection_changed(self):
        self._current_path_info.set_path(self._get_current_path())

    def _get_current_path(self):
        if self._file_tree_view.selectionModel().hasSelection():
            path = self._file_tree_view.currentIndex().internalPointer().path
        else:
            path = self.workspace.get("Stream", '')
        return path

    def was_accepted(self):
        """
        To get rid of some crude syntax you can call the dialog and get if it was
        successful with this one::

            dialog = PickP4FolderDialog(workspace, self)
            if dialog.was_accepted():
                do_something_with(dialog.path)
        """
        self.exec_()
        return self.result() == QtWidgets.QDialog.Accepted

    def _select_start_path(self):
        select_path(self._start_path,
                    self._file_tree_view,
                    self._file_tree_view.data_model)


class _P4TreeView(FileTreeView):
    def __init__(self, parent=None, workspace=None):
        super(_P4TreeView, self).__init__(parent)

        self.workspace = None
        self.set_workspace(workspace)

    def select_path(self, path):
        select_path(path, self, self.data_model)

    def set_workspace(self, workspace):
        if workspace is None:
            return

        self.workspace = workspace
        model = PerforceModel(self.workspace)
        model.init_root_node("//%s" % self.workspace['client'])
        self.data_model = model
        self.data_model.set_filter(self._filter)


class P4DirTreeView(_P4TreeView):
    _filter = QtCore.QDir.Dirs

    def __init__(self, parent=None, workspace=None):
        super(P4DirTreeView, self).__init__(parent, workspace)


class P4FileTreeView(_P4TreeView):
    _filter = QtCore.QDir.Files

    def __init__(self, parent=None, workspace=None):
        super(P4FileTreeView, self).__init__(parent, workspace)


class P4PathField(AbstractPathWidget):
    def __init__(self, parent=None, path='', label='', root_path='', workspace=None,
                 writable=True, changable=True):
        super(P4PathField, self).__init__(parent, path, label, writable, changable)
        self._root = root_path or '//'
        if workspace is None:
            self._workspace = None
        else:
            self._workspace = _get_workspace_nfo(workspace)

    def _on_browse_clicked(self):
        dialog = PickP4FolderDialog(self._workspace, self, self.path)
        if dialog.was_accepted():
            self.set_path(dialog.path)

    def set_workspace(self, name_or_ws_dict):
        self._workspace = _get_workspace_nfo(name_or_ws_dict)
        print('set_workspace: %s' % self._workspace['client'])

    # to show a more useful widget in QDesigner
    _designer_scratchpad_class = QtWidgets.QLineEdit


def select_path(path, view, model=None, _parent=None):
    """
    Tries to select an according index in a file system model tree view.
    """
    # paths ending with a slash would never match
    path = crypy.util.str.remove_suffix(path, '/').lower()
    path = path.replace('\\', '/')

    if model is None:
        model = view.model()
    for i in xrange(model.rowCount(_parent)):
        index = model.index(i, 0, _parent)
        # p4 paths might be case sensitive we ignore case here
        this_path = index.internalPointer().path.lower()
        if path.startswith(this_path):
            if this_path == path:
                view._sel_model.setCurrentIndex(index, view._sel_model.ClearAndSelect)
            else:
                view.expand(index)
                select_path(path, view, model, index)
            break


def _get_workspace_nfo(name_or_ws_dict):
    if name_or_ws_dict is None:
        p4 = crypy.p4.connect()
        ws_dict = crypy.p4.get_workspace_info(p4.client, p4)
        p4.disconnect()
        return ws_dict

    if isinstance(name_or_ws_dict, five.STRING_TYPES):
        return crypy.p4.get_workspace_info(name_or_ws_dict)
    elif isinstance(name_or_ws_dict, dict):
        return name_or_ws_dict
    else:
        raise TypeError('Need a workspace name or a workspace dictionary!')


if __name__ == '__main__':
    import crypy.paths
    widgets_path = crypy.paths.get_python_apps('Examples', 'widgets')
    crypy.paths.add_to_sys_path(widgets_path)
    from file_tree_view_example import Example
    Example.run_standalone()
