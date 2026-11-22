"""
Functions for working with the windows registry. Specifically the Crytek space for
SOFTWARE\\Crytek\\Settings & Co but also for all things registry.

NOTE that 'set' is overridden here! It's saved under '_set' if you need in in this module.
So of course never ``import crypy.reg as *``! rather do::

    import crypy.reg

    crySettingsDict = crypy.reg.get()

    crypy.reg.set('asdfasdf', 12355)
    crypy.reg.get('asfdgsdf')
    # Result: u'12345' #

Copyright 2001-2016 Crytek GmbH / Crytek Group. All rights reserved.
"""
import os.path
import traceback

import crypy.config
from crypy import log
from crypy.common import Singleton
from crypy.util import five

# pylint: disable=wrong-import-order
if five.PY2:
    import _winreg
else:
    import winreg as _winreg

HKEY_DICT = {
    'HKCU': _winreg.HKEY_CURRENT_USER,
    'HKCR': _winreg.HKEY_CLASSES_ROOT,
    'HKLM': _winreg.HKEY_LOCAL_MACHINE,
    'HKCC': _winreg.HKEY_CURRENT_CONFIG,
    'HKU': _winreg.HKEY_USERS
}
# python set backup
_set = set


class HK(object):
    """
    Shorthand object for these _winreg.hkeys
    """
    # No these are fine!
    # pylint: disable=invalid-name,too-few-public-methods
    CU = _winreg.HKEY_CURRENT_USER
    CURRENT_USER = _winreg.HKEY_CURRENT_USER
    CR = _winreg.HKEY_CLASSES_ROOT
    CLASSES_ROOT = _winreg.HKEY_CLASSES_ROOT
    LM = _winreg.HKEY_LOCAL_MACHINE
    LOCAL_MACHINE = _winreg.HKEY_LOCAL_MACHINE
    U = _winreg.HKEY_USERS
    USERS = _winreg.HKEY_USERS
    CC = _winreg.HKEY_CURRENT_CONFIG
    CURRENT_CONFIG = _winreg.HKEY_CURRENT_CONFIG


class Domains(Singleton):
    """
    Shorthand singleton for some often used domains in the registry.
    """
    # pylint: disable=too-few-public-methods
    def __init__(self):
        super(Domains, self).__init__()
        self.company = crypy.config.Config().default_reg_domain
        self.software = 'SOFTWARE'
        self.uninstall = 'SOFTWARE\\Microsoft\\Windows\\CurrentVersion\\Uninstall'
        self.wow_uninstall = 'SOFTWARE\\Wow6432Node\\Microsoft\\Windows\\CurrentVersion\\Uninstall'
        self.settings = os.path.join(crypy.config.Config().default_reg_domain, 'Settings')


def get_keys(path, hkey=HK.CU):
    """
    Collects sub keys under a given registry path key.

    :param str path: Path to a registry key to look for further keys.
    :param str or long hkey: HKEY id of the registry table.
    :rtype: list
    """
    hkey = string_to_hkey(hkey)
    with _winreg.OpenKey(hkey, path) as reg_key:
        return [_winreg.EnumKey(reg_key, i)
                for i in range(_winreg.QueryInfoKey(reg_key)[0])]


def get_values(path, hkey=HK.CU):
    """
    Collects all values in a dictionary under a given registry key path.

    :param str path: Path to a registry key to look for values.
    :param str or long hkey: HKEY id of the registry table.
    :rtype: dict
    """
    hkey = string_to_hkey(hkey)
    with _winreg.OpenKey(hkey, path) as reg_key:
        # get dict of value names under this key
        return dict([_winreg.EnumValue(reg_key, i)[:2]
                     for i in range(_winreg.QueryInfoKey(reg_key)[1])])


def get_value(path, value_name, hkey=HK.CU):
    """
    Fetches exactly one value from a given key path and value name.

    :param str path: Path to a registry key to look for values.
    :param str value_name: Name of the value to get.
    :param str or long hkey: HKEY id of the registry table.
    :rtype: unicode
    """
    hkey = string_to_hkey(hkey)
    with _winreg.OpenKey(hkey, path) as reg_key:
        return _winreg.QueryValueEx(reg_key, value_name)[0]


def set_value(path, value_name, value, hkey=HK.CU):
    """
    Sets a value with a name one a registry path.

    :param str path: Path to a registry key to look for values.
    :param str value_name: Name of the value to get.
    :param str value: The actual value to store.
    :param str or long hkey: HKEY id of the registry table.
    """
    hkey = string_to_hkey(hkey)

    with _winreg.CreateKey(hkey, path) as reg_key:
        if value is None:
            _winreg.SetValueEx(reg_key, value_name, 0, _winreg.REG_NONE, None)
        else:
            _winreg.SetValueEx(reg_key, value_name, 0, _winreg.REG_SZ, str(value))


def get(value_name=None, key='Settings', domain=None,
        hkey=HK.CU, silent=False, subkey=False, path=None):
    """
    Fetches string values from our windows registry space, or any space given the right arguments.
    Fetches all values in dict if value_name not given.

    examples::

        import crypy

        # get whole dictionary under SOFTWARE\\Crytek\\Settings
        crytekreg = crypy.reg.get()

        # get specific other stuff
        installPath = crypy.reg.get("path", domain='Software', key='ImageMagick')

    :param str value_name: name of a value to get, optional, if None: Returns dictionary of key
    :param str key: final key name, will be joined to domain, overridden by "path" if set
    :param str domain: First part of registry path will be amended with key.
        Overridden by "path" if set.
    :param str or long hkey: hkey id of the registry table
    :param bool silent: prevents logging errors
    :param bool subkey: to lists child keys
    :param str path: to give a full registry path, otherwise domain + key will be used.
    :rtype: str or dict
    """
    hkey = string_to_hkey(hkey)
    if path is None:
        if domain is None:
            domain = Domains().company

        slash = ''
        if domain and not domain.endswith('\\') and not key.startswith('\\'):
            slash = '\\'
        path = domain + slash + key

    values = {}
    try:
        with _winreg.OpenKey(hkey, path) as reg_key:
            if subkey:
                subkeys = [_winreg.EnumKey(reg_key, i)
                           for i in range(_winreg.QueryInfoKey(reg_key)[0])]
                return subkeys
            else:
                # get dict of value names under this key
                values = dict([_winreg.EnumValue(reg_key, i)[:2]
                               for i in range(_winreg.QueryInfoKey(reg_key)[1])])
    except WindowsError as error:
        if not silent:
            trace = traceback.format_exc().strip()
            log.debug('%s\n%s' % (trace, '-' * 44))
            log.error('reg fetching from key "%s" failed!\n%s' % (path, error))

    if value_name is not None:
        # like standard reg behaviour: make sure different case values are found
        low_values = {k.lower(): v for k, v in five.iteritems(values)}
        value = low_values.get(value_name.lower())
        if value is None and not silent:
            log.error('Could not fetch "%s" from key "%s"!' % (value_name, path))
        return value
    else:
        return values


# Yes, this overrides set()! Use _set() instead.
# pylint: disable=redefined-builtin,too-many-arguments
def set(value_name, value=None, key='Settings', domain=None,
        hkey=HK.CU, silent=False, path=None):
    """
    Sets string values to our windows registry space, or any space given the right arguments.

    :param str value_name: name of a value to get, optional, if None: Returns dictionary of key
    :param str value: a value to set
    :param str key: final key name, will be joined to domain, overridden by "path" if set
    :param str domain: First part of registry path will be amended with key.
        Overridden by "path" if set.
    :param str or long hkey: hkey id of the registry table
    :param bool silent: prevents logging errors
    :param str path: to give a full registry path, otherwise domain + key will be used.
    """
    hkey = string_to_hkey(hkey)
    if path is None:
        if domain is None:
            domain = Domains().company

        slash = ''
        if domain and not domain.endswith('\\') and not key.startswith('\\'):
            slash = '\\'
        path = domain + slash + key

    try:
        with _winreg.CreateKey(hkey, path) as reg_key:
            if value is None:
                _winreg.SetValueEx(reg_key, value_name, 0, _winreg.REG_NONE, None)
            else:
                _winreg.SetValueEx(reg_key, value_name, 0, _winreg.REG_SZ, str(value))
        return True
    except WindowsError as error:
        if not silent:
            trace = traceback.format_exc().strip()
            log.debug('%s\n%s' % (trace, '-' * 44))
            log.error('reg setting "%s" to "%s" failed!\n%s'
                      % (value_name, path, error))
        return False


def get_tree(key, hkey=HK.CU, silent=True):
    """
    Retrieves a registry structure with keys, subkeys and values from the registry.
    The scheme is always like: tuple of (key:value-dict, subkey-dict)
    where a subkey also has a tuple like this...

    ({'key1': 'value1'}, {
        subkeyname:({'': 'default_value'}, {})})

    :param str key: registy path
    :param str hkey: optional. actually long type but can also be a string like "hkcu"
    :rtype: tuple
    """
    hkey = string_to_hkey(hkey)
    values = get(key=key, domain='', hkey=hkey, silent=silent)
    subkeys = {}
    for subkey in get(key=key, domain='', hkey=hkey, subkey=True, silent=silent):
        subkeys[subkey] = get_tree(key + '\\' + subkey, hkey)

    if not values and not subkeys:
        return None
    return (values, subkeys)


# def set_tree(data, key, hkey=HK.CU):
#     """
#     Supposed to put a whole structure to the registry
#     """
#     raise NotImplementedError


def delete(value_name=None, key=None, subkey=None, hkey=HK.CU, silent=True):
    """
    Deletes a key and any subkeys found

    :param str value_name: name of a value to get, optional, if None: Returns dictionary of key
    :param str key: first part of registry path will be amended with subkey
    :param str subkey: final key name part, will be joined to key
    :param str or long hkey: hkey id of the registry table
    :param bool silent: prevents logging errors
    """
    return _delete(value_name, key, subkey, hkey, False, silent)


def _delete(value_name=None, key=None, subkey=None, hkey=HK.CU, _data=False, silent=True):
    if key is None:
        raise RuntimeError('%s.delete: "key" cannot be empty!' % __name__)

    if subkey is None:
        path = key
        key, subkey = os.path.split(key)
    else:
        path = key + '\\' + subkey

    hkey = string_to_hkey(hkey)

    if value_name is None:
        if _data is False:
            _data = get_tree(path, hkey)

        if _data is not None and _data[1]:
            for name, values in five.iteritems(_data[1]):
                # recursive call here
                _delete(None, path, name, hkey, values)
        try:
            with _winreg.OpenKey(hkey, key) as reg_key:
                _winreg.DeleteKeyEx(reg_key, subkey)
            return True
        except WindowsError as error:
            if not silent:
                trace = traceback.format_exc().strip()
                log.debug('%s\n%s' % (trace, '-' * 44))
                log.error('reg deleting "%s" at "%s" failed!\n%s'
                          % (subkey, key, error))
            return False
    else:
        try:
            with _winreg.OpenKey(hkey, path, 0, _winreg.KEY_WRITE) as reg_key:
                _winreg.DeleteValue(reg_key, value_name)
            return True
        except WindowsError as error:
            if not silent:
                trace = traceback.format_exc().strip()
                log.debug('%s\n%s' % (trace, '-' * 44))
                log.error('reg deleting "%s" at "%s" failed!\n%s'
                          % (value_name, path, error))
            return False


def key_exists(key, hkey=HK.CU):
    """
    Checks for registry key existence by trying to open it.

    :param str key: path to the key to check
    :param long hkey: registry root key/HKEY
    :rtype: bool
    """
    key = os.path.normpath(key)
    hkey = string_to_hkey(hkey)

    try:
        reg_key = _winreg.OpenKey(hkey, key)
        reg_key.Close()
        return True
    except WindowsError as error:
        # WindowsError: [Error 2] The system cannot find the file specified
        if error.errno == 2:
            return False
        log.error(error)
        return False


def string_to_hkey(hkey):
    """
    Resolves shortcut strings like "hkcu" to the actual _winreg.HKEY_CURRENT_USER

    :param str hkey: short string representing a registry root key aka "HKEY"
    :return: _winreg.HKEY_...
    :rtype: long
    """
    if isinstance(hkey, five.STRING_TYPES):
        hkey = HKEY_DICT[hkey.upper()]
    return hkey


def get_hkey_users_key(userprofile=None):
    """Look up user profile registry entry."""
    profile_list = r'SOFTWARE\Microsoft\Windows NT\CurrentVersion\ProfileList'

    if userprofile is None:
        userprofile = os.getenv('USERPROFILE')
    userprofile = userprofile.lower()

    user_key = None
    for key in get_keys(profile_list, HK.LM):
        profile_path = os.path.join(profile_list, key)
        try:
            this_path = get_value(profile_path, 'ProfileImagePath', HK.LM)
            if this_path.lower() == userprofile:
                user_key = key
                break

        except WindowsError:
            pass
    return user_key


if __name__ == '__main__':
    # pylint: disable=ungrouped-imports
    import unittest
    import crypy.test.test_reg
    unittest.main(crypy.test.test_reg, verbosity=2)
