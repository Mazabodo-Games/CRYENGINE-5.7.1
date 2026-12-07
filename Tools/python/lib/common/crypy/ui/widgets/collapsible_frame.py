"""
Copyright 2001-2018 Crytek GmbH / Crytek Group. All rights reserved.
"""
from CryQt import QCollapsibleFrame
from CrySide import QtWidgets, QtCore


class CollapsibleFrame(QtWidgets.QWidget):
    x_clicked = QtCore.Signal(QtWidgets.QWidget)
    toggled = QtCore.Signal(bool)
    collapsed = QtCore.Signal()
    expanded = QtCore.Signal()

    def __init__(self, parent):
        # it's IMPORTANT to pass the parent into the widget
        # you connect to the collapsible_frame!
        super(CollapsibleFrame, self).__init__(parent)

        self.outer_layout = QtWidgets.QVBoxLayout()
        self.outer_layout.setContentsMargins(0, 0, 0, 0)
        self.frame = QCollapsibleFrame('', self)
        self.outer_layout.addWidget(self.frame)
        self.frame_widget = QtWidgets.QWidget(self)
        self.frame.SetWidget(self.frame_widget)
        self.frame_layout = None
        self._layout_done = False

        # make the frame stick together vertically.
        # Otherwise it looks really bad.
        sizePolicy = QtWidgets.QSizePolicy(QtWidgets.QSizePolicy.Preferred, QtWidgets.QSizePolicy.Maximum)
        sizePolicy.setHorizontalStretch(0)
        sizePolicy.setVerticalStretch(0)
        sizePolicy.setHeightForWidth(self.sizePolicy().hasHeightForWidth())
        self.setSizePolicy(sizePolicy)

        # override inner widgets show/hide events to get collapse/expand events
        self.frame.CloseRequested.connect(self._on_x_click)
        self._frame_widget_show_event = self.frame_widget.showEvent
        self.frame_widget.showEvent = self._show_event_handler
        self._frame_widget_hide_event = self.frame_widget.hideEvent
        self.frame_widget.hideEvent = self._hide_event_handler

        self._title = None

    def setTitle(self, title):
        self._title = title
        self.frame.SetTitle(title)

    def title(self):
        """
        Returns the title if ever set through this wrapper.

        The QCollapsibleFrame is unable to return its title itself!
        :rtype: str
        """
        return self._title

    def showEvent(self, event):
        """
        Piggypacked so this can be arranged via QDesigner.
        Here we arrange a given layout to be parented to the actual frame widget.
        """
        if not self._layout_done:
            given_layout = self.layout()
            # there was a layout assigned but we didn't record it yet
            if given_layout is not None and self.frame_layout is None:
                self.frame_layout = given_layout
                self.frame_widget.setLayout(self.frame_layout)

            # self.frame_layout = self.frame_widget.layout()
            self.setLayout(self.outer_layout)
            self._layout_done = True
        super(CollapsibleFrame, self).showEvent(event)

    def set_widget(self, widget):
        if widget.parent() is None:
            raise RuntimeError('The widget for the QCollapsibleFrame cannot be set to '
                               'a widget without a parent! Qt will actually crash when doing so!')
        self.frame.SetWidget(widget)

    def set_collapsed(self, state):
        """
        Expands or collapses the frame widget.

        :param bool state: Collapse state. True: collapsed, False: expanded.
        """
        self.frame.SetCollapsed(state)

    def setFlat(self, state):
        """
        Translates to the set_collapsed function. Implemented so you can set the
        collapsed/expanded state with the groupBox widgit from within QDesigner.

        :param bool state: Collapse state. True: collapsed, False: expanded.
        """
        self.frame.SetCollapsed(state)

    def set_closable(self, state):
        """
        Makes the close-x thingy visible or invisible.

        :param bool state: Visibility of the close-x. True: visible, False: hidden.
        """
        self.frame.SetClosable(state)

    def setCheckable(self, state):
        """
        Translates to the set_closable function. Implemented so you can set the
        "close-me-X"-state with the groupBox widgit from within QDesigner.

        :param bool state: Visibility of the close-x. True: visible, False: hidden.
        """
        self.frame.SetClosable(state)

    def setFont(self, font):
        raise NotImplementedError("Unfortunately QCollapsibleFrame does not support setting its font :(")

    def _show_event_handler(self, event):
        self.expanded.emit()
        self.toggled.emit(True)
        return self._frame_widget_show_event(event)

    def _hide_event_handler(self, event):
        self.collapsed.emit()
        self.toggled.emit(False)
        return self._frame_widget_hide_event(event)

    def _on_x_click(self, _frame_widget):
        self.x_clicked.emit(self)

    # to show a more useful widget in QDesigner
    _designer_scratchpad_class = QtWidgets.QGroupBox


if __name__ == '__main__':
    import crypy.paths
    widgets_path = crypy.paths.get_python_apps('Examples', 'widgets')
    crypy.paths.add_to_sys_path(widgets_path)
    import collapsible_frame_example
    collapsible_frame_example.FramesExample.run_standalone()
