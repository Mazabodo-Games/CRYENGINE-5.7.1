"""
A ComboBox does not HAVE to be re-implemented buuuut:
* this findText/setCurrentIndex pattern keeps popping up over and over again and
* currentTextChanged reimplemented for older versions of PySide
* generally the standard QComboBox feels kinda klunky to work with.
... Here we can solve all this :)

Copyright 2001-2020 Crytek GmbH / Crytek Group. All rights reserved.
"""
from CrySide import QtWidgets, QtCore


class ComboBox(QtWidgets.QComboBox):
    """
    A simple, slightly improved QComboBox.
    """
    # could have a more pep8ish name but thats the 1 it has in future PySide versions
    # TODO: remove this when we cease to use PySide1
    currentTextChanged = QtCore.Signal(str)

    def __init__(self, parent=None, items=None, select=None):
        super(ComboBox, self).__init__(parent)
        self.currentIndexChanged.connect(self._on_index_changed)

        if items is not None:
            self.addItems(items)
            if select is not None:
                self.select(select)

    def select(self, name, case_sensitive=False):
        """
        Select an item with the given name.

        :param str name: Item string name to select.
        :param bool case_sensitive: To turn ON case sensitivity.
        :return: Index of the item if found, -1 otherwise.
        :rtype: int
        """
        pos = self.find_text(name, case_sensitive)
        if pos != -1:
            self.setCurrentIndex(pos)
        return pos

    @property
    def selected(self):
        """
        Provide string name of currently selected item.
        :rtype: str
        """
        return self.currentText()

    def _on_index_changed(self, index):
        self.currentTextChanged.emit(self.itemText(index))

    def iter_items(self):
        """Loop over indices and item names already listed."""
        for i in range(self.count()):
            yield i, self.itemText(i)

    def find_text(self, name, case_sensitive=False):
        """
        Find a name in the combobox no matter the case return found index.
        Return -1 if not found.

        :param str name: Item name to look for.
        :param bool case_sensitive: To turn ON case sensitivity which basically
            passes it to the default findText() method.
        :return: Index of found item, -1 it NOT found.
        :rtype: int
        """
        if case_sensitive:
            return self.findText(name)

        """
        We should not make our own case insensitive version here.
        Qt has this included! See:

            `QtWidgets.QComboBox.findText <https://doc.qt.io/qtforpython/PySide2
            /QtWidgets/QComboBox.html#PySide2.QtWidgets.PySide2.QtWidgets.QComboBox.findText>`_

            `QtCore.Qt.MatchFlag <https://doc.qt.io/qtforpython/PySide2/QtCore/
            Qt.html#PySide2.QtCore.PySide2.QtCore.Qt.MatchFlag>`_
        """
        return self.findText(name, flags=QtCore.Qt.MatchFixedString)

    def add_if_new(self, name, case_sensitive=False):
        """
        Add an item if it is not already listed.
        """
        if self.find_text(name, case_sensitive) == -1:
            self.addItem(name)


if __name__ == '__main__':
    # pylint: disable=ungrouped-imports
    from crypy.ui.widgets import _example_runner
    _example_runner.run_widgets()
