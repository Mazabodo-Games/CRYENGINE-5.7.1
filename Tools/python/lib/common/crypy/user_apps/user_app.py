"""
Some actual description of the thing

Copyright 2001-2016 Crytek GmbH / Crytek Group. All rights reserved.
"""
import os

import crypy.util.str
from crypy import paths
from crypy.common import Singleton
from crypy.util import five


class UserApp(object):

    def __init__(self, name):
        # : Name of the user app.
        self.name = name
        # : List of :class:`crypy.user_apps.user_app.AppVersion` of this app installed on the system.
        self.versions = []
        # : List of string tags for this app.
        self.tags = []

    @property
    def newest_version(self):
        """

        :return: The `crypy.user_apps.user_app.AppVersion` with the highest version number.
        """
        if not self.versions:
            return None
        return max(self.versions)

    def __eq__(self, other):
        if isinstance(other, five.STRING_TYPES):
            return self.name == other
        else:
            return super(UserApp, self).__eq__(other)


class AppVersion(object):

    def __init__(self, name, number, path, custom=False):
        # : Friendly version name. For example, Photoshop CS5, CS5.1, CS6, CC.
        self.name = name
        # : Sequential version number. For example, Photoshop 12.0, 55.0, 60.0, 70.0.
        self.number = number
        # : Path to the executable for this version.
        self.path = path
        self._custom = custom

    def is_custom(self):
        return self._custom

    def __eq__(self, other):
        if isinstance(other, AppVersion):
            return self.path == other.path
        elif isinstance(other, five.STRING_TYPES):
            return self.name == other
        else:
            raise NotImplementedError()

    def __lt__(self, other):
        return _get_version_float(self.number) < _get_version_float(other.number)

    def __le__(self, other):
        return _get_version_float(self.number) <= _get_version_float(other.number)

    def __gt__(self, other):
        return _get_version_float(self.number) > _get_version_float(other.number)

    def __ge__(self, other):
        return _get_version_float(self.number) >= _get_version_float(other.number)


class UserAppManager(Singleton):
    _local_apps_store_file = "local_user_apps.json"

    def __init__(self):
        self._user_apps = {}
        self._local_user_apps = {}

        for finder in AppFinder.finder_types.values():
            found_app = finder.find_app()
            self._user_apps[found_app.name] = found_app
        self._load_custom_apps()

    def register_app(self, name, version_name, version_number, path):
        app = self._user_apps.setdefault(self._find_name(name), UserApp(name))
        app.versions.append(AppVersion(version_name, version_number, path))

    def unregister_app(self, name):
        del self._user_apps[self._find_name(name)]

    def add_tag(self, app_name, tag):
        app = self._user_apps.setdefault(self._find_name(app_name), UserApp(app_name))
        if tag not in app.tags:
            app.tags.append(tag)

    def remove_tag(self, app_name, tag):
        app = self._user_apps.setdefault(self._find_name(app_name), UserApp(app_name))
        if tag in app.tags:
            app.tags.remove(tag)

    def get_apps_with_tag(self, tag):
        apps_with_tag = []
        for app in self._user_apps.values():
            if tag in app.tags:
                apps_with_tag.append(app)
        return apps_with_tag

    def get_app(self, name):
        return self._user_apps.get(self._find_name(name))

    def add_local_app(self, app_name, path, version=None, version_name=None):
        # add to custom apps
        actual_custom_app = self._local_user_apps.setdefault(app_name, UserApp(app_name))
        new_version = AppVersion(name=version_name, number=version, path=path)
        actual_custom_app.versions.append(new_version)
        self._save_custom_apps()
        # add to regular app (because we are returning an instances)
        self._merge_custom_app(app_name, new_version)

    def _save_custom_apps(self):
        import jsonpickle
        with open(self._get_custom_apps_path(), 'w+') as f:
            f.write(jsonpickle.encode(self._local_user_apps))

    def _merge_custom_app(self, app_name, version):
        actual_app = self._user_apps.setdefault(
            self._find_name(app_name), UserApp(app_name))
        actual_app.versions.append(version)

    def _load_custom_apps(self):
        # custom app can be defined by user on local machine to be known to python
        # environment. to outside world there should be no difference, though
        # internally they are saved to local disc.
        import jsonpickle
        if os.path.isfile(self._get_custom_apps_path()):
            with open(self._get_custom_apps_path(), 'r') as f:
                self._local_user_apps = jsonpickle.decode(f.read())

        for app_name, app in five.iteritems(self._local_user_apps):
            for version in app.versions:
                self._merge_custom_app(app_name, version)

    def _get_custom_apps_path(self):
        path = paths.get_cry_appdata_local(UserAppManager._local_apps_store_file)
        return paths.create_if_not_exists(path)

    def _find_name(self, name):
        """Look up correctly cased name of a known app."""
        return crypy.util.str.get_proper_case(name, self._user_apps)


class AppFinderMeta(type):

    def __new__(mcs, name, parents, dct):
        result = super(AppFinderMeta, mcs).__new__(mcs, name, parents, dct)
        if name != 'AppFinder':
            AppFinder.finder_types[name] = result

        return result


class AppFinder(object):
    __metaclass__ = AppFinderMeta

    finder_types = {}

    @classmethod
    def find_app(cls):
        raise NotImplementedError()


def _get_version_float(input_value):
    if isinstance(input_value, (float, int)):
        return input_value
    elif isinstance(input_value, five.STRING_TYPES):
        try:
            version_float = float(input_value)
        except ValueError:
            try:
                version_float = float('.'.join(input_value.split('.')[:2]))
            except Exception:
                try:
                    parts = input_value.split('.')
                    # extract digits
                    digits = []
                    for p in parts:
                        this = ''.join([l for l in p if l.isdigit()])
                        if this:
                            digits.append(this)
                    version_float = float('.'.join(digits[:2]))
                except Exception:
                    raise RuntimeError('Unable to extract float from string "%s"' % input_value)
        return version_float
    else:
        raise RuntimeError('Unable to extract float from "%s" object! (%s)'
                           % (type(input_value), str(input_value)))


"""
.. docgen-meta::
    :title: user_app
    :synopsis: Module that contains classes used in the "user_apps" package.
    :ignore-members: UserAppManager
                    AppFinderMeta
"""


if __name__ == '__main__':
    dcc_name = 'maya'
    UserAppManager().get_app(dcc_name)
