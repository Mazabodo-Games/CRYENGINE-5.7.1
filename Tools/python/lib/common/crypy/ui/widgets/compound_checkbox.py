"""
Multi checkbox widget with a main and arbitrary range of sub checkboxes.
The main one always turns all sub ones on/off, whereas ticking all sub checkboxes turns the main
checkbox on and not having all subcheckboxes ticked means the main checkbox is off.

Copyright 2001-2016 Crytek GmbH / Crytek Group. All rights reserved.
"""
from CrySide import QtWidgets


class CompoundCheckbox(QtWidgets.QWidget):
    def __init__(self, name, axes=None):
        super(CompoundCheckbox, self).__init__()
        self.name = name
        if axes is None:
            self.axes = ['x', 'y', 'z']
        else:
            self.axes = axes

        self.vlayout = QtWidgets.QVBoxLayout(self)
        self.checkbox_main = QtWidgets.QCheckBox(self.name)
        self.checkbox_main.clicked[bool].connect(self.check_main)
        self.vlayout.addWidget(self.checkbox_main)
        self.checkboxes = []
        for item in self.axes:
            checkbox = QtWidgets.QCheckBox(self.name + str(item).upper())
            checkbox.clicked.connect(self.check_single)
            self.vlayout.addWidget(checkbox)
            self.checkboxes.append(checkbox)
        self._internal_change = False

    def check_single(self, *args):
        if self._internal_change:
            return

        values = [c.isChecked() for c in self.checkboxes]
        self._internal_change = True
        self.checkbox_main.setChecked(all(values))
        self._internal_change = False

    def check_main(self, state):
        if self._internal_change:
            return

        self._internal_change = True
        [c.setChecked(state) for c in self.checkboxes]
        self._internal_change = False


if __name__ == '__main__':
    pass
