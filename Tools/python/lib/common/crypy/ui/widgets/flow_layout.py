"""
PyQt4 port of the layouts/flowlayout example from Qt v4.x
Taken from https://github.com/PySide/Examples/blob/master/examples/layouts/flowlayout.py

Copyright 2001-2016 Crytek GmbH / Crytek Group. All rights reserved.
"""
from CrySide import QtCore, QtWidgets


class FlowLayout(QtWidgets.QLayout):

    def __init__(self, parent=None, margin=0, spacing=0):
        """
        Layout that dynamically arranges it's children like text wrap, so according
        to the available horizontal space over lapping child widgets are put to the next line.
        See for docs on QLayout goto: pyside.github.io/docs/pyside/PySide/QtGui/QLayout.html

        :param QObject parent: parent widget if any
        :param int margin: amount of pixels around the arrangement
        :param int spacing: amount of pixels between the child widgets
        """
        super(FlowLayout, self).__init__(parent)
        self.set_margins(margin)
        self.setSpacing(spacing)
        self.item_list = []

    def __del__(self):
        item = self.takeAt(0)
        while item:
            item = self.takeAt(0)

    def addItem(self, item):
        self.item_list.append(item)

    def count(self):
        return len(self.item_list)

    def itemAt(self, index):
        if index >= 0 and index < len(self.item_list):
            return self.item_list[index]

        return None

    def takeAt(self, index):
        if index >= 0 and index < len(self.item_list):
            return self.item_list.pop(index)

        return None

    def expandingDirections(self):
        return QtCore.Qt.Orientations(QtCore.Qt.Orientation(0))

    def hasHeightForWidth(self):
        return True

    def heightForWidth(self, width):
        height = self._do_layout(QtCore.QRect(0, 0, width, 0), True)
        return height

    def setGeometry(self, rect):
        super(FlowLayout, self).setGeometry(rect)
        self._do_layout(rect, False)

    def sizeHint(self):
        return self.minimumSize()

    def minimumSize(self):
        size = QtCore.QSize()

        for item in self.item_list:
            size = size.expandedTo(item.minimumSize())
        margins = self.contentsMargins()
        size += QtCore.QSize(margins.top() + margins.bottom(),
                             margins.left() + margins.right())
        return size

    def _do_layout(self, rect, test_only):
        margins = self.contentsMargins()
        policy = QtWidgets.QSizePolicy

        x = rect.x() + margins.left()
        y = rect.y() + margins.top()
        line_height = 0

        for item in self.item_list:
            wid = item.widget()
            space_x = self.spacing() + wid.style().layoutSpacing(
                policy.PushButton, policy.PushButton, QtCore.Qt.Horizontal)
            space_y = self.spacing() + wid.style().layoutSpacing(
                policy.PushButton, policy.PushButton, QtCore.Qt.Vertical)
            next_x = x + item.sizeHint().width() + space_x
            if next_x - space_x > rect.right() - margins.right() and line_height > 0:
                x = rect.x() + margins.left()
                y = y + line_height + space_y
                next_x = x + item.sizeHint().width() + space_x
                line_height = 0

            if not test_only:
                item.setGeometry(QtCore.QRect(QtCore.QPoint(x, y), item.sizeHint()))

            x = next_x
            line_height = max(line_height, item.sizeHint().height())

        return y + line_height - rect.y() + margins.bottom()

    def set_margins(self, value):
        self.setContentsMargins(value, value, value, value)


if __name__ == '__main__':
    import crypy.paths
    crypy.paths.add_to_sys_path(crypy.paths.get_python_apps('Examples', 'widgets'))
    import flow_layout_example
    flow_layout_example.show()
