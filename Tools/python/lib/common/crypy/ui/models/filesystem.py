"""
This module provides two models for browsing trough filesystem

- :class:`FileSystemModel`
- :class:`FileSystemCheckableModel`

::

    model = FileSystemModel()
    model.init_root_node("C:\\Program Files")
    tree_view = QtWidgets.QTreeView()
    tree_view.setModel(model)

Copyright 2001-2020 Crytek GmbH / Crytek Group. All rights reserved.
"""
import os

from common import HierarchyLeafNode, HierarchicalModel, HierarchyBranchNode, CheckableModelMixin, HierarchicalCheckableBranchMixin


class FilesystemDirNode(HierarchyBranchNode):
    @property
    def _children_node_class(self):
        return FilesystemFileNode

    def _get_branches(self, data):
        f = []
        for dir_path, dir_names, _ in os.walk(self.path):
            f.extend([os.path.join(dir_path, x) for x in dir_names])
            break
        return f

    def _get_leaves(self, data):
        f = []
        for dir_path, _, file_names in os.walk(self.path):
            f.extend([os.path.join(dir_path, x) for x in file_names])
            break
        return f

    def _get_ignores_content(self, data=None):
        full_path = os.path.join(self.path, self.model.ignore_file_name)
        to_return = []
        if os.path.exists(full_path):
            with file(full_path, "r") as input_file:
                to_return = input_file.read().splitlines()
        return to_return


class FilesystemFileNode(HierarchyLeafNode):
    pass


class FileSystemModel(HierarchicalModel):
    """
    Providing model for the filesystem
    """

    def __init__(self):
        super(FileSystemModel, self).__init__()

    def init_root_node(self, path):
        self.set_root_node(FilesystemDirNode(path, self))

    """
    .. docgen-meta::
        :ignore-members: init_root_node
    """


class FilesystemDirCheckableNode(FilesystemDirNode, HierarchicalCheckableBranchMixin):
    @property
    def _children_node_class(self):
        return FilesystemFileCheckableNode

    def __init__(self, path, model, parent=None):
        FilesystemDirNode.__init__(self, path, model, parent)
        HierarchicalCheckableBranchMixin.__init__(self, parent)

    def load_children(self, data, content_filter):
        HierarchicalCheckableBranchMixin.load_children(self, data, content_filter)


class FilesystemFileCheckableNode(FilesystemFileNode, HierarchicalCheckableBranchMixin):
    def __init__(self, path, model, parent=None):
        FilesystemFileNode.__init__(self, path, model, parent)
        HierarchicalCheckableBranchMixin.__init__(self, parent)


class FileSystemCheckableModel(CheckableModelMixin, FileSystemModel):
    """
    Providing model for the filesystem with checkboxes displayed in the view
    """

    def __init__(self):
        CheckableModelMixin.__init__(self, FileSystemModel)
        FileSystemModel.__init__(self)

    def init_root_node(self, path):
        self.set_root_node(FilesystemDirCheckableNode(path, self))

    """
    .. docgen-meta::
        :ignore-members: init_root_node
    """


"""
.. docgen-meta::
    :ignore-members: FilesystemDirNode
                     FilesystemFileNode
                     FilesystemDirCheckableNode
                     FilesystemFileCheckableNode
"""
