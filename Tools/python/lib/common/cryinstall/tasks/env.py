"""
Copyright 2001-2016 Crytek GmbH / Crytek Group. All rights reserved.
"""
import os
import subprocess

import crypy.reg
from tasks_common import _Task, Reasons

SUCCESS_MSG = 'SUCCESS: Specified value was saved.'


class EnvironmentSetTask(_Task):

    def __init__(self, key, value, description=''):
        """
        Makes sure an environment variable is set.

        :param str key: The value name.
        :param str value: The actual value.
        """
        super(EnvironmentSetTask, self).__init__('', description)
        self.key = key
        self.value = value

    @property
    def done(self):
        value = crypy.reg.get(self.key, path='Environment', silent=True)
        if value is None or value == '':
            self.reason = Reasons.not_set
            return False
        elif value != self.value:
            self.reason = Reasons.needs_changes
            return False
        else:
            return True

    def do(self):
        os.environ[self.key] = str(self.value)
        # crypy.reg.set(self.key, str(self.value), path='Environment', silent=True)
        # without `setx` the path will not be available until next logon
        subprocess.call(['setx', self.key, str(self.value)], shell=True)


class EnvironmentRemoveTask(_Task):

    def __init__(self, key, description=''):
        """
        Makes sure an environment variable is removed.

        :param str key: The value name to delete.
        """
        super(EnvironmentRemoveTask, self).__init__('', description)
        self.key = key

    @property
    def done(self):
        value = crypy.reg.get(self.key, path='Environment', silent=True)
        return value is None or value == ''

    def do(self):
        os.environ[self.key] = ''
        subprocess.call(['setx', self.key, ''], shell=True)
        crypy.reg.delete(self.key, 'Environment', silent=True)


if __name__ == '__main__':
    pass
