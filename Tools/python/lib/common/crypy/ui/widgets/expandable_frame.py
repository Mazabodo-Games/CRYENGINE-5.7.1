"""
An expandable frame widget.

Since Qt does not have something like that by default: An arrow-button, a label
and an expanding/collapsing area underneath. The widget delivers signals
for when it's closed/opened and toggled passing the current state along.

ExpandableFrame cannot be arranged via Qt Designer! It can be placed
but please do not add stuff in there already!

Copyright 2001-2016 Crytek GmbH / Crytek Group. All rights reserved.
"""
from CrySide import QtCore, QtWidgets


class ExpandableFrame(QtWidgets.QWidget):
    toggled = QtCore.Signal(bool)
    closed = QtCore.Signal()
    opened = QtCore.Signal()

    def __init__(self, parent=None, label=''):
        """
        :param QWidget parent: widget to parent the widget under
        :param str label: header text next to the expand/collapse button
        """
        super(ExpandableFrame, self).__init__(parent)
        self._label = label if label else 'collapsible frame'
        self._parent = parent
        self._collapsed = True
        self._filled = False
        self._layout_done = False
        self.frame_layout = None
        self.setup_ui()

        self.toggle_button.pressed.connect(self.toggle_collapse)

    def setup_ui(self):
        self._main_layout = QtWidgets.QVBoxLayout(self)
        self._main_layout.setContentsMargins(0, 0, 0, 0)
        self._main_layout.setSpacing(0)
        self._main_layout.setObjectName('ExpandableFrame._main_layout')

        self.head_widget = QtWidgets.QWidget(self)
        self.head_layout = QtWidgets.QHBoxLayout(self.head_widget)

        # self.head_layout.setContentsMargins(-1, 0, -1, -1)
        self.head_layout.setContentsMargins(0, 0, 0, 0)

        self.toggle_button = QtWidgets.QToolButton(self.head_widget)
        self.toggle_button.setToolButtonStyle(QtCore.Qt.ToolButtonIconOnly)
        self.toggle_button.setAutoRaise(True)
        self.toggle_button.setArrowType(QtCore.Qt.RightArrow)
        self.head_layout.addWidget(self.toggle_button)
        self.head_label = QtWidgets.QLabel(self._label, self.head_widget)
        self.head_label.setWordWrap(True)
        self.head_layout.addWidget(self.head_label)

        self.content_widget = QtWidgets.QWidget(self)
        self.content_layout = QtWidgets.QVBoxLayout(self.content_widget)
        self.content_layout.setContentsMargins(0, 5, 0, 0)

        self.head_label.mousePressEvent = self._label_click

        self._main_layout.addWidget(self.head_widget)
        self._main_layout.addWidget(self.content_widget)
        self.content_widget.setVisible(False)

    def _label_click(self, _event):
        self.toggle_collapse()

    @property
    def open(self):
        """
        To querry the open state of the widget.

        :rtype: bool
        """
        return not self._collapsed

    @open.setter
    def open(self, state):
        """
        To set the open state of the widget.

        :param bool state: True: open/expanded, False: closed/collapsed.
        """
        self.toggle_collapse(state=not state)

    def toggle_collapse(self, state=None):
        """
        Toggles the current state or directly sets it to a given state.

        :param bool state: optional! True: open/expanded, False: closed/collapsed.
        """
        self._collapsed = not self._collapsed if state is None else state
        self.toggle_button.setArrowType(
            [QtCore.Qt.DownArrow, QtCore.Qt.RightArrow][self._collapsed])
        self.content_widget.setVisible(not self._collapsed)

        if not self._collapsed and not self._filled:
            self.draw_content(self.content_widget)
            self._filled = True

        self.toggled.emit(not self._collapsed)
        if self._collapsed:
            self.closed.emit()
        if not self._collapsed:
            self.opened.emit()

    def draw_content(self, content_widget):
        """
        To draw the widget contents first time it's expanded.
        To be overriden in case you want to re-implement.
        """
        pass

    def setTitle(self, text):
        """Sets the frame title."""
        self.head_label.setText(text)

    def add_item(self, item):
        """
        Appends a Qt widget or layout to the inner layout.

        :param QtWidgets.QWidget item: Qt widget or layout to add.
        """
        if isinstance(item, QtWidgets.QLayout):
            self.content_layout.addLayout(item)
        elif isinstance(item, QtWidgets.QWidget):
            self.content_layout.addWidget(item)
        else:
            raise TypeError('how to add this? %s' % item)

    def set_content_margin(self, margin):
        """Sets the inner layout margin to the same value on all 4 borders."""
        self.content_layout.setContentsMargins(margin, margin, margin, margin)

    def set_content_margins(self, *margins):
        """Sets the inner layout margin to the given 4 values."""
        self.content_layout.setContentsMargins(*margins)

    """
    .. docgen-meta::
        :ignore-members: setup_ui
    """

    # to not show this as a placable widget in Qt Designer
    _designer_scratchpad_class = None


if __name__ == '__main__':
    import crypy.paths
    crypy.paths.add_to_sys_path(crypy.paths.get_python_apps('Examples', 'widgets'))
    import collapsible_frame_example
    collapsible_frame_example.FramesExample.run_standalone()
