"""
crysetup.tasks._common

Copyright 2001-2016 Crytek GmbH / Crytek Group. All rights reserved.
"""


class Type(object):
    """
    For string free task type comparing
    """
    install = 'install'
    uninstall = 'uninstall'
    update = 'update'


class Errors(object):
    """
    To have all error texts in one place and being able to test against.
    """
    file_inexistent = 'File inexistent!'
    file_dir_cannot_create = 'File directory coult not be created!'
    file_cannot_write = 'File cannot be written!'
    file_cannot_copy = 'File could not be copied!'
    file_different = 'File still different!'
    file_not_deleted = 'Files could not be deleted!'
    file_read_only = 'File write protection is locked!'
    admin_rights_needed = 'Task needs Admin Rights!'
    version_unsupported = 'Version unsupported!'


class Reasons(object):
    """
    To have all reason texts in one place and being able to test against.
    """
    file_not_installed = 'not installed'
    file_different = 'version different'
    not_set = 'not set'
    needs_changes = 'needs changes'
    ini_needs_changes = 'needs changes'
    ini_inexistent = 'needs to be created'
    reg_key_inexistent = 'key to be set'
    reg_value_inexistent = 'value to be created'
    reg_value_different = 'value to be updated'
    files_to_remove = 'found files to remove'
    folders_to_remove = 'found directories to remove'
    cleanup_needed = 'needs cleanup'


class _Task(object):
    """
    Base task template object to inherit from
    """

    def __init__(self, package_name, description=''):
        """
        :param str package: Name of the package under which the file will be un/installed
        """
        self.package_name = package_name
        self.description = description
        self._done = False
        #: short text about why the task needs to be performed
        self.reason = ''
        #: short text about problems with performing the task
        self.error = ''

    def do(self):
        """to perform the task"""
        pass

    @property
    def done(self):
        """to tell if the task is finished already"""
        return self._done

    def get_summary_string(self):
        """
        Creates & returns a formated string with anything interesting about this task object.
        :rtype: str
        """
        text = 'Task Object: %s %s: \n' % (self.__class__.__name__, self.__class__)
        for name, attr in [('descr', self.description), ('reason', self.reason), ('error', self.error)]:
            if attr:
                text += '    %s: %s\n' % (name, attr)
        text += '    done: %s\n' % self.done
        if self.__class__.__name__ == 'FileInstallTask':
            text += '    files:\n      ' + '\n      '.join(self.target_file)
        return text

    def pprint(self):
        """
        Just pretty prints the get_summary_string.
        """
        print(self.get_summary_string())

    @property
    def type(self):
        return self.__class__.__name__


if __name__ == '__main__':
    pass
