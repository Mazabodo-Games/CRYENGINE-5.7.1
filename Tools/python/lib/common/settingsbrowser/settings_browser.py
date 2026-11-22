from functools import partial

from CrySide import QtCore, QtWidgets

import crypy.ui
import crypy.file
import crypy.settings
from crypy.settings.settings_common import SettingsDirectory
from crypy.ui.widgets import path_field, settings_editor


class TestSettings(crypy.settings.SettingsClass):

    int_value = 42
    int_value_ = crypy.settings.IntSetting(name="Int Value",
                                           tooltip="An int value.",
                                           user_editable=True)

    float_value = 3.14
    float_value_ = crypy.settings.FloatSetting(name="Float Value",
                                               tooltip="A float value.",
                                               user_editable=True)

    string_value = 'yarn'
    string_value_ = crypy.settings.StringSetting(name="String Value",
                                                 tooltip="A string value.",
                                                 user_editable=True)

    bool_value = False
    bool_value_ = crypy.settings.BoolSetting(name="Boolean Value",
                                             tooltip="A boolean value.",
                                             user_editable=True)


class SettingsBrowser(crypy.ui.ToolWindow):
    def __init__(self):
        super(SettingsBrowser, self).__init__()

        self.active_settings_editor = None
        self.editors_with_pending_changes = {}

        self.centralWidget().setLayout(QtWidgets.QVBoxLayout())

        listview_scrollarea_splitter = QtWidgets.QSplitter()
        listview_scrollarea_splitter.setChildrenCollapsible(False)
        listview_scrollarea_splitter.setOrientation(QtCore.Qt.Horizontal)
        self.centralWidget().layout().addWidget(listview_scrollarea_splitter)

        self.settings_list_widget = QtWidgets.QListWidget(listview_scrollarea_splitter)
        self.settings_list_widget.setSizePolicy(QtWidgets.QSizePolicy.Maximum,
                                                QtWidgets.QSizePolicy.Expanding)
        items = [i.encode('utf8') for i in crypy.settings.SettingsManager.get_setting_class_keys()]
        self.settings_list_widget.addItems(sorted(items, key=str.lower))
        self.settings_list_widget.currentTextChanged.connect(self._select_setting)

        scroll_layout_widget = QtWidgets.QWidget(listview_scrollarea_splitter)
        scroll_layout = QtWidgets.QVBoxLayout(scroll_layout_widget)
        self.setting_path_widget = path_field.FileField(label='SettingsClass file:', changable=False)
        scroll_layout.addWidget(self.setting_path_widget)

        self.scroll_area = QtWidgets.QScrollArea(self)
        self.scroll_area.setSizePolicy(QtWidgets.QSizePolicy.MinimumExpanding, QtWidgets.QSizePolicy.Expanding)
        self.scroll_area.setHorizontalScrollBarPolicy(QtCore.Qt.ScrollBarAlwaysOff)
        self.scroll_area.setVerticalScrollBarPolicy(QtCore.Qt.ScrollBarAsNeeded)
        self.scroll_area.setWidgetResizable(True)
        scroll_layout.addWidget(self.scroll_area)

        listview_scrollarea_splitter.setSizes([1, 3])

        apply_revert_button_layout = QtWidgets.QHBoxLayout()
        self.centralWidget().layout().addLayout(apply_revert_button_layout)

        apply_revert_button_layout.addItem(QtWidgets.QSpacerItem(0, 0, QtWidgets.QSizePolicy.Expanding, QtWidgets.QSizePolicy.Fixed))

        self.apply_button = QtWidgets.QPushButton("Apply", self)
        self.apply_button.clicked.connect(self.apply_changes)
        apply_revert_button_layout.addWidget(self.apply_button)

        self.revert_button = QtWidgets.QPushButton("Revert", self)
        self.revert_button.clicked.connect(self.revert_changes)
        apply_revert_button_layout.addWidget(self.revert_button)

        self.update_apply_revert_buttons()

        icon = crypy.ui.CryIcon('icons:General/Folder.ico')
        for text, path in [
                ('Goto Crytek AppData Settings Dir', crypy.paths.get_cry_appdata_local('settings')),
                ('Goto Crytek Roaming Settings Dir', crypy.paths.get_cry_appdata_roaming('settings')),
                ('Goto Crytek Program Data Settings Dir', crypy.paths.get_cry_program_data('settings'))]:
            self.menuBar().file_menu.addAction(icon, text, partial(crypy.file.explore, path))

    def sizeHint(self):
        return QtCore.QSize(500, 500)

    def apply_changes(self):
        if self.active_settings_editor:
            for editor in self.editors_with_pending_changes.itervalues():
                editor.apply()

            self.editors_with_pending_changes.clear()

            self.active_settings_editor.apply()
            self.update_apply_revert_buttons()

    def revert_changes(self):
        if self.active_settings_editor:
            for editor in self.editors_with_pending_changes.itervalues():
                editor.revert()

            self.editors_with_pending_changes.clear()

            self.active_settings_editor.revert()
            self.update_apply_revert_buttons()

    def update_apply_revert_buttons(self):
        if (self.active_settings_editor and self.active_settings_editor.has_pending_changes())\
                or self.editors_with_pending_changes:
            self.apply_button.setEnabled(True)
            self.revert_button.setEnabled(True)
        else:
            self.apply_button.setEnabled(False)
            self.revert_button.setEnabled(False)

    def _select_setting(self, setting_key):
        settings_class_path = SettingsDirectory.module_paths.get(setting_key, '')
        self.setting_path_widget.set_path(settings_class_path)

        if self.active_settings_editor and self.active_settings_editor.has_pending_changes():
            self.editors_with_pending_changes[self.active_settings_editor.setting_key] = self.active_settings_editor
            self.active_settings_editor.hide()
            # Take ownership of the widget, so it will not be deleted.
            self.scroll_area.takeWidget()

        self.active_settings_editor = self.editors_with_pending_changes.get(setting_key)
        if not self.active_settings_editor:
            setting_class = crypy.settings.SettingsManager.get_settings_class(setting_key)
            self.active_settings_editor = settings_editor.SettingsEditor(
                self, setting_class, show_non_user_editable=True)
            self.active_settings_editor.value_changed.connect(
                self.update_apply_revert_buttons)

        self.scroll_area.setWidget(self.active_settings_editor)
        self.update_apply_revert_buttons()

    def closeEvent(self, e):
        TestSettings.save()


if __name__ == '__main__':
    SettingsBrowser.run_standalone()
