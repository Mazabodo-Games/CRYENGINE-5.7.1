"""
Copyright 2001-2016 Crytek GmbH / Crytek Group. All rights reserved.
"""
import os
import sys

from pyqode.core.widgets.filesystem_treeview import FileSystemTreeView
from CrySide import QtCore, QtGui, QtWidgets


class PythonTreeView(FileSystemTreeView):

    class FileIconProvider(QtWidgets.QFileIconProvider):
        """
        Provides file/folder icons based on their mimetype.
        """

        def __init__(self):
            super(PythonTreeView.FileIconProvider, self).__init__()
            import crypy.ui
            self._folder_icon = crypy.ui.CryIcon("icons:General/Folder_Open.ico")
            self._python_icon = crypy.ui.CryIcon("icons:General/Python.ico")

        def icon(self, type_or_info):
            if isinstance(type_or_info, QtCore.QFileInfo):
                if type_or_info.isDir():
                    return self._folder_icon
                else:
                    return self._python_icon
            else:
                if QtWidgets.QFileIconProvider.Folder == type_or_info:
                    return self._folder_icon
                else:
                    return self._python_icon

    class PythonFilterProxyModel(QtCore.QSortFilterProxyModel):

        def __init__(self):
            super(PythonTreeView.PythonFilterProxyModel, self).__init__()
            # : The list of file extension to exclude
            self._ignored_unused = []

        def set_root_path(self, path):
            """
            Sets the root path to watch.
            :param path: root path (str).
            """
            self._ignored_unused[:] = []
            self._root = path
            parent_dir = os.path.dirname(path)
            for item in os.listdir(parent_dir):
                item_path = os.path.join(parent_dir, item)
                if item_path != path:
                    self._ignored_unused.append(os.path.normpath(item_path))

        def filterAcceptsRow(self, row, parent):
            index0 = self.sourceModel().index(row, 0, parent)
            finfo = self.sourceModel().fileInfo(index0)
            fn = finfo.fileName()
            fp = os.path.normpath(finfo.filePath())
            if fp in self._ignored_unused:
                return False
            # if fn == '':
            #    return True
            if os.path.isdir(fp):
                return True

            if os.path.splitext(fn)[1].lower() == ".py":
                return True
            return False

    def __init__(self, parent=None):
        super(PythonTreeView, self).__init__(parent)
        self.set_icon_provider(PythonTreeView.FileIconProvider())

    def _create_error_item_model(self, text):
        model = QtGui.QStandardItemModel(1, 1)
        item = QtGui.QStandardItem(
            QtGui.QIcon.fromTheme(
                'dialog-warning',
                QtGui.QIcon(':/pyqode-icons/rc/dialog-warning.png')),
            text)
        model.setItem(0, 0, item)
        return model

    def set_root_path(self, path, hide_extra_columns=True):
        """
        Sets the root path to watch
        :param path: root path - str
        :param hide_extra_columns: Hide extra column (size, paths,...)
        """
        if not os.path.isdir(path):
            mdl = self._create_error_item_model(
                'Invalid project path! (%s)' % path)
            self.setModel(mdl)
            self.root_path = None
            return

        if sys.platform == 'win32' and path.startswith(r'\\'):
            mdl = self._create_error_item_model('UNC pathnames not supported.')
            self.setModel(mdl)
            self.root_path = None
            return

        self._hide_extra_colums = hide_extra_columns

        if os.path.isfile(path):
            path = os.path.abspath(os.path.join(path, os.pardir))
        self._fs_model_source = QtWidgets.QFileSystemModel()
        self._fs_model_source.setFilter(QtCore.QDir.Dirs | QtCore.QDir.Files |
                                        QtCore.QDir.NoDotAndDotDot |
                                        QtCore.QDir.Hidden)
        self._fs_model_source.setIconProvider(self._icon_provider)
        self._fs_model_proxy = self.PythonFilterProxyModel()
        self._fs_model_proxy.setSourceModel(self._fs_model_source)
        self._fs_model_proxy.set_root_path(path)
        # takes parent of the root path, filter will keep only `path`, that
        # way `path` appear as the top level node of the tree
        self._root_path = os.path.dirname(os.path.normpath(path))
        self.root_path = path
        self._fs_model_source.directoryLoaded.connect(self._on_path_loaded)
        self._fs_model_source.setRootPath(self._root_path)
