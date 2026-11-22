"""
Copyright 2001-2018 Crytek GmbH / Crytek Group. All rights reserved.

Note: Multiple Inheritance was rolled back because
it was impossible to fix for PySide2.
"""
from CrySide import QtWidgets, QtCore
from crypy.ui.widgets.list_view import ListView


class CatchedSpinBox(QtWidgets.QDoubleSpinBox):
    def __init__(self, parent=None, *args, **kwargs):
        super(CatchedSpinBox, self).__init__(parent, *args, **kwargs)
        self.setFocusPolicy(QtCore.Qt.StrongFocus)

    def focusInEvent(self, event):
        self.setFocusPolicy(QtCore.Qt.WheelFocus)
        super(CatchedSpinBox, self).focusInEvent(event)

    def focusOutEvent(self, event):
        self.setFocusPolicy(QtCore.Qt.StrongFocus)
        super(CatchedSpinBox, self).focusOutEvent(event)

    def wheelEvent(self, event):
        if self.hasFocus():
            return super(CatchedSpinBox, self).wheelEvent(event)
        else:
            event.ignore()


class CatchedListView(ListView):
    def __init__(self, parent=None, *args, **kwargs):
        super(CatchedListView, self).__init__(parent, *args, **kwargs)
        self.setFocusPolicy(QtCore.Qt.StrongFocus)

    def focusInEvent(self, event):
        self.setFocusPolicy(QtCore.Qt.WheelFocus)
        super(CatchedListView, self).focusInEvent(event)

    def focusOutEvent(self, event):
        self.setFocusPolicy(QtCore.Qt.StrongFocus)
        super(CatchedListView, self).focusOutEvent(event)

    def wheelEvent(self, event):
        if self.hasFocus():
            return super(CatchedListView, self).wheelEvent(event)
        else:
            event.ignore()

    _designer_scratchpad_class = QtWidgets.QListView


if __name__ == '__main__':
    import crypy.paths
    crypy.paths.add_to_sys_path(crypy.paths.get_python_apps('Examples'))
    import widgets.scroll_catcher_example
    widgets.scroll_catcher_example.show()
