import crypy.ui

from CrySide import QtWidgets, QtCore


class AbstractItemStack(QtWidgets.QFrame):
    item_added = QtCore.Signal()
    item_deleted = QtCore.Signal()
    changed = QtCore.Signal()

    def __init__(self, parent, margin=None, spacing=None):
        super(AbstractItemStack, self).__init__(parent)
        layout = QtWidgets.QGridLayout(self)
        # Unfortunately we cannot rely on the count() method here:
        # If a widget is deleted it will take another render cycle to
        # make it disappear. So to be able to rely on Signals thrown immediately
        # we need a custom widget list:
        self._widgets = []

        if margin is not None:
            self.set_margin(margin)
        if spacing is not None:
            self.set_spacing(spacing)

        self.icon_add = crypy.ui.CryIcon('icons:General/Element_Add.ico')
        self.icon_del = crypy.ui.CryIcon('icons:General/Element_Remove.ico')

        self.add_button = QtWidgets.QToolButton(self)
        self.add_button.setIcon(self.icon_add)
        layout.addWidget(self.add_button, 0, 1)
        layout.setAlignment(self.add_button, QtCore.Qt.AlignRight | QtCore.Qt.AlignTop)

    def set_margin(self, margin):
        """Set margins on all sides to the given int value."""
        self.layout().setContentsMargins(margin, margin, margin, margin)

    def set_spacing(self, spacing):
        """Set horizontal and vertical spacing to the given int value."""
        self.layout().setHorizontalSpacing(spacing)
        self.layout().setVerticalSpacing(spacing)

    def add(self, widget):
        """
        Append a widget to the frames layout
        """
        grid = self.layout()
        if not self._widgets:
            grid.addWidget(widget, 0, 0)
            grid.setColumnStretch(0, 1)
            self._widgets.append((widget, self.add_button))
            return

        count = grid.rowCount()
        grid.addWidget(widget, count, 0)
        x_button = self._make_delete_button()
        x_button.clicked.connect(self._on_row_delete)
        grid.addWidget(x_button, count, 1)
        grid.setAlignment(x_button, QtCore.Qt.AlignRight | QtCore.Qt.AlignTop)
        self._widgets.append((widget, x_button))

        self.item_added.emit()
        self.changed.emit()

    def delete(self, widget):
        """
        Remove a given widget from the stack.
        """
        for i, (this_widget, button) in enumerate(self._widgets):
            if this_widget is widget:
                this_widget.deleteLater()
                if button != self.add_button:
                    button.deleteLater()
                self._widgets.pop(i)
                break

        self.item_deleted.emit()
        self.changed.emit()

    def _on_row_delete(self):
        x_button = self.sender()
        for widget, this_button in self._widgets:
            if this_button is x_button:
                self.delete(widget)
                break

    def iter_items(self, start_row=0):
        """
        Enumerate & Iterate over the widgets in the stack.

        :rtype: QtWidgets.QWidget
        """
        for widget, _ in self._widgets[start_row:]:
            yield widget

    def _make_delete_button(self):
        button = QtWidgets.QToolButton(self)
        button.setIcon(self.icon_del)
        return button


if __name__ == "__main__":
    # pylint: disable=ungrouped-imports
    from crypy.ui.widgets import _example_runner
    _example_runner.run_widgets()
