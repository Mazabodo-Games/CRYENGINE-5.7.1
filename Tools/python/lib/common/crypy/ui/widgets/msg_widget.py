"""
Copyright 2001-2019 Crytek GmbH / Crytek Group. All rights reserved.
"""
from CrySide import QtWidgets, QtCore
from crypy.common import Singleton
from crypy.ui.cryicon import CryIcon


class MsgWidget(QtWidgets.QGroupBox):
    def __init__(self, parent):
        super(MsgWidget, self).__init__(parent)

        self.icon_size = 26

        self.setAlignment(QtCore.Qt.AlignCenter)
        self.horizontalLayout = QtWidgets.QHBoxLayout(self)
        self.icon_label = QtWidgets.QLabel(self)
        self.icon_label.setMinimumSize(QtCore.QSize(16, 16))
        self.icon_label.setText("")
        self.icon_label.setAlignment(
            QtCore.Qt.AlignRight | QtCore.Qt.AlignTrailing | QtCore.Qt.AlignVCenter)
        self.horizontalLayout.addWidget(self.icon_label)

        self.msg_label = QtWidgets.QLabel(self)
        self.msg_label.setAlignment(
            QtCore.Qt.AlignLeading | QtCore.Qt.AlignLeft | QtCore.Qt.AlignVCenter)
        self.msg_label.setWordWrap(True)
        self.horizontalLayout.addWidget(self.msg_label)
        self.horizontalLayout.setStretch(1, 1)
        self.horizontalLayout.setSpacing(16)

        self._pix_map = {}
        self.info()

    def error(self, msg=''):
        self._set_data(msg, Icon().error)

    def success(self, msg=''):
        self._set_data(msg, Icon().tick)

    def info(self, msg=''):
        self._set_data(msg, Icon().info)

    def question(self, msg=''):
        self._set_data(msg, Icon().question)

    def _set_data(self, msg, icon):
        pixmap = self._pix_map.setdefault(
            icon, icon.pixmap(QtCore.QSize(self.icon_size, self.icon_size)))

        self.show()
        self.msg_label.setText(msg)
        self.icon_label.setPixmap(pixmap)

        QtWidgets.QApplication.instance().processEvents()


class Icon(Singleton):
    def __init__(self):
        self.info = CryIcon('icons:Dialogs/dialog-warning.ico')
        self.error = CryIcon('icons:Dialogs/dialog-error.ico')
        self.tick = CryIcon('icons:General/Tick.ico')
        self.question = CryIcon('icons:Dialogs/dialog-question.ico')


if __name__ == '__main__':
    # pylint: disable=ungrouped-imports
    from crypy.ui.widgets import _example_runner
    _example_runner.run_widgets()
