"""
To get and set connections of windows file types.
For instance ".py"
* What's it's name?
* What is the icon,
* what happens on double click,
* what other options are on right click
...

To use it get() a file type::

    from crypy.util import filetypes
    type_dict = filetypes.get()


modify the returned dictionary and set it back like::

    filetypes.set_type(type_dict)


Copyright 2001-2016 Crytek GmbH / Crytek Group. All rights reserved.
"""
from pprint import pprint
from os.path import join

import crypy.reg
from crypy import log


FILE_EXTS_PATH = 'Software\\Microsoft\\Windows\\CurrentVersion\\Explorer\\FileExts'


def get(ext):
    """
    From a given extension (e.g. '.py') fetches dictionary of according info including:
    display_name, icon, commands ...

    :param str ext: Extension string of a file type.
    :rtype: dict
    """
    ext = ext.lower()
    if not ext.startswith('.'):
        ext = '.' + ext
    type_dict = {'ext': ext}
    ext_dict = _regget(ext)
    if ext_dict == {}:
        return type_dict

    type_dict['name_key'] = ext_dict.pop('')
    type_dict['content_type'] = ext_dict.get('Content Type', 'text/plain')
    type_dict['display_name'] = _regget(type_dict['name_key'], '')
    type_dict['icon'] = _regget(join(type_dict['name_key'], 'DefaultIcon'), '')
    type_dict['commands'] = []
    for command_name in crypy.reg.get(path=join(type_dict['name_key'], 'shell'), subkey=True,
                                      hkey=crypy.reg.HK.CLASSES_ROOT, silent=True):
        type_dict['commands'].append(get_command(type_dict['name_key'], command_name))
    type_dict['default_command'] = _regget(join(type_dict['name_key'], 'shell'), '')
    type_dict['user_choice'] = get_user_choice(ext)
    return type_dict


def get_command(name_key, command_name):
    """
    Gets command info from a given type and command name

    :param str name_key: type "name key" of a file type.
    :param str command_name: well, the commands name
    :rtype: dict
    """
    command_dict = {'name': command_name}
    command_dict['display_name'] = _regget(join(name_key, 'shell', command_name), '')
    command_dict['icon'] = _regget(join(name_key, 'shell', command_name), 'Icon')
    command_dict['command'] = _regget(join(name_key, 'shell', command_name, 'command'), '')
    return command_dict


def set_type(type_dict):
    """
    """
    currently_set = get(type_dict['ext'])
    dirty = False
    #if type_dict.get('name_key') and currently_set.get('name_key') !=
    for name, key, value_name in [('name_key', type_dict['ext'], ''),
                                  ('content_type', type_dict['ext'], 'Content Type'),
                                  ('display_name', type_dict['name_key'], ''),
                                  ('icon', join(type_dict['name_key'], 'DefaultIcon'), ''),
                                  ('default_command', join(type_dict['name_key'], 'shell'), '')]:
        value = type_dict.get(name)
        current = currently_set.get(name)
        if value == current:
            continue
        dirty = True

        log.debug('setting "%s":"%s" from "%s" to "%s"' % (key, value_name, current, value))
        crypy.reg.set(value_name, value, path=key, hkey=crypy.reg.HK.CLASSES_ROOT)

    for command in type_dict.get('commands', []):
        # look if the command name is currently set
        current_command = {}
        for c in currently_set.get('commands', []):
            if c.get('name') == command['name']:
                current_command = c
                break

        for name, key, value_name in [('command', join(type_dict['name_key'], 'shell', command['name'], 'command'), ''),
                                      ('display_name', join(type_dict['name_key'], 'shell', command['name']), ''),
                                      ('icon', join(type_dict['name_key'], 'shell', command['name']), 'Icon')]:
            value = command.get(name)
            current = current_command.get(name)
            if value == current:
                continue
            dirty = True

            log.debug('setting "%s":"%s" from "%s" to "%s"' % (key, value_name, current, value))
            crypy.reg.set(value_name, value, path=key, hkey=crypy.reg.HK.CLASSES_ROOT)

    return dirty


def get_user_choice(ext):
    """
    Fetches the UserChoice setting for a given file type
    which is set when a user uses "Open With" on a file type and selects "always open with ..."

    :param str ext: The file extension with a starting dot like ".py"
    :return: The set UserChoice string or None if not set.
    :rtype: str
    """
    user_choice = crypy.reg.get('Progid', path=join(FILE_EXTS_PATH, ext, 'UserChoice'), hkey=crypy.reg.HK.CU, silent=True)
    return user_choice


def _regget(key, value_name=None):
    if value_name is not None:
        return crypy.reg.get(value_name, path=key, hkey=crypy.reg.HK.CLASSES_ROOT, silent=True)
    else:
        return crypy.reg.get(path=key, hkey=crypy.reg.HK.CLASSES_ROOT, silent=True)


def _test():
    # a little test to set py-file connection:
    type_dict = {'commands': [{'name': 'open',
                               'command': u'"C:\\techart\\dev\\python\\python27\\python.exe" "%1" %*',
                               'display_name': u'call python script',
                               'icon': u'C:\\techart\\dev\\python\\python27\\DLLs\\py.ico'}],
                 'content_type': u'text/plain',
                 'default_command': u'open',
                 'display_name': u'Python File',
                 'ext': '.py',
                 'icon': u'C:\\techart\\dev\\python\\python27\\DLLs\\py.ico',
                 'name_key': u'Python.File',
                 'user_choice': None}

    result = set_type(type_dict)
    pprint(result)
    return

    print('result: %s' % result)
    if result:
        data = get('py')
        pprint(data)


if __name__ == '__main__':
    _test()
