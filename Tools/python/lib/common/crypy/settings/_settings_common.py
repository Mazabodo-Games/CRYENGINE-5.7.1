"""
Copyright 2001-2016 Crytek GmbH / Crytek Group. All rights reserved.
"""
import time
import threading
import crypy.common
from crypy.common import Singleton
from . import _serializers
from .scope import EScope
from crypy.util import five

# Disable Missing docstring (protected module)
# pylint: disable=C0111

# NOTE: debug logging removed for start up improvement
# from crypy import log
# set this back to debug if you like spam
# log.setLevel(log.LOG_LEVEL_INFO)


class AutosaveThread(threading.Thread, Singleton):

    def __init__(self):
        super(AutosaveThread, self).__init__(name="crypy.settings_autosave")
        self.setDaemon(True)
        try:
            crypy.common.initialize_invoker()
        except RuntimeError:
            pass

    def run(self):
        import settings_common
        while True:
            time.sleep(settings_common.SettingsDirectory.autosave_interval)
            if not settings_common.SettingsDirectory.autosave_suspended:
                for setting in SettingsDatabase.setting_objects.values():
                    setting.save()


class SettingsDatabase(object):
    setting_objects = {}

    # : Settings data table. Goes setting_value = settings_data_table[scope][setting_object_key][setting_key]
    settings_data_table = {
        EScope.UserLocal: {},
        EScope.UserRoaming: {},
        EScope.LocalMachine: {},
        EScope.HostType: {},
        EScope.HostName: {},
        EScope.ToolsDirectory: {},
    }

    settings_serializers = {
        EScope.UserLocal: _serializers.UserLocalSettingsSerializer(),
        EScope.UserRoaming: _serializers.UserRoamingSettingsSerializer(),
        EScope.LocalMachine: _serializers.LocalMachineSettingsSerializer(),
        EScope.HostType: _serializers.HostTypeSettingsSerializer(),
        EScope.HostName: _serializers.HostNameSettingsSerializer(),
        EScope.ToolsDirectory: _serializers.ToolsDirectorySettingsSerializer(),
    }

    @classmethod
    def register_setting_object(cls, new_setting_object):
        # log.debug("registering " + str(new_setting_object.key()))

        cls.setting_objects[new_setting_object.key()] = new_setting_object

        for scope_data in cls.settings_data_table.values():
            scope_data[new_setting_object.key()] = {}

    @classmethod
    def save_setting_class(cls, setting_class):

        # def debugprint():
        #     log.debug("saving " + str(setting_class.key()))
        # crypy.common.invoke_in_main_thread(debugprint)

        for serializer in cls.settings_serializers.values():
            serializer.serialize(setting_class.key())

        for setting in setting_class.get_settings().values():
            setting.mark_clean()

    @classmethod
    def load_setting_class(cls, setting_class, scope):
        # Disable access to protected member warning:
        # pylint: disable=W0212

        # log.debug("loading " + str(setting_class.key()))

        serializer = cls.settings_serializers[scope]

        if not serializer.is_ready:
            raise RuntimeError(
                "Tried to load setting '%s' from serializer '%s' before it is "
                "ready!" % (setting_class.key(), serializer.__class__.__name__))

        setting_class._scopes_loaded[scope] = True
        deserialized_data = serializer.deserialize(setting_class.key())
        for key, value in five.iteritems(deserialized_data):
            if setting_class.get_setting(key):
                cls.settings_data_table[scope][setting_class.key()][key] = value

        for setting in setting_class.get_settings().values():
            if setting.scope == scope:
                setting.mark_clean()


class BaseSetting(object):
    """
    Base settings class. Inherited to implement each type of setting.
    """
    # Disable too many arguments (settings constructors take a lot)
    # pylint: disable=R0913

    def __init__(self, name, tooltip=None, scope=EScope.UserLocal,
                 user_editable=False, read_only=False, save_if_default=False,
                 value_type_override=None):
        super(BaseSetting, self).__init__()

        self._name = name
        self._value_type = value_type_override
        self._tooltip = tooltip
        self._scope = scope
        self._user_editable = user_editable
        self._read_only = read_only
        self._save_if_default = save_if_default

        self._callbacks = []

        # Filled in later.
        self.setting_key = ""
        self.setting_class = None
        self._default_value = None
        self._last_saved_value = None

    @property
    def name(self):
        """
        Read-only property to retrieve the setting's name
        :rtype: str
        """
        if not self._name and self.setting_key:
            return self.setting_key.replace('_', ' ').title()
        return self._name

    @property
    def default_value(self):
        """
        Read-only property to retrieve the setting's default value
        """
        return self._default_value

    def assign_default_value(self, value):
        """
        Assigns the default value to the setting. This should not be called directly, it is done automatically on initialization.
        """
        self._default_value = value
        self._last_saved_value = value
        if not self._value_type:
            self._value_type = type(value)
        elif not isinstance(value, self.value_type):
            raise TypeError("Default value %s is not of type %s" % (value, str(self._value_type)))

    @property
    def value_type(self):
        """
        Read-only property to retrieve the setting's value's type
        """
        return self._value_type

    @property
    def tooltip(self):
        """
        Read-only property to retrieve the setting's tool tip
        :rtype: str
        """
        return self._tooltip

    @property
    def scope(self):
        """
        Read-only property to retrieve the setting's scope
        :rtype: EScope
        """
        return self._scope

    @property
    def user_editable(self):
        """
        Read-only property. If true, this setting will appear in the settings menu.
        :rtype: bool
        """
        return self._user_editable

    @property
    def read_only(self):
        """
        Read-only property to retrieve the setting's name
        :rtype: bool
        """
        return self._read_only

    @property
    def save_if_default(self):
        """
        Read-only property. If true, setting's value will still be saved, even if it's set to it's default value.
        Otherwise, only modified settings are saved.
        :rtype: bool
        """
        return self._save_if_default

    def get(self):
        """
        Gets the setting's current value.
        """
        if not self.setting_class.has_loaded(self.scope):
            SettingsDatabase.load_setting_class(self.setting_class, self.scope)

        return self.get_from_db()

    def set(self, val):
        """
        Sets the setting's current value.
        """
        if self.read_only:
            return

        if not isinstance(val, self.value_type):
            if not isinstance(self.value_type(), five.STRING_TYPES):
                raise TypeError(
                    "Cannot set setting to a %s, should be %s" %
                    (str(type(val)), str(self.value_type)))

        if not self.setting_class.has_loaded(self.scope):
            SettingsDatabase.load_setting_class(self.setting_class, self.scope)

        self.set_in_db(val)

        if self.is_dirty() and not AutosaveThread().isAlive():
            AutosaveThread().start()

        self._notify_callbacks()

    @property
    def value(self):
        return self.get()

    @value.setter
    def value(self, val):
        self.set(val)

    def set_in_db(self, value):
        """
        Set value directly to the database, skipping all checks,
        and not notifying callbacks or marking as dirty.
        Use ONLY if you know what you are doing.

        :param value: Value to set.
        """
        SettingsDatabase.settings_data_table[self.scope][
            self.setting_class.key()].pop(self.setting_key, None)

        if self._should_save(value):
            SettingsDatabase.settings_data_table[self.scope][
                self.setting_class.key()][self.setting_key] = value

    def get_from_db(self):
        """
        Retrieve value directly from database. This will not trigger a load if the database value is outdated.
        Use ONLY if you know what you are doing.

        :return: Value directly from the databse.
        """
        return SettingsDatabase.settings_data_table[self.scope][self.setting_class.key()].get(self.setting_key, self.default_value)

    def _should_save(self, new_value):
        return self.save_if_default or new_value != self.default_value

    def is_dirty(self):
        """
        Read-only property. If true, the setting has been modified since it was last marked clean.
        :rtype: bool
        """
        return self.value != self._last_saved_value

    def mark_clean(self):
        """
        Called from settings class when this setting has been saved to disk or loaded from disk.
        """
        self._last_saved_value = self.value

    def register_callback(self, callback_function):
        """
        Register a callback to this setting. When the setting is changed, the callback will be notified.

        :param callback_function: The callback function to call.
        :type callback_function: function
        """
        if not callable(callback_function):
            raise TypeError("Only callable objects can be registered as callbacks")

        if callback_function not in self._callbacks:
            self._callbacks.append(callback_function)

    def remove_callback(self, callback_function):
        if callback_function in self._callbacks:
            self._callbacks.remove(callback_function)

    def _notify_callbacks(self):
        for callback_function in self._callbacks:
            try:
                callback_function(setting=self)
            except TypeError:
                try:
                    callback_function(self)
                except TypeError:
                    callback_function()

    def bind(self, widget):
        raise TypeError("This setting cannot be bound to a " + type(widget).__name__)
