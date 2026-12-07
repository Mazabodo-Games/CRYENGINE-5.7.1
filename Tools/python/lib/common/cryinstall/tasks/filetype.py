"""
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

Copyright 2001-2016 Crytek GmbH / Crytek Group. All rights reserved.
"""
import os
import crypy.environment
from tasks_common import Errors
from cryinstall.tasks.reg import RegSetTask, RegRevertTask

FILE_EXTS_PATH = 'Software\\Microsoft\\Windows\\CurrentVersion\\Explorer\\FileExts'


class FileTypeSetTask(RegSetTask):

    def __init__(self, type_dict, package_name, task_key, description=''):
        self.type_dict = type_dict
        self.user_choice_path = os.path.join(FILE_EXTS_PATH, self.type_dict['ext'], 'UserChoice')
        reg_dict = self.get_reg_dict(type_dict)
        super(FileTypeSetTask, self).__init__(reg_dict, package_name, description, task_key)

        if not crypy.environment.is_admin() and not self.done:
            self.error = Errors.admin_rights_needed

    @property
    def done(self):
        if self.has_user_choice():
            return False
        return super(FileTypeSetTask, self).done

    def do(self):
        # delete UserChoice entry if any,
        # otherwise clicking such a file will still take the override.
        crypy.reg.delete(key=self.user_choice_path, hkey=crypy.reg.HK.CU, silent=True)
        return RegSetTask.do(self)

    def get_reg_dict(self, type_dict):
        reg_dict = {}
        for name, key, value_name in [('name_key', type_dict['ext'], ''),
                                      ('content_type', type_dict['ext'], 'Content Type'),
                                      ('display_name', type_dict['name_key'], ''),
                                      ('icon', os.path.join(type_dict['name_key'], 'DefaultIcon'), ''),
                                      ('default_command', os.path.join(type_dict['name_key'], 'shell'), '')]:
            reg_dict.setdefault(key, {})[value_name] = type_dict.get(name)

        for command in type_dict.get('commands', []):
            for name, key, value_name in [('command', os.path.join(type_dict['name_key'], 'shell', command['name'], 'command'), ''),
                                          ('display_name', os.path.join(type_dict['name_key'], 'shell', command['name']), ''),
                                          ('icon', os.path.join(type_dict['name_key'], 'shell', command['name']), 'Icon')]:
                reg_dict.setdefault(key, {})[value_name] = command.get(name)
        return {'HKCR': reg_dict}

    def has_user_choice(self):
        return crypy.reg.get('Progid', path=self.user_choice_path, silent=True) is not None


class FileTypeRevertTask(RegRevertTask):

    def __init__(self, package_name, task_key, description=''):
        super(FileTypeRevertTask, self).__init__(package_name, description, task_key=task_key)

        if not crypy.environment.is_admin() and not self.done:
            self.error = Errors.admin_rights_needed
