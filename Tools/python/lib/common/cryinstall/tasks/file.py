"""
crypy.tasks.file

Copyright 2001-2016 Crytek GmbH / Crytek Group. All rights reserved.
"""
import os
import errno
import shutil
import pprint

import crypy.file
import crypy.paths
import crypy.environment
from crypy import log

from cryinstall import registry
from tasks_common import _Task, Errors, Reasons
from crypy.util import five

DIRECTORY_KEY = 'dirs_created'


class FileInstallTask(_Task):
    """
    File copy and installation task.

    Registers itself to the given package space in windows uninstall registry to
    also be able to uninstall itself.
    """

    def __init__(self, package_name, source_file, target_file, description='',
                 copy_only=False, target_only_done=False):
        """
        :param str package_name: short name of the package to install the file for
        :param str source_file: Path of the file in tools repository.
        :param str target_file: Target path where the file should be placed.
        :param str description: Short text about the task to be shown in ui if any.
        :param bool copy_only: To keep the task from storing the installation in the registry.
        :param bool target_only_done: To mark the Task done if the target is in place but no source.
        """
        target_file = _ensure_iterable(target_file)
        if not description:
            description = 'FileInstallTask (%i)' % len(target_file)

        super(FileInstallTask, self).__init__(package_name, description)
        self.source_file = _ensure_iterable(source_file)
        self.target_file = target_file
        self.copy_only = copy_only
        self.target_only_done = target_only_done
        self._changes = {}
        self._file_diffs = None

        self.num_files = self.check_file_counts()
        self.check_basenames()

        if not self.exists:
            if self.target_only_done and self.target_exists:
                self._done = True
            else:
                self.error = Errors.file_inexistent
            return

        if not self.target_exists:
            self.reason = Reasons.file_not_installed
        else:
            if self.is_different:
                self.reason = Reasons.file_different
            else:
                self._done = True

    @property
    def exists(self):
        """Returns True if all source files exist"""
        return all([os.path.isfile(f) for f in self.source_file])

    @property
    def target_exists(self):
        """Returns True if all target files exist"""
        return len(list(self.existing_target())) == self.num_files

    def existing_target(self):
        """Generator over exising target files."""
        for f in self.target_file:
            if os.path.isfile(f):
                yield f

    def files(self):
        """Generator over source, target file bundles"""
        for i in range(self.num_files):
            yield self.source_file[i], self.target_file[i]

    @property
    def is_different(self):
        """Compares sha256 hashes from source and target files."""
        for source, target in self.files():
            try:
                if crypy.file.get_hash(source) != crypy.file.get_hash(target):
                    return True
            except IOError:
                return True
        return False

    @property
    def different_files(self):
        if self._file_diffs is None:
            self.get_file_differences()
        return self._file_diffs

    def get_file_differences(self):
        """
        Browses the source and target files and collects existing different pairs.
        """
        self._file_diffs = []
        for source, target in self.files():
            try:
                if crypy.file.get_hash(source) != crypy.file.get_hash(target):
                    self._file_diffs.append((source, target))
            except IOError:
                continue
        return self._file_diffs

    @property
    def write_test(self):
        """
        Tests write permission via open-append. os.access with os.W_OK is only looking
        at the file attributes and thus would still say it's writable although it's locked.

        If target file is inexistent the deepest found directory is tested
        for writing.

        :return: False for any target file that could not be written. True if all succeeded.
        :rtype: bool
        """
        for f in self.target_file:
            if not crypy.file.write_test(f):
                return False
        return True

    def do(self):
        """
        Perform the file installation/update

        * check target directory existence
        * check target files to be writable
        * perform the copying
        * check for differences again
            * not different: done!
                * register file
            * log error
        """
        self._done = False
        self._changes = {DIRECTORY_KEY: {},
                         'files_updated': [],
                         'files_installed': [],
                         'backup_files': {}}

        if not self.exists:
            if self.target_only_done and self.target_exists:
                self._done = True
                return

            self.error = Errors.file_inexistent

            missing = [f for f in self.source_file if not os.path.isfile(f)]
            log.error('%s: %s' % (self.error, pprint.pformat(missing)))
            return

        # make sure directories exist
        dirs_to_create = get_dir_creation_map(self.target_file)
        for exist_path, new_paths_list in five.iteritems(dirs_to_create):
            for new_path in new_paths_list:
                try:
                    os.makedirs(os.path.join(exist_path, new_path))
                    self._changes[DIRECTORY_KEY].setdefault(exist_path, []).append(new_path)
                except Exception as error:
                    self.error = Errors.file_dir_cannot_create
                    log.error('%s - %s\n  %s' % (self.error, os.path.join(exist_path, new_path), error))
                    self._rollback()
                    return

        # make sure target files are writable
        for f in self.existing_target():
            if not crypy.file.write_enable(f):
                self.error = Errors.file_read_only
                log.error('%s - %s' % (self.error, f))
                self._rollback()
                return

        # now actually try the copying
        for source, target in self.files():
            try:
                if os.path.isfile(target):
                    tmp_name = crypy.file.get_dummy_name(crypy.paths.get_temp(), prefix='crysetup', ext='bak')
                    os.rename(target, tmp_name)
                    self._changes['backup_files'][target] = tmp_name
                    self._changes['files_updated'].append(target)
                else:
                    self._changes['files_installed'].append(target)
                shutil.copy2(source, target)
            except Exception as error:
                self.error = Errors.file_cannot_copy
                log.error('%s - %s\n  %s' % (self.error, target, error))
                self._rollback()
                return

        # self-check for differences again
        if self.is_different:
            self.error = Errors.file_different
            log.error('%s: %s' % (self.error, self.target_file))
        else:
            self._done = True
            if not self.copy_only:
                registry.add_files(self.package_name, self.target_file)

                this_reg_folders = registry.get_undo_data(self.package_name, DIRECTORY_KEY)
                if not isinstance(this_reg_folders, dict):
                    this_reg_folders = {}

                for exist_path, new_paths_list in five.iteritems(self._changes[DIRECTORY_KEY]):
                    for new_path in new_paths_list:
                        this_reg_folders.setdefault(exist_path, []).append(new_path)
                registry.set_undo_data(self.package_name, DIRECTORY_KEY, this_reg_folders)
        self._changes = {}

    def check_basenames(self):
        for source, target in self.files():
            if os.path.basename(source).lower() != os.path.basename(target).lower():
                log.warn('Source basename != Target basename!! (%s != %s)' % (source, target))

    def check_file_counts(self):
        num_files = len(self.source_file)
        num_targets = len(self.target_file)
        if num_files != num_targets:
            raise RuntimeError('%s - number of input file mismatch! %i <> %i'
                               % (self.__class__.__name__, num_files, num_targets))
        return num_files

    def check_admin(self):
        if not self.done and not crypy.environment.is_admin():
            if not self.write_test:
                self.error = Errors.admin_rights_needed

    def _rollback(self):
        for f in self._changes['files_installed']:
            crypy.file.delete(f, silent=True)

        for f in self._changes['files_updated']:
            shutil.copy2(self._changes['backup_files'][f], f)
            crypy.file.delete(self._changes['backup_files'][f], silent=True)

        cleanup_dirs(self._changes[DIRECTORY_KEY])


class FileDeleteTask(_Task):
    """
    File deletion task. Mostly for cleanup tasks.
    """

    def __init__(self, package_name, files, description=''):
        if not isinstance(files, (list, tuple, set)):
            files = [files]
        if not description:
            description = 'FileDeleteTask (%i)' % len(files)

        super(FileDeleteTask, self).__init__(package_name, description)

        self.files = files

    def do(self):
        """
        perform the file deletion
        """
        if self.package_name:
            reg_files = registry.get_files(self.package_name)
        else:
            reg_files = []
        failed = []
        for item in self.files:
            crypy.file.delete(item, remove_write_protection=True, silent=True)
            if os.path.exists(item):
                failed.append(object)
            elif item in reg_files:
                reg_files.remove(item)

        self._done = failed == []
        if failed:
            self.error = Errors.file_not_deleted
            log.error('%s: %s' % (self.error, failed))

        if self.package_name:
            registry.set_files(self.package_name, reg_files)

    def check_admin(self):
        if not self.done and not crypy.environment.is_admin():
            for f in self.files:
                if not os.path.isfile(f):
                    continue
                if not crypy.file.write_test(f):
                    self.error = Errors.admin_rights_needed
                    break

    @property
    def done(self):
        reg_files = registry.get_files(self.package_name)
        for item in self.files:
            if os.path.exists(item) or item in reg_files:
                self.reason = Reasons.files_to_remove
                return False
        self.reason = ''
        return True


class FolderCleanupTask(_Task):
    """
    Directory cleaup task that just loops through the
    registered folders of the given package and tries to remove them.
    """
    def __init__(self, package_name, description=''):
        """
        :param str package_name: Short name of the package to get the according dir_map from.
        :param str description: Short text about the task to be shown in ui if any.
        """
        super(FolderCleanupTask, self).__init__(package_name, description)

        dir_map = registry.get_undo_data(self.package_name, DIRECTORY_KEY)
        if dir_map and is_empty(dir_map):
            self.reason = Reasons.cleanup_needed
        else:
            self._done = True

    def do(self):
        leftovers = {}
        dir_map = registry.get_undo_data(self.package_name, DIRECTORY_KEY)
        if dir_map:
            leftovers = cleanup_dirs(dir_map)
            registry.set_undo_data(self.package_name, DIRECTORY_KEY, leftovers)
        if leftovers:
            self.error = Errors.file_not_deleted
            self._done = False
        else:
            self._done = True
        return leftovers


def get_dir_creation_map(files):
    """
    From a list of target file names creates a compact dictionary
    of directories to be created.
    The structure of such "dir_map" dictionary looks like this::

        {'c:\existing\directory': ['new_dir\subdir',
                                   'new_dir\subdir2',
                                   'another_new_dir'],
         'c:\existing\folder': ['new_other_dir']}

    :rtype: dict
    """
    folders = {}
    for f in files:
        this_dir = os.path.dirname(f)
        if os.path.isdir(this_dir):
            continue
        exist_path = crypy.file.find_existing_dir(this_dir)
        new_path = os.path.relpath(this_dir, exist_path)

        if exist_path not in folders:
            folders[exist_path] = [new_path]
        else:
            add_this = True
            for i, listed in enumerate(folders[exist_path]):
                if new_path.startswith(listed):
                    folders[exist_path][i] = new_path
                    add_this = False
                    break
                if listed.startswith(new_path):
                    add_this = False
                    break
            if add_this:
                folders[exist_path].append(new_path)
    return folders


def cleanup_dirs(dir_map):
    """
    From a dir creation dictionary (see get_dir_creation_map()) tries to
    loop through the folder to delete them if they're empty.

    :param dict dir_map: Dictionary of supposed to be empty folders.
    :return: dir_map of leftover dictionaries.
    :rtype: dict
    """
    leftovers = {}

    for exist_path, del_paths_list in five.iteritems(dir_map):
        for del_path in del_paths_list:
            while del_path:
                try:
                    os.rmdir(os.path.join(exist_path, del_path))
                    # on successful delete look up leftover list to remove it from if in
                    if del_path in leftovers.get(exist_path, []):
                        leftovers[exist_path].remove(del_path)
                        if not leftovers[exist_path]:
                            del leftovers[exist_path]
                except WindowsError as error:
                    if error.errno == errno.ENOTEMPTY:
                        not_in = True
                        # do not list again if already listed as subpath
                        for lpath in leftovers.get(exist_path, []):
                            if lpath.startswith(del_path):
                                not_in = False
                                break
                        if not_in:
                            leftovers.setdefault(exist_path, []).append(del_path)
                        break
                    if error.errno == errno.ENOENT:
                        pass
                    else:
                        raise(error)
                del_path = os.path.dirname(del_path)
    return leftovers


def is_empty(dir_map):
    for directory, subdirs in five.iteritems(dir_map):
        for subdir in subdirs:
            this_dir = os.path.join(directory, subdir)
            if os.path.isdir(this_dir) and os.listdir(this_dir):
                return False
    return True


def _ensure_iterable(obj):
    if not isinstance(obj, (list, tuple, set)):
        return [obj]
    else:
        return obj


if __name__ == '__main__':
    import unittest
    import cryinstall.test.file_task_test
    unittest.main(cryinstall.test.file_task_test, verbosity=2)
