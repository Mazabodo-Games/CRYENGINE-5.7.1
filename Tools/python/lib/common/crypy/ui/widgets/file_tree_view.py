"""
Copyright 2001-2018 Crytek GmbH / Crytek Group. All rights reserved.
"""
from CrySide import QtWidgets, QtGui, QtCore


class FileTreeView(QtWidgets.QTreeView):
    right_mouse_button_clicked = QtCore.Signal(QtGui.QMouseEvent)
    index_selection_changed = QtCore.Signal(list)
    item_selection_changed = QtCore.Signal(list)

    def __init__(self, parent=None):
        super(FileTreeView, self).__init__(parent)
        self._sel_model = None
        self._last_selection = []

    def mousePressEvent(self, event):
        self.clearSelection()
        super(FileTreeView, self).mousePressEvent(event)
        if event.button() == QtCore.Qt.MouseButton.RightButton:
            self.right_mouse_button_clicked.emit(event)

    @property
    def data_model(self):
        return self.model()

    @data_model.setter
    def data_model(self, value):
        self.setModel(value)
        if value is not None:
            self.setHeaderHidden(True)
            for i in range(1, value.columnCount()):
                self.hideColumn(i)

            self._sel_model = self.selectionModel()
            self._sel_model.selectionChanged.connect(self._sel_changed)

    def _sel_changed(self):
        indices = self.selectedIndexes()
        if not indices:
            return
        if indices != self._last_selection:
            self._last_selection = indices
            self.index_selection_changed.emit(indices)
            self.item_selection_changed.emit([i.internalPointer() for i in indices])


if __name__ == '__main__':
    import crypy.paths
    widgets_path = crypy.paths.get_python_apps('Examples', 'widgets')
    crypy.paths.add_to_sys_path(widgets_path)
    import file_tree_view_example
    file_tree_view_example.show()
