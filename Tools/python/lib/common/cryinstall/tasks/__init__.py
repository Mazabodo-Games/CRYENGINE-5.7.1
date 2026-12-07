"""
All types of task objects that the setup packages can make use of.

The idea is that the tasks find out if they are done by themselves & turn their done variable True.
Otherwise they provide a "do" method to finish themselves.::

    task.do()   # performs the installation
    task.done   # queries if there is nothing left to do

Copyright 2001-2016 Crytek GmbH / Crytek Group. All rights reserved.
"""
import traceback

from cryinstall import registry
from tasks_common import _Task, Type, Errors, Reasons
from cryinstall.tasks.file import FileInstallTask, FileDeleteTask, FolderCleanupTask
from cryinstall.tasks.ini import IniWriteTask, IniRevertTask
from cryinstall.tasks.reg import RegSetTask, RegRevertTask, RegKeyDeleteTask
from cryinstall.tasks.env import EnvironmentSetTask, EnvironmentRemoveTask
from cryinstall.tasks.filetype import FileTypeSetTask, FileTypeRevertTask
from crypy import log


class FunctionCallTask(_Task):

    def __init__(self, do_function, done_function=None, description=''):
        super(FunctionCallTask, self).__init__('', description)
        self.do_function = do_function
        self.done_function = done_function

    def do(self):
        try:
            self.do_function()
        except RuntimeError as error:
            log.error(traceback.format_exc().strip())
            log.error('Error executing do_function %s\n%s' % (self.__class__.__name__, error))

    @property
    def done(self):
        try:
            return self.done_function()
        except RuntimeError as error:
            log.error(traceback.format_exc().strip())
            log.error('Error executing done_function %s\n%s' % (self.__class__.__name__, error))
            return False


class SettingsRevertTask(_Task):

    def __init__(self, settings_class, description=''):
        """
        :param crypy.settings.SettingsClass settings_class: Settings class to be checked.
        """
        super(SettingsRevertTask, self).__init__('', description)
        self.settings_class = settings_class

    @property
    def done(self):
        return not self.settings_class.is_dirty()

    def do(self):
        self.settings_class.revert_to_default()


class DisplayOnlyTask(_Task):
    def __init__(self, description):
        super(DisplayOnlyTask, self).__init__('', description)
        self.reason = ' '
        self._done = True


def get_reg_file_delete_task(package_name, package_object, keep_files=None, check_admin=False):
    """
    To either uninstall completely or clean up files that are not needed in the current
    installation. Looks up the registry entries for the given package and creates a task
    for deleting them all, if not listed in keep_files.

    :param str package_name: The package short name to look up ('ps', 'max', ...)
    :param packages.BasePackage package_object: The package instance to append the task to, if any.
    :param list keep_files: List of files to not delete. Like ones you just installed.
    :param bool check_admin: To check if the deletion may need admin rights.
    """
    files = registry.get_files(package_name)
    if keep_files:
        files = [f for f in files if f not in keep_files]

    if files:
        task = FileDeleteTask(package_name, files)
        if check_admin:
            task.check_admin()
        package_object.add_task(task)

    folder_cleanup_task = FolderCleanupTask(package_name)
    if not folder_cleanup_task.done:
        package_object.add_task(folder_cleanup_task)


if __name__ == '__main__':
    import unittest
    import cryinstall.test.task_test
    unittest.main(cryinstall.test.task_test, verbosity=2)
    import cryinstall.test.file_task_test
    unittest.main(cryinstall.test.file_task_test, verbosity=2)
