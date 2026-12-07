"""
Displays custom flat item dictionaries like::

    {'': ['item1', 'item2'], <-- this is the root!
     'some_node': ['another1', 'another2'],
     'some_node\\subnode': ['you', 'know', 'bbllaa']
    }

For actual file structures use FileSystemModel from crypy.ui.models

Copyright 2001-2018 Crytek GmbH / Crytek Group. All rights reserved.
"""
from CrySide import QtCore, QtWidgets
from crypy.ui.models.common import HierarchicalModel, HierarchyLeafNode, HierarchyBranchNode


class HierarchyView(QtWidgets.QTreeView):
    selection_changed = QtCore.Signal(str)
    double_clicked = QtCore.Signal(str)
    leaf_selected = QtCore.Signal(str)
    branch_selected = QtCore.Signal(str)

    def __init__(self, parent, item_map=None, branch_map=None, name_func_tuple=None):
        super(HierarchyView, self).__init__(parent)
        self._sel_name = ''
        self._sel_path = ''

        self.setHeaderHidden(True)
        self._name_func_tuple = name_func_tuple

        if item_map is not None:
            self.set_item_map(item_map)

        self.doubleClicked.connect(self._on_doubleclick)

    def set_item_map(self, item_map, branch_map=None):
        self.setModel(HierarchyMapModel(item_map, branch_map))
        model = self.model()
        model.init_root_node()
        selmodel = self.selectionModel()
        selmodel.selectionChanged.connect(self._on_selection_change)
        if self._name_func_tuple:
            model.set_column_func_map(self._name_func_tuple)

    @property
    def selected_name(self):
        return self._sel_name

    @property
    def selected_path(self):
        return self._sel_path

    def _on_doubleclick(self, index):
        node = index.internalPointer()
        if isinstance(node, HierarchyLeafNode):
            self.double_clicked.emit(node.path)

    def _on_selection_change(self, selected, _deselected):
        sel_indices = selected.indexes()
        name = ''
        path = ''
        if sel_indices:
            node = sel_indices[0].internalPointer()
            name = node.name
            path = node.path
            if isinstance(node, HierarchyLeafNode):
                self.leaf_selected.emit(path)
            else:
                self.branch_selected.emit(path)

        if path != self._sel_path:
            self._sel_name = name
            self._sel_path = path
            self.selection_changed.emit(self._sel_path)

    def set_column_func_map(self, name_func_tuple):
        """Pass a name-function-tuple to the model"""
        self._name_func_tuple = name_func_tuple
        model = self.model()
        if model is None:
            return

        model.set_column_func_map(name_func_tuple)
        if name_func_tuple is None:
            self.setHeaderHidden(True)
        else:
            self.setHeaderHidden(False)


class HierarchyMapModel(HierarchicalModel):
    def __init__(self, item_map=None, branch_map=None, sep='\\'):
        super(HierarchyMapModel, self).__init__()
        self._item_map = item_map
        self._branch_map = branch_map
        self.sep = sep

    def init_root_node(self, root_path=''):
        if self._branch_map is None:
            self._branch_map = get_branch_map(self._item_map)
        self.set_root_node(HierarchyMapNode(root_path, self))


class HierarchyMapNode(HierarchyBranchNode):

    @property
    def _children_node_class(self):
        return HierarchyLeafNode

    def _get_branches(self, data):
        branches = sorted(self.model._branch_map.get(self.path, []))
        branches = self.join_items(branches)
        return branches

    def _get_leaves(self, data):
        files = sorted(self.model._item_map.get(self.path, []))
        files = self.join_items(files)
        return files

    def join_items(self, items):
        if self.path:
            items = [self.path + self.model.sep + i for i in items]
        return items


_SLASHES = {'\\': '/',
            '/': '\\'}


def get_branch_map(item_map, sep='\\'):
    branch_map = {'': set()}
    for branch_path in item_map.iterkeys():
        if not branch_path:
            continue
        # making sure the 'other' slashes are replaced with sep
        parts = branch_path.replace(_SLASHES[sep], sep).split(sep)
        this_path = ''
        for part in parts:
            branch_map.setdefault(this_path, set()).add(part)
            if this_path:
                this_path += sep + part
            else:
                this_path = part
    return branch_map


if __name__ == '__main__':
    # pylint: disable=ungrouped-imports
    from crypy.ui.widgets import _example_runner
    _example_runner.run_widgets()
