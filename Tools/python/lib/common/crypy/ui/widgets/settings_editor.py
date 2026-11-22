"""
Copyright 2001-2016 Crytek GmbH / Crytek Group. All rights reserved.
"""
from CrySide import QtCore, QtWidgets

import crypy.settings


class SettingsEditor(QtWidgets.QWidget):
    # : Signal emitted when "has_pending_changes" changes.
    value_changed = QtCore.Signal(bool)

    def __init__(self, parent, setting_class=None, show_non_user_editable=False):
        super(SettingsEditor, self).__init__(parent)
        self.setSizePolicy(QtWidgets.QSizePolicy.Minimum, QtWidgets.QSizePolicy.Maximum)

        self._show_non_user_editable = show_non_user_editable

        self.setLayout(QtWidgets.QFormLayout())
        self._setting_class = None
        self._setting_edits = []
        self._set_setting_class(setting_class)

    @property
    def setting_key(self):
        return self._setting_class.key

    def apply(self):
        for setting_edit in self._setting_edits:
            setting_edit.apply_value()

        self._setting_class.save()

    def revert(self):
        for setting_edit in self._setting_edits:
            setting_edit.revert_value()

    def has_pending_changes(self):
        for setting_edit in self._setting_edits:
            if setting_edit.pending_change():
                return True
        return False

    def _set_setting_class(self, setting_class):
        self._setting_class = setting_class
        layout = self.layout()

        if setting_class is None:
            label_widget = QtWidgets.QLabel('Settings Class could not be fetched!')
            layout.addWidget(label_widget)
        else:
            settings_dict = setting_class.get_settings()
            for setting in sorted(settings_dict.values(), key=lambda x: x.name.lower()):
                if not self._show_non_user_editable and not setting.user_editable:
                    continue

                edit_widget_class = _SETTINGS_MAP.get(type(setting))
                if edit_widget_class:
                    edit_widget = edit_widget_class(setting, self)
                    edit_widget.changed.connect(self.value_changed.emit)
                    label_widget = QtWidgets.QLabel(setting.name or setting.setting_key)
                    label_widget.setToolTip(setting.tooltip)
                    edit_widget.setToolTip(setting.tooltip)
                    edit_widget.setSizePolicy(
                        QtWidgets.QSizePolicy.Minimum, QtWidgets.QSizePolicy.Fixed)
                    layout.addRow(label_widget, edit_widget)
                    self._setting_edits.append(edit_widget)


class SettingEdit(object):

    def __init__(self, setting):
        super(SettingEdit, self).__init__()

        self.setting = setting
        self.revert_value()

    def apply_value(self):
        raise NotImplementedError

    def revert_value(self):
        raise NotImplementedError

    def pending_change(self):
        raise NotImplementedError


class _IntEdit(QtWidgets.QSpinBox, SettingEdit):
    changed = QtCore.Signal(int)

    def __init__(self, setting, parent=None):
        QtWidgets.QSpinBox.__init__(self, parent)
        self.setMinimum(setting.minimum)
        self.setMaximum(setting.maximum)
        SettingEdit.__init__(self, setting)
        self.valueChanged.connect(self.changed.emit)

    def apply_value(self):
        self.setting.value = self.value()

    def revert_value(self):
        self.setValue(self.setting.value)

    def pending_change(self):
        return self.value() != self.setting.value


class _FloatEdit(QtWidgets.QDoubleSpinBox, SettingEdit):
    changed = QtCore.Signal(float)

    def __init__(self, setting, parent=None):
        QtWidgets.QDoubleSpinBox.__init__(self, parent)
        self.setMinimum(setting.minimum)
        self.setMaximum(setting.maximum)
        SettingEdit.__init__(self, setting)
        self.valueChanged.connect(self.changed.emit)

    def apply_value(self):
        self.setting.value = self.value()

    def revert_value(self):
        self.setValue(self.setting.value)

    def pending_change(self):
        return self.value() != self.setting.value


class _StringEdit(QtWidgets.QLineEdit, SettingEdit):
    changed = QtCore.Signal(str)

    def __init__(self, setting, parent=None):
        QtWidgets.QLineEdit.__init__(self, parent)
        SettingEdit.__init__(self, setting)
        self.textChanged.connect(self.changed.emit)

    def apply_value(self):
        self.setting.value = self.text()

    def revert_value(self):
        self.setText(self.setting.value)

    def pending_change(self):
        return self.text() != self.setting.value


class _BoolEdit(QtWidgets.QCheckBox, SettingEdit):
    changed = QtCore.Signal(bool)

    def __init__(self, setting, parent=None):
        QtWidgets.QCheckBox.__init__(self, parent)
        SettingEdit.__init__(self, setting)
        self.stateChanged.connect(self.changed.emit)

    def apply_value(self):
        self.setting.value = self.isChecked()

    def revert_value(self):
        self.setChecked(self.setting.value)

    def pending_change(self):
        return self.isChecked() != self.setting.value


_SETTINGS_MAP = {
    crypy.settings.BoolSetting: _BoolEdit,
    crypy.settings.IntSetting: _IntEdit,
    crypy.settings.FloatSetting: _FloatEdit,
    crypy.settings.StringSetting: _StringEdit}


if __name__ == '__main__':
    from settingsbrowser.settings_browser import SettingsBrowser
    SettingsBrowser.run_standalone()
