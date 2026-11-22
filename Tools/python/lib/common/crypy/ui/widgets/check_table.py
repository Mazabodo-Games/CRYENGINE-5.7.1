"""
Copyright 2001-2018 Crytek GmbH / Crytek Group. All rights reserved.
"""
from CrySide import QtWidgets, QtCore


# : Makes checkboxes darker for better visibility
CHECKBOX_BACKGROUND_QSS = 'QTableWidget::indicator:unchecked {background: rgb(25, 25, 25);}'


class CheckTable(QtWidgets.QTableWidget):
    changed = QtCore.Signal(tuple)  # row index, column index, checked state

    def __init__(self, parent, row_names=None, column_names=None):
        super(CheckTable, self).__init__(parent)
        self.row_names = row_names or []
        self.column_names = column_names or []

        self.set_column_names(self.column_names)
        self.set_row_names(self.row_names)

        self.itemChanged.connect(self.on_change)

        self.setStyleSheet(CHECKBOX_BACKGROUND_QSS)

        self.setHorizontalScrollMode(QtWidgets.QAbstractItemView.ScrollPerPixel)
        self.setVerticalScrollMode(QtWidgets.QAbstractItemView.ScrollPerPixel)
        self.setAlternatingRowColors(True)

    def set_column_names(self, column_names):
        """
        Set the horizontal header names with a list of strings.

        :param list[str] column_names: List of column names.
        """
        self.blockSignals(True)

        self.column_names = column_names
        self.setColumnCount(len(column_names))
        for i, column_name in enumerate(column_names):
            item = QtWidgets.QTableWidgetItem(column_name)
            item.setTextAlignment(2)  # Right
            self.setHorizontalHeaderItem(i, item)

        self.blockSignals(False)

    def set_row_names(self, row_names):
        """
        Set the vertical header names with a list of strings.

        :param list[str] row_names: List of row names.
        """
        self.blockSignals(True)

        self.row_names = row_names
        self.setRowCount(len(row_names))
        for i, row_name in enumerate(row_names):
            item = QtWidgets.QTableWidgetItem(row_name)
            self.setVerticalHeaderItem(i, item)

            for j in range(len(self.column_names)):
                # checkbox = QtWidgets.QCheckBox()
                # checkbox.stateChanged.connect(self.on_change)
                # self.setCellWidget(i, j, checkbox)

                item = QtWidgets.QTableWidgetItem('')
                item.setCheckState(QtCore.Qt.Unchecked)
                item.setTextAlignment(QtCore.Qt.AlignCenter)
                item.setFlags(QtCore.Qt.ItemIsUserCheckable |
                              QtCore.Qt.ItemIsSelectable |
                              QtCore.Qt.ItemIsEnabled)

                self.setItem(i, j, item)

        self.blockSignals(False)

    def on_change(self, item):
        """
        Send a tuple as signal (row index, column index, check state)

        :param QTableWidgetItem item:
        """
        # row_name = self.row_names[item.row()]
        # column_name = self.column_names[item.column()]
        state = item.checkState() is QtCore.Qt.Checked
        self.changed.emit((item.row(), item.column(), state))

    def get_data(self):
        """
        :return: Complete list of each cells row- and column name plus state
        :rtype: list[tuple[str, str, bool]]
        """
        data = []
        for i, row_name in enumerate(self.row_names):
            for j, column_name in enumerate(self.column_names):
                item = self.item(i, j)
                state = item.checkState() is QtCore.Qt.Checked
                data.append((row_name, column_name, state))
        return data

    def keyPressEvent(self, event):
        """Capture Space key strokes to toggle selected checkboxes."""
        if event.key() == QtCore.Qt.Key_Space:
            for item in self.selectedItems():
                if item.checkState() is QtCore.Qt.Checked:
                    item.setCheckState(QtCore.Qt.Unchecked)
                else:
                    item.setCheckState(QtCore.Qt.Checked)
        else:
            return QtWidgets.QTableWidget.keyPressEvent(self, event)

    def set_check_state(self, row, column, checked):
        """Set the checkbox state on a specific row and column."""
        item = self.item(row, column)
        # checkbox = self.cellWidget(row, column)

        if checked:
            item.setCheckState(QtCore.Qt.Checked)
        else:
            item.setCheckState(QtCore.Qt.Unchecked)


if __name__ == "__main__":
    # pylint: disable=import-error
    import crypy.paths
    crypy.paths.add_to_sys_path(crypy.paths.get_python_apps('Examples'))
    from widgets.check_table_example import Example
    Example.run_standalone()
