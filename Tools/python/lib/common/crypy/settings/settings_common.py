"""
Copyright 2001-2016 Crytek GmbH / Crytek Group. All rights reserved.
"""
import os
import sys
import copy
import crypy.pytek
from crypy import log
from crypy.util import five

from crypy.settings import setting_types
from crypy.settings import _settings_common
from crypy.settings.scope import EScope
from crypy.common import RollingList

# NOTE: debug logging removed for start up improvement
# set this back to debug if you like spam
# log.setLevel(log.LOG_LEVEL_INFO)


class SettingsManager(object):
    """
    The public settings manager. Provides functionality to access registered settings objects.
    """

    @classmethod
    def get_setting_class_keys(cls):
        """
        :return: List of all settings keys. Can be used to retrieve
            settings objects via `get_settings_class()`.
        :rtype: list
        """
        return SettingsDirectory.module_paths.keys()

    @classmethod
    def get_settings_class(cls, key):
        """
        Get a settings class by specified key. If the setting has not been registered,
        we will check the settings database, and try to load it's module.
        If it still does not exist, we will return None.

        :return: The settings class
        :rtype: type
        """
        retval = _settings_common.SettingsDatabase.setting_objects.get(key, None)

        if not retval:
            path = SettingsDirectory.module_paths.get(key, None)
            if os.path.isfile(path):
                import imp
                dir_path, base_x = os.path.split(path)
                module_name = os.path.splitext(base_x)[0]
                if module_name == '__init__':
                    module_name = os.path.basename(dir_path)
                # Load the module, to register the setting.
                _added_to_syspath = dir_path not in sys.path
                if _added_to_syspath:
                    sys.path.append(dir_path)

                try:
                    imp.load_source(module_name, path)
                    # Try to get again.
                    retval = _settings_common.SettingsDatabase.setting_objects.get(key)
                except ImportError:
                    log.debug('Could not import module with settings class: %s, %s'
                              % (module_name, path))

                if _added_to_syspath:
                    sys.path.remove(dir_path)

        return retval

    @classmethod
    def suspend_autosave(cls):
        """
        Temporarily suspend autosaving until resume_autosave is called.
        """
        SettingsDirectory.autosave_suspended = True

    @classmethod
    def resume_autosave(cls):
        """
        Resume autosaving after a call to suspend_autosave
        """
        SettingsDirectory.autosave_suspended = False


class _SettingProxy(object):
    def __init__(self, setting, key, setting_class):
        super(_SettingProxy, self).__init__()
        self.setting_class = setting_class
        self.setting = setting
        self.setting.setting_key = key
        self.setting.setting_class = setting_class

    def __get__(self, obj, objtype):
        return self.setting.value

    def __set__(self, obj, val):
        self.setting.value = val


def get_default_setting_for(value):
    """Get an according setting instance for given value."""
    if isinstance(value, bool):
        return setting_types.BoolSetting()
    elif isinstance(value, int):
        return setting_types.IntSetting()
    elif isinstance(value, float):
        return setting_types.FloatSetting()
    elif isinstance(value, five.STRING_TYPES):
        return setting_types.StringSetting()
    elif isinstance(value, dict):
        return setting_types.DictSetting()
    elif isinstance(value, RollingList):
        return setting_types.RollingListSetting()
    elif isinstance(value, list):
        return setting_types.ListSetting()
    else:
        return None


class _SettingClassMeta(type):

    _settings_cache = {}

    def __new__(mcs, name, parents, dct):
        # Disable access to protected member warning:
        # pylint: disable=W0212

        result = super(_SettingClassMeta, mcs).__new__(mcs, name, parents, dct)

        # Make sure _settings dict is set to a NEW dict,
        # otherwise ALL settings classes will share the same dict!
        result._settings = {}
        result._scopes_loaded = {}

        if name != 'SettingsClass':
            proxies = {}
            auto_settings = {}
            _settings_common.SettingsDatabase.register_setting_object(result)

            # this is pretty bold assumption, but setting class should meet the criteria
            base_class = result.__bases__[0]
            setting_class_dir = set(dir(SettingsClass))
            for member_name in dir(result):
                if member_name in setting_class_dir:
                    continue  # Ignore any members that are declared in the base-class.

                if not member_name.endswith('_'):
                    member_value = _SettingClassMeta._settings_cache.setdefault(
                        base_class, {}).get(member_name, getattr(result, member_name))
                    _SettingClassMeta._settings_cache.setdefault(
                        result, {})[member_name] = member_value
                    # Get corresponding setting metadata
                    setting_name = member_name + '_'
                    # setting = result.__dict__.get(setting_name)
                    setting = _SettingClassMeta._settings_cache.setdefault(
                        base_class, {}).get(setting_name, None)
                    if not setting and hasattr(result, setting_name):
                        setting = getattr(result, setting_name)
                    if not setting:
                        setting = get_default_setting_for(member_value)
                        if setting:
                            auto_settings[setting_name] = setting

                    if setting and isinstance(setting, _settings_common.BaseSetting):
                        _SettingClassMeta._settings_cache.setdefault(
                            result, {})[setting_name] = copy.copy(setting)
                        setting.setting_key = member_name
                        setting.setting_class = result
                        setting.assign_default_value(member_value)
                        result._settings[member_name] = setting
                        proxies[member_name] = _SettingProxy(setting, member_name, result)

            for member, proxy in five.iteritems(proxies):
                # Swap out regular values with setting proxies.
                setattr(result, member, proxy)

            for member, auto_setting in five.iteritems(auto_settings):
                setattr(result, member, auto_setting)

            for setting in result._settings.values():
                # Set current value to default value. If the setting is set to "save_if_default",
                # it will be entered into the setting manager data table.
                setting.set_in_db(setting.default_value)

        return result

    def __init__(cls, name, bases, dct):
        if name != 'SettingsClass' and name != 'SettingsDirectory':
            import inspect
            SettingsDirectory.module_paths[cls.key()] = inspect.getfile(cls)
            SettingsDirectory.save()

        super(_SettingClassMeta, cls).__init__(name, bases, dct)

    def __setattr__(self, key, value):
        """
        Fix assignment of Setting on non-instance setting class
        that's not calling __set__ of setting proxy.
        """
        obj = self.__dict__.get(key)
        if obj and type(obj) is _SettingProxy:
            return obj.__set__(self, value)
        return super(_SettingClassMeta, self).__setattr__(key, value)


class SettingsClass(object):
    """
    Base-class of a settings class. Derive from this class and fill with Settings.
    See module description for details.
    """

    __metaclass__ = _SettingClassMeta
    _settings = {}
    _scopes_loaded = {}
    _dirty = False
    _key = None

    def __init__(self):
        raise RuntimeError("SettingsObjects should not be instantiated")

    @classmethod
    def is_dirty(cls):
        """
        :return: True if any of the settings within this setting class are marked as dirty
        :rtype: bool
        """
        for setting in cls._settings.values():
            if setting.is_dirty():
                return True
        return False

    @classmethod
    def has_loaded(cls, scope):
        """
        :return: True if this settings class has been loaded from disk at least once.
        :rtype: bool
        """
        return cls._scopes_loaded.get(scope, False)

    @classmethod
    def any_user_editable(cls):
        """
        :return: True if any of the settings within this setting class are user editable
        :rtype: bool
        """
        for setting in cls._settings.values():
            if setting.user_editable:
                return True
        return False

    @classmethod
    def get_subclass_settings(cls, new_class):
        """
        SettingsClass supports dynamic subclassing for settings needed for
        subclassed settings users.

        :param new_class: class to generate dynamic settings class for.
        :rtype: type
        """
        return type(new_class.__name__ + cls.__name__, (cls,),
                    {"__module__": new_class.__module__})

    @classmethod
    def save(cls, force=False):
        """
        Serialize settings from memory.
        """
        if force or cls.is_dirty():
            _settings_common.SettingsDatabase.save_setting_class(cls)

    @classmethod
    def revert_to_default(cls):
        """
        Reset all setting values to default.
        """
        for setting in cls._settings.values():
            setting.value = setting.default_value

    @classmethod
    def get_setting(cls, setting):
        """
        :param setting: Key of the setting to get.
        :type setting: str
        :return: The setting with the specified key.
        :rtype: Setting
        """
        return cls._settings.get(setting)

    @classmethod
    def get_settings(cls):
        """
        :return: A list of all settings inside this settings class,
        :rtype: list
        """
        return cls._settings.copy()

    @classmethod
    def get_name(cls):
        """
        :return: The name of this settings object.
        :rtype: str
        """
        return cls.__name__

    @classmethod
    def key(cls):
        """
        Read-only property that retrieves the key of this setting object,
        which is used internally for saving and loading.
        """
        return crypy.pytek.get_module_basename(cls) + '.' + cls.get_name()

    @classmethod
    def auto_bind(cls, other):
        """
        Attempts to bind any settings within this settings that have the
        same name as a widget member variable in the "other" class.

        @param other: Other class to bind members of
        """
        # Polling is_dirty will initialize all settings if not yet initialized.
        # Important to do before iterating over them.
        cls.is_dirty()

        for _, setting_value in five.iteritems(cls.__dict__):
            if not isinstance(setting_value, _settings_common.BaseSetting):
                continue

            for other_member_key, other_member_value in five.iteritems(other.__dict__):
                if setting_value.setting_key == other_member_key:
                    try:
                        setting_value.bind(other_member_value)
                        log.debug('setting "%s" bound to widget:\n  %s\n  %s' %
                                  (setting_value.setting_key,
                                   other_member_value, setting_value))
                        break
                    except TypeError as error:
                        log.error(error)

    @classmethod
    def _get_sources(cls):
        """
        Debug function to get locations of saved stuff.
        """
        sources = []
        # loop through available scopes under this settings class
        for scope in set(s.scope for s in cls._settings.values()):
            serializer = _settings_common.SettingsDatabase.settings_serializers[scope]
            try:
                settings_path = serializer.get_save_path(cls.key())
                sources.append((scope, settings_path))
            except AttributeError:
                sources.append((scope, serializer))
        return sources


class SettingsDirectory(SettingsClass):
    """
    Settings class that stored configurable settings for the settings system itself,
    as well as a directory of all the other settings classes,
    and where on disk they're located.
    """
    autosave_interval = 1.0
    autosave_interval_ = setting_types.FloatSetting(
        name="Autosave Interval", minimum=0.0,
        tooltip="Interval (in seconds) between autosaves of setting values.")

    autosave_suspended = False
    autosave_suspended_ = setting_types.BoolSetting(name="Suspend Autosaving")

    module_paths = {}
    module_paths_ = setting_types.DictSetting(
        name="Registered Classes",
        tooltip=("Stores where each setting object's module is located on disk,\n"
                 "so it can be loaded by the settings browser."),
        scope=EScope.ToolsDirectory, save_if_default=True)
