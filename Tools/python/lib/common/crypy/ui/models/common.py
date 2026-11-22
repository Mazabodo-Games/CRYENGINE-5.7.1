"""
This module contains all needed base classes to create new hierarchical models

To create new model you have to

- sublcass :class:`HierarchicalModel`::

    class FileSystemModel(HierarchicalModel):

        def __init__(self):
            super(FileSystemModel, self).__init__()

        def init_root_node(self, path):
            self.set_root_node(FilesystemDirNode(path, self))

- sublcass :class:`HierarchyLeafNode`::

    class FilesystemFileNode(HierarchyLeafNode):
        pass

- sublcass :class:`HierarchyBranchNode`::

    class FilesystemDirNode(HierarchyBranchNode):

        @property
        def _children_node_class(self):
            return FilesystemFileNode

        def _get_branches(self, data):
            f = []
            # f fulfilling logic
            return f

        def _get_leaves(self, data):
            f = []
            # f fulfilling logic
            return f

- and use the model in the view::

    model = FileSystemModel()
    model.init_root_node("root_path")
    tree_view = QtGui.QTreeView()
    tree_view.setModel(model)

It is also possible to create a model, that supports checkboxes next
to item names::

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
        def __init__(self):
            CheckableModelMixin.__init__(self, FileSystemModel)
            FileSystemModel.__init__(self)

        def init_root_node(self, path):
            self.set_root_node(FilesystemDirCheckableNode(path, self))

Copyright 2001-2020 Crytek GmbH / Crytek Group. All rights reserved.
"""
import os
from enum import Enum

import pathspec

from CrySide import QtCore, QtGui, QtWidgets
from crypy.ui import StyleManager


class ENodeType(Enum):
    """
    Enum to hold hierarchical node type
    """
    Branch = 1
    Leaf = 2


class _HierarchicalCheckableNodeMixin(object):
    def __init__(self, parent=None):
        self.integrity_checked = False
        if parent:
            self.checked = parent.checked
        else:
            self.checked = QtCore.Qt.Checked


class HierarchicalCheckableLeafMixin(_HierarchicalCheckableNodeMixin):
    """
    Mixin class to use in leaf nodes, that have to be checkable
    """
    pass


class HierarchicalCheckableBranchMixin(_HierarchicalCheckableNodeMixin):
    """
    Mixin class to use in branch nodes, that have to be checkable
    """

    def load_children(self, data, content_filter):
        """
        overriding base load_children
        """
        if self.children_loaded:
            return
        self._load_ignores(data)
        self.children_loaded = True
        lowercase_ingore = [x.lower() for x in self.model.unchecked]
        if content_filter & QtCore.QDir.Dirs:
            for sub in self._get_branches(data):
                node = self.__class__(sub, self.model, self)
                relative = node.relative_path.lower()
                for one_ignore in lowercase_ingore:
                    if one_ignore.startswith(relative) and str(one_ignore) != str(relative):
                        node.load_children(data, content_filter)
                        node.checked = QtCore.Qt.PartiallyChecked

        if content_filter & QtCore.QDir.Files:
            for child in self._get_leaves(data):
                basename = os.path.basename(child)
                if basename == self.model.ignore_file_name:
                    pass
                else:
                    self._children_node_class(child, self.model, self)

        # need to handle children check state
        lowercase_ingore = [x.lower() for x in self.model.unchecked]
        for child in self.children:
            relative = child.relative_path.lower()
            if relative in lowercase_ingore:
                child.checked = QtCore.Qt.Unchecked

    def get_unchecked_content(self, list_, recursive=True):
        """
        Iterates trough node children and modifies provided list with
        unchecked item relative paths.

        :param list list_: List to append unchecked content to
        :param bool recursive: if False, scans only root items
        """
        if self.checked == QtCore.Qt.Unchecked:
            list_.append(self.relative_path)
        elif recursive and self.type and self.checked == QtCore.Qt.PartiallyChecked:
            for child in self.children:
                child.get_unchecked_content(list_, recursive)

    """
    .. docgen-meta::
        :ignore-members: load_children
    """


class HierarchicalNode(object):
    """
    Hierarchical system base node holding all common properties
    """

    @property
    def type(self):
        raise NotImplementedError

    @property
    def name(self):
        """
        Node display name in the hierarchy

        :rtype: str
        """
        return os.path.basename(self.path)

    @property
    def icon(self):
        """
        Node icon used for displaying in the model

        :rtype: QIcon
        """
        return self._icon

    @property
    def relative_path(self):
        """
        Node path relative to hierarchy root

        :rtype: str
        """
        return os.path.relpath(self.path, self.model.root_node.path)

    @property
    def parent(self):
        """
        Node parent node.

        :rtype: HierarchyBranchNode
        """
        return self._parent

    @property
    def row(self):
        """
        Node index in its parent children list

        :rtype: int
        """
        if self._parent is not None:
            return self._parent.children.index(self)
        else:
            return 0

    def is_ignored(self):
        """
        If model uses ignore files, this method can be called to
        determine if current node is ignored or not.

        :rtype: bool
        """
        if self._is_ignored is not None:
            return self._is_ignored

        if not self.parent:
            self._is_ignored = False
            return self._is_ignored

        self._is_ignored = self.parent._child_ignored(self.name)
        return self._is_ignored

    def __init__(self, path, model, parent=None):
        """

        :param str path: full node path in hierarchy
        :param HierarchicalModel model: the node belongs to
        :param QtCore.QObject parent: [Optional]
        """
        if self.__class__ == HierarchicalNode:
            raise RuntimeError(
                "You shouldn't instantiate HierarchicalNode directly")

        super(HierarchicalNode, self).__init__()
        self.path = path
        self.model = model
        self._icon = None
        self._parent = parent
        self._is_ignored = None
        if parent is not None:
            parent.add_child(self)

    """
    .. docgen-meta::
        :ignore-members: type
    """


class HierarchyLeafNode(HierarchicalNode):
    @property
    def type(self):
        return ENodeType.Leaf

    """
    .. docgen-meta::
        :ignore-members: type
    """


class HierarchyBranchNode(HierarchicalNode):
    @property
    def type(self):
        return ENodeType.Branch

    def __init__(self, path, model, parent=None):
        """

        :param str path: full node path in hierarchy
        :param HierarchicalModel model: the node belongs to
        :param QtCore.QObject parent: [Optional]
        """
        super(HierarchyBranchNode, self).__init__(path, model, parent)
        self._children = []
        self.children_loaded = False
        self._ignores = None

    @property
    def children(self):
        """
        Nodes children

        :rtype: list
        """
        return self._children

    @property
    def _children_node_class(self):
        """
        **Abstract**

        Every derived parent node has to implement this property and
        return child node type derived from :class:`HierarchyLeafNode`.

        :rtype: type
        """
        raise NotImplementedError

    def add_child(self, child):
        """
        Adds child to node

        :param HierarchicalNode child:
        """
        self._children.append(child)

    def child(self, row):
        """
        Get child by its index

        :param int row:
        :rtype: HierarchicalNode
        """
        return self._children[row]

    def child_count(self):
        """
        Number of children

        :rtype: int
        """
        return len(self._children)

    def load_children(self, data, content_filter):
        """
        Loads node children. By default nodes do not load their children,
        but the load has to be requested.
        Content filter now recognizes only flags `QtCore.QDir.Dirs` and
        `QtCore.QDir.Files`

        :param object data: Custom data needed to load children by
            derived classes.
        :param QtCore.QDir.Filter content_filter: flags to show only
            certain content.
        """
        if self.children_loaded:
            return

        self._load_ignores(data)
        self.children_loaded = True

        if content_filter & QtCore.QDir.Dirs:
            for sub in self._get_branches(data):
                self.__class__(sub, self.model, self)

        if content_filter & QtCore.QDir.Files:
            for child in self._get_leaves(data):
                self._children_node_class(child, self.model, self)

    def _load_ignores(self, data):
        if self.model.ignore_file_name:
            lines = self._get_ignores_content(data)
            if lines:
                self._ignores = pathspec.PathSpec.from_lines('gitignore', lines)

    def _get_ignores_content(self, data):
        return []

    def _get_branches(self, data):
        """
        **Abstract method**

        Has to be overridden by each subclass to provide list of branch nodes

        :param object data: custom data required by derived class to load branches
        :rtype: list of str
        """
        raise NotImplementedError

    def _get_leaves(self, data):
        """
        **Abstract method**

        Has to be overridden by each subclass to provide list of subfile nodes

        :param object data: custom data required by derived class to load subfiles
        :rtype: list of str
        """
        raise NotImplementedError

    def _child_ignored(self, child_relative_name):

        if self._ignores:
            found = self._ignores.match_files([child_relative_name])
            for item in found:
                return True

        if self.parent:
            new_name = "/".join([self.name, child_relative_name])
            return self.parent._child_ignored(new_name)
        else:
            return False

    """
    .. docgen-meta::
        :ignore-members: type
        :force-members: _get_branches
                        _get_leaves
    """


class HierarchicalModel(QtCore.QAbstractItemModel):
    """
    Base class for all custom hierarchical model. Use this as a base for
    creating new hierarchical models. There is no need to overidde all the
    functionality in the class.

    To find out more about Qt model creation, go to:
     - `model system documentation
        <http://doc.qt.io/qt-4.8/model-view-programming.html#model-subclassing-reference>`_ and
     - `QAbstracItemModel documentation <http://doc.qt.io/qt-4.8/qabstractitemmodel.html>`_
    """

    def __init__(self, data=None):
        """
        :param: object data: Python object containing data that can be
            used later when loading children.
        """
        if self.__class__ == HierarchicalModel:
            raise RuntimeError(
                "You shouldn't instantiate HierarchicalModel directly")

        super(HierarchicalModel, self).__init__()
        self._root_node = None
        self._load_children_data = data
        self._icon_provider = QtWidgets.QFileIconProvider()
        self._content_filter = QtCore.QDir.AllEntries
        self._ignored_color = QtGui.QBrush(StyleManager().active_style.icon_tint_disabled)
        # : Name of file defining subitems filtering. The format of the file
        # is exactly the same as `.gitignore <https://git-scm.com/docs/gitignore>`_
        self.ignore_file_name = None
        # : set this property to True if you want show only the root items in the model
        self.only_root = False
        # : set this property to False if you dont't want to show item icons
        self.show_icons = True

        self._column_func_map = None
        self._column_count = 1

    def init_root_node(self, path):
        """
        **Abstract**

        Derived class has to implement it.
        Basically it should instantiate Branch node
        that this model uses and then call :meth:`set_root_node`

        :param str path: root node full path
        """
        raise NotImplementedError

    def set_root_node(self, node):
        """
        If overridden, this method it should assign branch node to
        self._root_node and call :meth:`HierarchyBranchNode.load_children`.

        :param HierarchyBranchNode node: new root node. Created manually
            or via :meth:`init_root_node`
        """
        self._root_node = node
        self._root_node.load_children(self._load_children_data, self._content_filter)

    @property
    def root_node(self):
        """
        Gets root node for current model

        :rtype: HierarchyBranchNode
        """
        return self._root_node

    def set_filter(self, content_filter):
        """
        Set the content filter for contents. It now recognizes only flags
        `QtCore.QDir.Dirs` and `QtCore.QDir.Files`

        :param QtCore.QDir.Filter content_filter: flags to show only certain
            content.
        """
        self._content_filter = content_filter

    def fetchMore(self, parent):
        parent_node = self._get_parent_node(parent)
        if not parent_node.children_loaded:
            parent_node.load_children(
                self._load_children_data, self._content_filter)

    def flags(self, index):
        return QtCore.Qt.ItemIsEnabled | QtCore.Qt.ItemIsSelectable

    def canFetchMore(self, index):
        parent = self._get_parent_node(index)
        if parent is None:
            return False
        if self.only_root and parent is not self._root_node:
            return False
        return not parent.children_loaded

    def hasChildren(self, index=None):
        parent_node = self._get_parent_node(index)
        if parent_node is None:
            return False
        if self.only_root and parent_node is not self._root_node:
            return False
        if parent_node.type == ENodeType.Branch:
            if parent_node.is_ignored():
                return False

            # evaluating loading children on demand ...
            if not parent_node.children_loaded:
                parent_node.load_children(
                    self._load_children_data, self._content_filter)

            return parent_node.child_count()

        return False

    def columnCount(self, parent=None):
        return self._column_count

    def rowCount(self, parent=None):
        parent_node = self._get_parent_node(parent)
        if parent_node is None:
            return 0
        else:
            return parent_node.child_count()

    def headerData(self, column, orientation, role):
        if orientation != QtCore.Qt.Horizontal:
            return
        if role != QtCore.Qt.DisplayRole:
            return
        if self._column_func_map is None:
            return
        return self._column_func_map[column][0]

    def setData(self, index, value, role=QtCore.Qt.EditRole):
        return False

    def data(self, index, role):
        if not index.isValid():
            return None

        node = index.internalPointer()

        if role == QtCore.Qt.DisplayRole or role == QtCore.Qt.EditRole:
            return self.display_data(index.column(), node)

        if self.show_icons and role == QtCore.Qt.DecorationRole and index.column() == 0:
            icon = node.icon
            if not icon:
                if node.type == ENodeType.Leaf:
                    icon = self._icon_provider.icon(QtWidgets.QFileIconProvider.File)
                else:
                    icon = self._icon_provider.icon(QtWidgets.QFileIconProvider.Folder)
            return icon

        if role == QtCore.Qt.ForegroundRole and node.is_ignored():
            return self._ignored_color

    def parent(self, index):
        node = index.internalPointer()

        if node.parent == self._root_node:
            return QtCore.QModelIndex()

        if node.parent is None:
            return QtCore.QModelIndex()

        return self.createIndex(node.parent.row, 0, node.parent)

    def _get_parent_node(self, parent):
        if not parent:
            parent = QtCore.QModelIndex()

        if not parent.isValid():
            parent_node = self._root_node
        else:
            parent_node = parent.internalPointer()

        return parent_node

    def index(self, row, column=0, parent=None):
        if parent is None or not parent.isValid():
            parent_node = self._root_node
        else:
            parent_node = parent.internalPointer()
        if len(parent_node.children) <= row:
            return QtCore.QModelIndex()

        child_item = parent_node.child(row)

        if child_item:
            return self.createIndex(row, column, child_item)
        else:
            return QtCore.QModelIndex()

    def display_data(self, column, node):
        if self._column_func_map is None and column == 0:
            return node.name

        func = self._column_func_map[column][1]
        if func is None:
            if column == 0:
                return node.name
            return
        return func(node)

    def set_column_func_map(self, name_func_tuple):
        """
        Set a name-function tuple to model to deliver header names and display data.

        The tuple could look like::
            (('Name', None), ('Path', self.get_path))

        The length of the tuple will set the number of columns in the model.
        The first element in each tuple is the header name of the corresponding column.
        The second element is None or a function that receives the node object of this index.
        """
        if name_func_tuple is None:
            self._column_count = 1
        else:
            self._column_func_map = name_func_tuple
            self._column_count = len(self._column_func_map)

    """
    .. docgen-meta::
        :ignore-members: flags
                         canFetchMore
                         hasChildren
                         columnCount
                         fetchMore
                         setData
                         data
                         parent
                         index
                         rowCount
                         headerData
    """


class CheckableModelMixin(object):
    """
    Mixin class to use with models derived from :class:`HierarchicalModel`
    All the functionality is hidden inside of the mixin,
    so there is no need to override anything.
    """

    def __init__(self, parent_class):
        """
        To initialize this mixin, caller has to provide :class:`HierarchicalModel` or its derivative, so than all subsequent calls can happen
        :param type parent_class:
        """
        # : list of all unchecked paths in the hierarchy
        self.unchecked = []
        self._parent_model_class = parent_class

    def flags(self, index):
        node = index.internalPointer()
        if node.is_ignored():
            return QtCore.Qt.ItemIsSelectable
        return self._parent_model_class.flags(self, index) | QtCore.Qt.ItemIsUserCheckable

    def data(self, index, role=QtCore.Qt.DisplayRole):
        if index.isValid() and index.column() == 0 and role == QtCore.Qt.CheckStateRole:
            return index.internalPointer().checked
        return self._parent_model_class.data(self, index, role)

    def setData(self, index, value, role=QtCore.Qt.EditRole):
        if role == QtCore.Qt.CheckStateRole:
            return self._handle_checked_data(index, value)
        return self._parent_model_class.setData(self, index, value, role)

    def _verify_check_state(self, index):
        if not index.isValid():
            return index

        node = index.internalPointer()
        if node == self._root_node:
            return index

        first_state = None
        update_current = True
        for child_node in node.children:
            if first_state is None:  # this is right, need to figure out if it is really none, or 0, 1, 2
                first_state = child_node.checked
            elif first_state != child_node.checked:
                node.checked = QtCore.Qt.PartiallyChecked
                update_current = False
                break
        if update_current and first_state is not None:
            node.checked = first_state
        final_parent = self.parent(index)
        return self._verify_check_state(final_parent)

    def _propagate_recursively(self, node):
        if node.type == ENodeType.Branch and node.child_count():
            for child in node.children:
                child.checked = node.checked
                self._propagate_recursively(child)

    def _handle_checked_data(self, index, value):
        node = index.internalPointer()
        node.checked = value
        begin_index = index
        end_index = index
        if node.type == ENodeType.Branch and node.child_count():
            self._propagate_recursively(node)
            end_index = index.child(node.child_count() - 1, self.columnCount() - 1)
        if self.parent(index) != self._root_node:
            begin_index = self._verify_check_state(self.parent(index))

        self.dataChanged.emit(begin_index, end_index)
        return True

    """
    .. docgen-meta::
        :ignore-members: flags
                         data
                         setData
    """


"""
.. docgen-meta::
    :ignore-members: ENodeType
"""
