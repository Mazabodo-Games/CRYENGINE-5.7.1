"""
Copyright 2001-2016 Crytek GmbH / Crytek Group. All rights reserved.
"""
import sys
import crypy.ui
from crypy.ui.dialog import Dialog
from CrySide import QtGui, QtCore, QtWidgets
from crypy.user_apps import AppVersion

from running_instances import ServerAppInstance


class ToolButton(QtWidgets.QPushButton):

    def __init__(self, version, parent=None):
        """
        :param crypy.user_apps.user_app.AppVersion version:
        :param CrySide.QtGui.QObject parent:
        """
        super(ToolButton, self).__init__(parent)
        self._version = version
        self._construct_ui()

    def _construct_ui(self):
        self.gridLayout = QtWidgets.QGridLayout(self)
        self.setLayout(self.gridLayout)
        self.lbl_icon = QtWidgets.QLabel(self)
        self.lbl_icon.setSizePolicy(QtWidgets.QSizePolicy(QtWidgets.QSizePolicy.Maximum, QtWidgets.QSizePolicy.Preferred))
        self.gridLayout.addWidget(self.lbl_icon, 0, 0, 2, 1)
        self.lbl_version_name = QtWidgets.QLabel(self)
        self.gridLayout.addWidget(self.lbl_version_name, 1, 2, 1, 1)
        label = QtWidgets.QLabel(self)
        label.setSizePolicy(QtWidgets.QSizePolicy(QtWidgets.QSizePolicy.Maximum, QtWidgets.QSizePolicy.Preferred))
        label.setText("Version:")
        self.gridLayout.addWidget(label, 1, 1, 1, 1)
        self.lbl_app_path = QtWidgets.QLabel(self)
        self.gridLayout.addWidget(self.lbl_app_path, 0, 1, 1, 4)

        self.icon = crypy.ui.CryIcon("icons:Navigation/Tools_Link.ico")
        if isinstance(self._version, ServerAppInstance):
            name = self._version.name
            version = self._version.version
            ico_mode = QtGui.QIcon.Mode.Normal
        else:
            version = self._version.name
            name = self._version.path
            ico_mode = QtGui.QIcon.Mode.Disabled

        self.lbl_version_name.setText(version)
        self.lbl_app_path.setText(name)

        self.pixmap = self.icon.pixmap(32, 32, ico_mode)
        self.lbl_icon.setPixmap(self.pixmap)

        self.setMinimumHeight(50)
        self.setMinimumWidth(300)
        self.setSizePolicy(QtWidgets.QSizePolicy(QtWidgets.QSizePolicy.Minimum, QtWidgets.QSizePolicy.Fixed))


class Chooser(Dialog):

    def __init__(self, app_name, known_versions, running_instances, version=None, parent=None):
        """
        :param crypy.user_apps.user_app.UserApp app:
        :param CrySide.QtGui.QObject parent:
        """
        super(Chooser, self).__init__(parent)
        self.setWindowTitle('Walkietalkie App Chooser')
        self.setWindowIcon(QtGui.QIcon(":CrypyUI/gfx/editor_icon.ico"))
        self._versions = []
        self._picked = None
        self.ui.add_widget.hide()
        for arr in [known_versions, running_instances]:
            for item in arr:
                self._add_version(item)
        app_name = "Connect to %s" % app_name
        if version:
            app_name += " %s" % version
            self.ui.btn_add.hide()
            if not len(known_versions):
                self.ui.add_widget.setVisible(True)
                for ctrl in [self.ui.lineEdit_2, self.ui.lineEdit_3]:
                    ctrl.setEnabled(False)
                    ctrl.setText(version)

        self.ui.label.setText(app_name)
        self.ui.pushButton_2.clicked.connect(self.browse_clicked)
        self.ui.pushButton.clicked.connect(self.add_clicked)
        self.ui.btn_cancel.clicked.connect(self.reject)
        self.ui.btn_add.toggled.connect(self.ui.add_widget.setVisible)

    @property
    def picked(self):
        return self._picked

    def _add_version(self, version):
        self._versions.append(version)
        btn = ToolButton(version, parent=self)
        btn.clicked.connect(self.button_clicked)
        self.ui.buttons_layout.insertWidget(0, btn)

    @QtCore.Slot()
    def add_clicked(self):
        text = self.ui.lineEdit.text()
        if not text:
            QtWidgets.QMessageBox.critical(self, "Path is empty", "Path to custom tool version has to be specified.")
            return
        else:
            text = text.replace("/", "\\")

        file_name_lq = text.lower()
        for ver in self._versions:
            if file_name_lq == ver.path.lower():
                QtWidgets.QMessageBox.critical(self, "Duplicate", "Path specified is duplicated")
                return
        self._add_version(AppVersion(self.ui.lineEdit_3.text(), self.ui.lineEdit_2.text(), text))

        self.ui.lineEdit.setText("")

    @QtCore.Slot()
    def browse_clicked(self):
        file_name, _ = QtWidgets.QFileDialog.getOpenFileName(self, "Open Image", "", "Executable Files (*.exe)")  # type: str
        if file_name:
            self.ui.lineEdit.setText(file_name)

    @QtCore.Slot()
    def button_clicked(self):
        self._picked = self.sender()._version
        self.accept()


if __name__ == '__main__':
    app = QtWidgets.QApplication(sys.argv)
    from crypy import walkietalkie
    from crypy import user_apps
    app_name = 'Maya'
    app = user_apps.get_app(app_name)
    known_v, newest_v, running_inst = walkietalkie._get_app_versions(app, None)
    dialog = Chooser(app_name, known_v, running_inst)
    dialog.exec_()
