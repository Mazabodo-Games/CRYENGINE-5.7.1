"""
For all things crysetup needs to do in registry for installation, deinstallation

Copyright 2001-2016 Crytek GmbH / Crytek Group. All rights reserved.
"""
import os
import json

import crypy.reg
from crypy import log


NAME = 'crysetup'
DOMAIN = crypy.reg.Domains().uninstall
HKEY = crypy.reg.HK.CURRENT_USER
PACKAGE_KEY = 'package'


def get_files(package):
    """
    Fetches files stored in an tools package reg key of our uninstall space.

    :param str package: Package short name
    :rtype: set
    """
    data = crypy.reg.get(_make_key(package), NAME, DOMAIN, HKEY, silent=True)
    if data is None:
        return set()
    else:
        return set(json.loads(data))


def set_files(package, files):
    """
    Sets a packages file list. Removes the whole entry if an empty list was provided.

    :param str package: Package short name
    :param list files: List of files to set. files=[] removes the setting in registry!
    """
    if not files:
        crypy.reg.delete(_make_key(package), os.path.join(DOMAIN, NAME), hkey=HKEY)
    else:
        if isinstance(files, basestring):
            files = [files]

        files = set(files)
        data = json.dumps(list(files), indent=None, separators=(',', ':'), sort_keys=True)
        crypy.reg.set(_make_key(package), data, NAME, DOMAIN, HKEY, silent=True)


def add_file(package, path):
    """
    Adds a file to the packages file list.

    :param str package: Package short name
    :param str path: full path to the file
    """
    path = os.path.normpath(path).strip()
    current_files = get_files(package)
    if path not in current_files:
        log.debug('Adding file to reg! package: %s, file: %s' % (package, path))
        current_files.add(path)
        set_files(package, current_files)


def add_files(package, paths):
    """
    Adds a file to the packages file list.

    :param str package: Package short name.
    :param list path: List of full paths to files.
    """
    current_files = get_files(package)
    if not isinstance(paths, (list, tuple, set)):
        raise RuntimeError('add_files needs a list as input!')

    for path in paths:
        path = os.path.normpath(path).strip()
        if path not in current_files:
            log.debug('Adding file to reg! package: %s, file: %s' % (package, path))
            current_files.add(path)

    set_files(package, current_files)


def get_undo_data(package, typ):
    value_name = _make_key(package, typ)
    data = crypy.reg.get(value_name, NAME, DOMAIN, HKEY, silent=True)
    if data is None:
        return {}
    else:
        return json.loads(data)


def set_undo_data(package, typ, data):
    value_name = _make_key(package, typ)
    if not data:
        crypy.reg.delete(value_name, os.path.join(DOMAIN, NAME), hkey=HKEY)
    else:
        data_string = json.dumps(data, indent=None, separators=(',', ':'), sort_keys=True)
        crypy.reg.set(value_name, data_string, NAME, DOMAIN, HKEY, silent=True)


def _make_key(name, *attrs):
    return '_'.join([PACKAGE_KEY, name] + list(attrs))


if __name__ == '__main__':
    import pprint
    data = crypy.reg.get(key=NAME, domain=DOMAIN, hkey=HKEY, silent=True)
    pprint.pprint(data)

    k = _make_key('lala', 'asfda')
    print('k: %s' % k)
