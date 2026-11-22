"""
Module containing usable setting types. See crypy.settings.__init__ for more info.

Copyright 2001-2016 Crytek GmbH / Crytek Group. All rights reserved.
"""
import sys
from .scope import EScope
from ._settings_common import BaseSetting
from crypy.common import RollingList
from crypy.util.five import STRING_TYPES


# Disable too many arguments (settings constructors take a lot)
# pylint: disable=R0913


class _NumberSetting(BaseSetting):
    """
    Base class used to store a numerical value.
    """

    def __init__(self, name, tooltip, scope, user_editable, read_only, save_if_default, minimum, maximum, value_type):
        super(_NumberSetting, self).__init__(name, tooltip, scope, user_editable, read_only, save_if_default, value_type)
        if not isinstance(minimum, self.value_type):
            raise TypeError("Minimum value is " + str(type(minimum)) + " and not of type " + str(self.value_type))
        if not isinstance(maximum, self.value_type):
            raise TypeError("Maximum value is " + str(type(maximum)) + " and not of type " + str(self.value_type))
        self._minimum = minimum
        self._maximum = maximum

    @property
    def minimum(self):
        """
        Read-only property to retrieve the setting's minimum value
        """
        return self._minimum

    @property
    def maximum(self):
        """
        Read-only property to retrieve the setting's maximum value
        """
        return self._maximum


class FloatSetting(_NumberSetting):
    """
    Setting that stores a floating point value
    """

    def __init__(self, name='', tooltip=None, scope=EScope.UserLocal,
                 user_editable=False, read_only=False, save_if_default=False,
                 minimum=sys.float_info.min, maximum=sys.float_info.max):
        """
        :param str name: Name of the setting.
        :param str tooltip: Tooltip displayed in the settings menu.
        :param Escope scope: Setting scope. see EScope.
        :param bool user_editable: If true, will appear in the options menu.
        :param bool read_only: Cannot be set via code, only in the options menu.
        :param bool save_if_default: Save data to file, even if it's the default value.
        :param float minimum: Minimum value of this setting.
        :param float maximum: Maximum value of this setting.
        """
        super(FloatSetting, self).__init__(
            name, tooltip, scope, user_editable, read_only, save_if_default,
            minimum, maximum, float)

    def bind(self, widget):
        """
        Binds a widget to this setting.

        :param QSpinbox widget: Widget to bind to setting.
        """
        from CrySide import QtWidgets
        import _widget_binders

        if isinstance(widget, QtWidgets.QDoubleSpinBox):
            _widget_binders.bind_spinbox(widget, self)
        else:
            super(FloatSetting, self).bind(widget)


class IntSetting(_NumberSetting):
    """
    Setting that stores an integral value
    """

    def __init__(self, name='', tooltip=None, scope=EScope.UserLocal,
                 user_editable=False, read_only=False, save_if_default=False,
                 minimum=-2147483648, maximum=2147483647):
        """
        :param str name: Name of the setting.
        :param str tooltip: Tooltip displayed in the settings menu.
        :param EScope scope: Setting scope. see EScope.
        :param bool user_editable: If true, will appear in the options menu.
        :param bool read_only: Cannot be set via code, only in the options menu.
        :param bool save_if_default: Save data to file, even if it's the default value.
        :param int minimum: Minimum value of this setting.
        :param int maximum: Maximum value of this setting.
        """
        import numbers
        super(IntSetting, self).__init__(
            name, tooltip, scope, user_editable, read_only, save_if_default,
            minimum, maximum, numbers.Integral)

    def bind(self, widget):
        """
        Binds a widget to this setting.

        :param QSpinbox widget: Widget to bind to setting.
        """
        from CrySide import QtWidgets
        import _widget_binders

        if isinstance(widget, QtWidgets.QSpinBox):
            _widget_binders.bind_spinbox(widget, self)
        elif isinstance(widget, QtWidgets.QTabWidget):
            _widget_binders.bind_tabwidget(widget, self)
        elif isinstance(widget, QtWidgets.QComboBox):
            _widget_binders.bind_combobox_int(widget, self)
        elif isinstance(widget, list) and all([isinstance(w, QtWidgets.QRadioButton) for w in widget]):
            _widget_binders.bind_radiobuttons(widget, self)
        else:
            super(IntSetting, self).bind(widget)


class BoolSetting(BaseSetting):
    """
    Setting that stores a boolean value
    """

    def __init__(self, name='', tooltip=None, scope=EScope.UserLocal,
                 user_editable=False, read_only=False, save_if_default=False):
        """
        :param str name: Name of the setting.
        :param str tooltip: Tooltip displayed in the settings menu.
        :param EScope scope: Setting scope. see EScope.
        :param bool user_editable: If true, will appear in the options menu.
        :param bool read_only: Cannot be set via code, only in the options menu.
        :param bool save_if_default: Save data to file, even if it's the default value.
        """
        super(BoolSetting, self).__init__(name, tooltip, scope, user_editable,
                                          read_only, save_if_default, bool)

    def bind(self, widget):
        """
        Binds a widget to this setting.

        :param QCheckBox widget: Widget to bind to setting.
        """
        from CrySide import QtWidgets
        import _widget_binders
        from crypy.ui.widgets.expandable_frame import ExpandableFrame

        if isinstance(widget, (QtWidgets.QCheckBox, QtWidgets.QGroupBox)):
            _widget_binders.bind_checkbox(widget, self)
        elif isinstance(widget, QtWidgets.QAction):
            _widget_binders.bind_action(widget, self)
        elif isinstance(widget, ExpandableFrame):
            _widget_binders.bind_expandable_frame(widget, self)
        else:
            super(BoolSetting, self).bind(widget)


class StringSetting(BaseSetting):
    """
    Setting that stores a string value
    """

    def __init__(self, name='', tooltip=None, scope=EScope.UserLocal,
                 user_editable=False, read_only=False, save_if_default=False):
        """
        :param str name: Name of the setting.
        :param str tooltip: Tooltip displayed in the settings menu.
        :param EScope scope: Setting scope. see EScope.
        :param bool user_editable: If true, will appear in the options menu.
        :param bool read_only: Cannot be set via code, only in the options menu.
        :param bool save_if_default: Save data to file, even if it's the default value.
        """
        super(StringSetting, self).__init__(
            name, tooltip, scope, user_editable, read_only, save_if_default,
            STRING_TYPES[0])

    def bind(self, widget):
        """
        Binds a widget to this setting.

        :param widget: Widget to bind to setting.
        :type widget: QLineEdit, QTextEdit
        """
        from CrySide import QtWidgets
        import _widget_binders
        from crypy.ui.widgets.path_field import FileField, DirectoryField
        from crypy.ui.widgets.p4_path_widgets import P4PathField

        if isinstance(widget, QtWidgets.QLineEdit):
            _widget_binders.bind_lineedit(widget, self)
        elif isinstance(widget, QtWidgets.QTextEdit):
            _widget_binders.bind_textedit(widget, self)
        elif isinstance(widget, (FileField, DirectoryField, P4PathField)):
            _widget_binders.bind_path_field(widget, self)
        else:
            super(StringSetting, self).bind(widget)


class _ReferenceSetting(BaseSetting):
    """
    Setting that stores a value held by reference.
    Has special handling for making sure values are deep copied for
    determining cleanliness against previously saved values.
    """

    def __init__(self, name, tooltip, scope, user_editable, read_only,
                 save_if_default, value_type):
        super(_ReferenceSetting, self).__init__(name, tooltip, scope, user_editable,
                                                read_only, save_if_default, value_type)

    def mark_clean(self):
        """
        Called from settings class when this setting has been saved to disk or loaded from disk.
        Reference settings make a copy of their current values when marked clean,
        since the contents of the value can change, without the value itself being changed.
        """
        from copy import deepcopy
        self._last_saved_value = deepcopy(self.value)


class DictSetting(_ReferenceSetting):
    """
    Setting that stores a dictionary.
    """

    def __init__(self, name='', tooltip=None, scope=EScope.UserLocal,
                 user_editable=False, read_only=False, save_if_default=False):
        """
        :param str name: Name of the setting.
        :param str tooltip: Tooltip displayed in the settings menu.
        :param EScope scope: Setting scope. see EScope.
        :param bool user_editable: If true, will appear in the options menu.
        :param bool read_only: Cannot be set via code, only in the options menu.
        :param bool save_if_default: Save data to file, even if it's the default value.
        """
        super(DictSetting, self).__init__(name, tooltip, scope, user_editable,
                                          read_only, save_if_default, dict)


class ListSetting(_ReferenceSetting):
    """
    Setting that stores a List.
    """

    def __init__(self, name='', tooltip=None, scope=EScope.UserLocal,
                 user_editable=False, read_only=False, save_if_default=False):
        """
        :param str name: Name of the setting.
        :param str tooltip: Tooltip displayed in the settings menu.
        :param EScope scope: Setting scope. see EScope.
        :param bool user_editable: If true, will appear in the options menu.
        :param bool read_only: Cannot be set via code, only in the options menu.
        :param bool save_if_default: Save data to file, even if it's the default value.
        """

        super(ListSetting, self).__init__(name, tooltip, scope, user_editable,
                                          read_only, save_if_default, list)

    def bind(self, widget):
        """
        Binds a widget to this setting.

        :param QtWidgets.QWidget widget: Widget to bind to setting.
        """
        from CrySide import QtWidgets
        import _widget_binders
        from crypy.ui.widgets import tag_field

        if isinstance(widget, QtWidgets.QListWidget):
            _widget_binders.bind_listwidget(widget, self)
        elif isinstance(widget, QtWidgets.QComboBox):
            _widget_binders.bind_combobox_list(widget, self)
        elif isinstance(widget, (tag_field.TagField, tag_field.TagEditor)):
            _widget_binders.bind_tagfield(widget, self)
        else:
            super(ListSetting, self).bind(widget)


class RollingListSetting(BaseSetting):
    """
    Setting that stores a limited, unique List.
    Adding an item will put it to index 0 if already listed.

    On binding it successfully have a look at RollingListSetting in settings_examples!
    To have it bound with max_items properly set you need to set max_items when binding it!
    Passing the value in the settings directly will not have the right value because
    changed values were not loaded yet!
    For example::

        # bind the meta to a combo box
        Settings.roll_list_.bind(self.ui.roll_list_max_combo)
        # tell the meta to regard the saved max_items setting
        Settings.roll_list_.max_items = BoundSettingsSettings.rolling_list_max_setting
        # bind the max_items setting and control
        Settings.roll_list_max_.bind(self.ui.roll_list_max_widget)
        # connect the max setting to a function updating the combobox
        Settings.roll_list_max_.register_callback(self.set_roll_list_max)

    """

    def __init__(self, name='', tooltip=None, scope=EScope.UserLocal,
                 user_editable=False, read_only=False, save_if_default=False,
                 max_items=10):
        """
        :param str name: Name of the setting.
        :param str tooltip: Tooltip displayed in the settings menu.
        :param EScope scope: Setting scope. see EScope.
        :param bool user_editable: If true, will appear in the options menu.
        :param bool read_only: Cannot be set via code, only in the options menu.
        :param bool save_if_default: Save data to file, even if it's the default value.
        :param int max_items: Maximum number of items to keep in the list.
        """
        super(RollingListSetting, self).__init__(name, tooltip, scope, user_editable,
                                                 read_only, save_if_default)
        self._rolling_list = None
        self._max_items = max_items

    def _get_rolling_list(self):
        if self._rolling_list is None:
            self._rolling_list = RollingList(self.value, self._max_items)
        return self._rolling_list

    def append_value(self, this):
        """
        To be used by widget binders that don't have direct access to the
        rolling list value itself.

        :param str this: Value to add to the rolling list 1st position.
        """
        self._rolling_list = self._get_rolling_list()
        self._rolling_list.append(this)
        self.set(self._rolling_list)

    def get(self):
        value = super(RollingListSetting, self).get()
        if not isinstance(value, RollingList):
            value = RollingList(value, self.max_items)
            self.set_in_db(value)
        return value

    @property
    def value(self):
        return self.get()

    @value.setter
    def value(self, this):
        self._rolling_list = self._get_rolling_list()
        self._rolling_list.set_items(this)
        self.set(self._rolling_list)

    @property
    def max_items(self):
        return self._max_items

    @max_items.setter
    def max_items(self, this):
        self._max_items = this
        self._rolling_list = self._get_rolling_list()
        self._rolling_list.max_items = this
        self.value = self.value[:this]

    def bind(self, widget):
        """
        Binds a widget to this setting.

        :param QtWidgets.QWidget widget: Widget to bind to setting.
        """
        from CrySide import QtWidgets
        import _widget_binders

        if isinstance(widget, QtWidgets.QComboBox):
            _widget_binders.bind_rolling_combobox(widget, self)
        else:
            super(ListSetting, self).bind(widget)

    def mark_clean(self):
        """
        RollingList cannot be deep copied! It would be reversed
        because of it's built-in behaviour.
        """
        self._last_saved_value = list(self.value)
