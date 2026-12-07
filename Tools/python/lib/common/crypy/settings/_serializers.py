"""
Copyright 2001-2016 Crytek GmbH / Crytek Group. All rights reserved.
"""
import os
import json
import codecs
import hashlib
import threading

import crypy.paths
import crypy.environment

from crypy import log

# Disable Missing docstring (protected class)
# pylint: disable=C0111


SETTINGS_SUBFOLDER = 'settings'


class SettingsSerializer(object):
    """
    Abstract base-class for settings serializers.

    .. note:: Implementations need to be thread-safe!

    """

    @property
    def scope(self):
        raise NotImplementedError

    @property
    def is_ready(self):
        """
        :return: If this serializer is ready to serialize/deserialize.
        :rtype: bool
        """
        return True

    def serialize(self, settings_class_key):
        raise NotImplementedError

    def deserialize(self, settings_class_key):
        raise NotImplementedError

    @property
    def settings_table(self):
        import _settings_common
        return _settings_common.SettingsDatabase.settings_data_table[self.scope]


class JsonSettingsSerializer(SettingsSerializer):
    # Use file locks to ensure serializing and de-serializing is thread safe.
    _file_locks_lock = threading.Lock()
    _file_locks = {}

    @property
    def scope(self):
        raise NotImplementedError

    @property
    def settings_folder(self):
        raise NotImplementedError

    def get_save_path(self, class_key):
        # Create a file lock when we get the path
        file_name = os.path.join(self.settings_folder, class_key + ".json")
        with self._file_locks_lock:
            if file_name not in self._file_locks:
                self._file_locks[file_name] = threading.Lock()
        return file_name

    def serialize(self, settings_class_key):
        setting_data = self.settings_table[settings_class_key]
        file_name = self.get_save_path(settings_class_key)

        with self._file_locks[file_name]:
            try:
                if setting_data:
                    setting_serialized = json.dumps(setting_data, sort_keys=False, indent=4, ensure_ascii=False)
                    with codecs.open(file_name, 'w', encoding='utf-8-sig') as file_obj:
                        file_obj.write(setting_serialized)
                elif os.path.isfile(file_name):
                    os.remove(file_name)
            except (WindowsError, IOError) as e:
                log.error("Could not serialize setting " + str(settings_class_key) + " " + str(e))

    def deserialize(self, settings_class_key):
        file_name = ''
        try:
            file_name = self.get_save_path(settings_class_key)
            with self._file_locks[file_name]:
                if os.path.isfile(file_name):
                    with codecs.open(file_name, encoding='utf-8-sig') as file_obj:
                        return json.load(file_obj)
                else:
                    return {}
        except (ValueError, WindowsError, IOError) as e:
            log.error('Could NOT deserialize setting! "%s"\n'
                      '  %s\n  %s' % (settings_class_key, file_name, e))
            return {}


class UserLocalSettingsSerializer(JsonSettingsSerializer):

    @property
    def scope(self):
        from crypy.settings import EScope
        return EScope.UserLocal

    @property
    def settings_folder(self):
        path = crypy.paths.get_cry_appdata_local(SETTINGS_SUBFOLDER)
        return crypy.paths.create_if_not_exists(path)


class UserRoamingSettingsSerializer(JsonSettingsSerializer):

    @property
    def scope(self):
        from crypy.settings import EScope
        return EScope.UserRoaming

    @property
    def settings_folder(self):
        path = crypy.paths.get_cry_appdata_roaming(SETTINGS_SUBFOLDER)
        return crypy.paths.create_if_not_exists(path)


class LocalMachineSettingsSerializer(JsonSettingsSerializer):

    @property
    def scope(self):
        from crypy.settings import EScope
        return EScope.LocalMachine

    @property
    def settings_folder(self):
        path = crypy.paths.get_cry_program_data(SETTINGS_SUBFOLDER)
        return crypy.paths.create_if_not_exists(path)


class HostTypeSettingsSerializer(JsonSettingsSerializer):

    @property
    def scope(self):
        from crypy.settings import EScope
        return EScope.HostType

    @property
    def settings_folder(self):
        path = crypy.paths.get_cry_appdata_local(
            SETTINGS_SUBFOLDER, "host_types", crypy.environment.host_type())
        return crypy.paths.create_if_not_exists(path)

    @property
    def is_ready(self):
        try:
            crypy.environment.host_type()
            return True
        except RuntimeError:
            return False


class HostNameSettingsSerializer(JsonSettingsSerializer):

    @property
    def scope(self):
        from crypy.settings import EScope
        return EScope.HostName

    @property
    def settings_folder(self):
        path = crypy.paths.get_cry_appdata_local(
            SETTINGS_SUBFOLDER, "host_names", crypy.environment.host_name())
        return crypy.paths.create_if_not_exists(path)

    def is_ready(self):
        try:
            crypy.environment.host_name()
            return True
        except RuntimeError:
            return False


class ToolsDirectorySettingsSerializer(JsonSettingsSerializer):
    cached_hash = hashlib.md5(crypy.paths.get_tools().encode('utf8'))

    @property
    def scope(self):
        from crypy.settings import EScope
        return EScope.ToolsDirectory

    @property
    def settings_folder(self):
        path = crypy.paths.get_cry_program_data(SETTINGS_SUBFOLDER, self.cached_hash.hexdigest())
        return crypy.paths.create_if_not_exists(path)
