"""
Copyright 2001-2018 Crytek GmbH / Crytek Group. All rights reserved.
"""
import os

import crypy.p4
from CrySide import QtWidgets, QtCore


class P4WorkspaceSelector(QtWidgets.QComboBox):
    workspace_changed = QtCore.Signal(dict)
    workspace_name_changed = QtCore.Signal(str)

    def __init__(self, parent=None, select=None, p4=None):
        super(P4WorkspaceSelector, self).__init__(parent)
        self.p4 = p4
        self._filter_inexistent = True
        self._filter_path = None

        self.workspaces = []
        self.workspace_names = []
        self._get_workspaces()

        if select:
            self.setCurrentIndex(self.findText(select))
        else:
            p4_conn = crypy.p4.connect(self.p4)
            self.setCurrentIndex(self.findText(p4_conn.client))

        self.currentIndexChanged.connect(self._on_selection_change)

    @property
    def filter_inexistent(self):
        return self._filter_inexistent

    @filter_inexistent.setter
    def filter_inexistent(self, state):
        if state != self._filter_inexistent:
            self._filter_inexistent = state
            self._get_workspaces()

    @property
    def filter_path(self):
        return self._filter_path

    def set_filter_path(self, path):
        """
        Restricts selection to workspaces with a given path visible.

        :param str path: Perforce repository path to filter for.
        """
        if path != self._filter_path:
            self._filter_path = path
            self._get_workspaces()

    def _get_workspaces(self):
        current = self.selected_name

        self.workspaces = []
        if self._filter_path:
            if self._filter_path.startswith('//'):
                self.workspaces = crypy.p4.list_workspaces_for_folder(
                    self._filter_path, self.p4)
        else:
            all_workspaces = crypy.p4.get_user_workspaces(self.p4)
            if self._filter_inexistent:
                for workspace in all_workspaces:
                    if os.path.isdir(workspace['Root']):
                        self.workspaces.append(workspace)
            else:
                self.workspaces = all_workspaces

        self.blockSignals(True)
        self.clear()
        self.workspace_names = []
        for workspace in self.workspaces:
            workspace_name = crypy.p4.get_client_name(workspace)
            self.workspace_names.append(workspace_name)
            self.addItem(workspace_name)

        if current in self.workspace_names:
            if current != self.selected_name:
                self.select_workspace(current)
            self.blockSignals(False)
        else:
            self.blockSignals(False)
            self.setCurrentIndex(0)

    @property
    def selected(self):
        return self.workspaces[self.currentIndex()]

    @property
    def selected_name(self):
        if self.workspaces:
            return self.workspaces[self.currentIndex()]['client']
        else:
            return ''

    def select_workspace(self, workspace):
        """
        Selects the given workspace if listed.

        :param (dict, str) workspace: Workspace dictionary with 'client' key
          or the workspace string name directly
        """
        index = self.findText(crypy.p4.get_client_name(workspace))
        if index != -1:
            self.setCurrentIndex(index)

    def _on_selection_change(self, index):
        if not self.workspaces:
            self.workspace_changed.emit(None)
            self.workspace_name_changed.emit('')
        else:
            self.workspace_changed.emit(self.workspaces[index])
            self.workspace_name_changed.emit(self.workspace_names[index])


class P4WorkspaceDialog(QtWidgets.QDialog):
    def __init__(self, parent=None, workspace=None):
        super(P4WorkspaceDialog, self).__init__(parent)
        self.set_title('P4WorkspaceDialog')
        self.workspace = workspace
        self._base_layout = QtWidgets.QFormLayout(self)
        self.setLayout(self._base_layout)

        self._workspace_selector = P4WorkspaceSelector(self, self.workspace)
        self._base_layout.addRow('Select Workspace:', self._workspace_selector)

        self._buttons_layout = QtWidgets.QHBoxLayout()
        self._base_layout.addRow(self._buttons_layout)
        self._ok_button = QtWidgets.QPushButton("OK", self)
        self._ok_button.clicked.connect(self.okay)
        self._ok_button.setMinimumSize(100, 25)
        self._cancel_button = QtWidgets.QPushButton("Cancel", self)
        self._cancel_button.clicked.connect(self.reject)
        self._cancel_button.setMinimumSize(100, 25)
        self._buttons_layout.addWidget(self._ok_button)
        self._buttons_layout.addWidget(self._cancel_button)
        self._buttons_layout.setAlignment(QtCore.Qt.AlignRight)

    def set_title(self, title):
        self.setWindowTitle(title)

    def okay(self):
        self.workspace = self._workspace_selector.selected
        self.accept()

    def was_accepted(self):
        """
        To get rid of some crude syntax you can call the dialog and get if it was
        successful with this one::

            dialog = P4WorkspaceDialog(self, workspace)
            if dialog.was_accepted():
                do_something_with(dialog.workspace)
        """
        self.exec_()
        return self.result() == QtWidgets.QDialog.Accepted


if __name__ == '__main__':
    import crypy.paths
    widgets_path = crypy.paths.get_python_apps('Examples', 'widgets')
    crypy.paths.add_to_sys_path(widgets_path)
    import p4_widgets_example
    p4_widgets_example.show()
