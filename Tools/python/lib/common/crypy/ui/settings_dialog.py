"""
Copyright 2001-2020 Crytek GmbH / Crytek Group. All rights reserved.
"""
from CrySide import QtCore, QtWidgets

from crypy.ui.dialog import Dialog
from crypy.ui.widgets.settings_editor import SettingsEditor


class SettingsDialog(Dialog):

    def __init__(self, settings_classes, parent=None, title=""):
        """
        :param settings_classes: The settings classes to display in the dialog. Accepts either a single settings class, or a list of settings classes.
        :type settings_classes: type, list of type
        """
        super(SettingsDialog, self).__init__(parent)

        if isinstance(settings_classes, list):
            self._settings_classes = settings_classes
        else:
            self._settings_classes = [settings_classes]

        self.settings_editors = []

        # Setup UI
        if title:
            self.setWindowTitle(title)
        elif parent:
            self.setWindowTitle(parent.windowTitle() + " Settings")

        self.setLayout(QtWidgets.QVBoxLayout())

        self.scroll_area = QtWidgets.QScrollArea(self)
        self.scroll_area.setSizePolicy(QtWidgets.QSizePolicy.MinimumExpanding, QtWidgets.QSizePolicy.Expanding)
        self.scroll_area.setHorizontalScrollBarPolicy(QtCore.Qt.ScrollBarAlwaysOff)
        self.scroll_area.setVerticalScrollBarPolicy(QtCore.Qt.ScrollBarAsNeeded)
        self.scroll_area.setWidgetResizable(True)
        self.layout().addWidget(self.scroll_area)

        scroll_area_contents = QtWidgets.QFrame(self)
        self.scroll_area_contents_layout = QtWidgets.QVBoxLayout()
        scroll_area_contents.setLayout(self.scroll_area_contents_layout)
        self.scroll_area.setWidget(scroll_area_contents)

        for setting_class in self._settings_classes:
            setting_editor = SettingsEditor(self, setting_class)
            self.settings_editors.append(setting_editor)
            self.scroll_area_contents_layout.addWidget(setting_editor)

        ok_cancel_button_layout = QtWidgets.QHBoxLayout()
        self.layout().addLayout(ok_cancel_button_layout)

        ok_cancel_button_layout.addItem(QtWidgets.QSpacerItem(0, 0, QtWidgets.QSizePolicy.Expanding, QtWidgets.QSizePolicy.Fixed))

        self.ok_button = QtWidgets.QPushButton("Ok", self)
        self.ok_button.clicked.connect(self._ok_clicked)
        ok_cancel_button_layout.addWidget(self.ok_button)

        self.cancel_button = QtWidgets.QPushButton("Cancel", self)
        self.cancel_button.clicked.connect(self.reject)
        ok_cancel_button_layout.addWidget(self.cancel_button)

    def _ok_clicked(self):
        for setting_editor in self.settings_editors:
            setting_editor.apply()

        self.accept()
