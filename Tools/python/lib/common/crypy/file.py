"""
crypy.file

Copyright 2001-2018 Crytek GmbH / Crytek Group. All rights reserved.
"""
import os
import stat
import time
import ctypes
import struct
import hashlib
import traceback
from fnmatch import fnmatch

from crypy import log
import crypy.util.str

ILLEGAL_CHARS = r'<>:"|/\?*'
ILLEGAL_NAMES = ['con', 'prn', 'aux', 'nul', 'com1', 'com2', 'com3', 'com4', 'com5', 'com6', 'com7',
                 'com8', 'com9', 'lpt1', 'lpt2', 'lpt3', 'lpt4', 'lpt5', 'lpt6', 'lpt7', 'lpt8', 'lpt9']
DEFAULT_HASHER_BLOCKSIZE = 65536


def delete(path, remove_write_protection=True, silent=False):
    """
    Tries to delete any given path or list of files.
    Even walks down sub dirs of a given folder path.
    """
    if isinstance(path, (tuple, list, set)):
        for item in path:
            delete(item, remove_write_protection, silent)
        return

    if not os.path.exists(path):
        if not silent:
            log.error('Could not delete inexistent: %s! (%s)' % (os.path.basename(path), path))
        return

    if os.path.isfile(path):
        if not is_write_enabled(path):
            if remove_write_protection:
                write_enable(path)
            else:
                log.error('Could not delete write-protected: %s! (%s)' % (os.path.basename(path), path))
                return

        os.remove(path)
    else:
        empty_folders = []
        for dirpath, _dirnames, filenames in os.walk(path, topdown=False):
            delete([os.path.join(dirpath, f) for f in filenames], remove_write_protection, silent)
            empty_folders.append(dirpath)
            try:
                os.rmdir(dirpath)
            except OSError as error:
                log.debug('error: %s' % error)


def write_enable(path):
    """
    Changes or checks the write permission of a file.

    If a file is locked by an application this can still say it's writable!
    Use write_test() to check for file locks like that.

    .. note:: https://docs.python.org/2/library/os.html#os.chmod

    :param str path: Path of the file to change the writable state to True.
    :return: True/False depending on if the operation succeeded.
    :rtype: bool
    """
    if not os.path.exists(path):
        return False

    if is_write_enabled(path):
        return True

    os.chmod(path, stat.S_IWRITE)
    if not is_write_enabled(path):
        log.error('Could not write enable the file: %s' % path)
        return False
    return True


def write_protect(path):
    """
    Turns on the write protection at a given path.

    :param str path: Path of the file to write protect.
    :return: Success state of the operation.
    :rtype: bool
    """
    if not is_write_enabled(path):
        return True

    os.chmod(path, stat.S_IREAD)

    if is_write_enabled(path):
        log.error('Could not write protect file: %s' % path)
        return False
    return True


def is_write_enabled(path):
    """
    Returns True/False for a file paths writable/write-protection/read-only state.
    :param str path: Path of the file to check.
    :rtype: bool
    """
    return os.access(path, os.W_OK)


def get_folder_dict(path, relative=True, _remove_base_dir_dot=True):
    """
    Creates a flat dictionary of a folder structure of a given path

    {   '.': []
        'folder_name1': ['file_name.xy'],
        'folder_name1/bsgbvsev': [],
        ...    }

    :param bool relative: makes keys of dict relative/absolute to given path, default True
    """
    structure = {}
    for dirpath, _dirnames, filenames in os.walk(path):
        if relative:
            if _remove_base_dir_dot and path == dirpath:
                structure[''] = filenames
            else:
                structure[os.path.relpath(dirpath, path)] = filenames
        else:
            structure[dirpath] = filenames
    return structure


def is_64bit(path):
    """
    Returns True if a dll or executable is 64bit.
    For our Max plugins we actually don't offer any 32 versions anymore.
    But we need the check because Max already crashes on start when you put a wrong bitted plugin.

    http://stackoverflow.com/a/1345697/469322
    """
    IMAGE_FILE_MACHINE_I386 = 332
    IMAGE_FILE_MACHINE_IA64 = 512
    IMAGE_FILE_MACHINE_AMD64 = 34404

    if not os.path.exists(path):
        raise IOError('File does not exist! (%s)' % path)
        return

    with open(path, 'rb') as fobj:
        s = fobj.read(2)
        if s != 'MZ':
            raise IOError('Not an EXE file! (%s)' % path)
            return
        else:
            fobj.seek(60)
            s = fobj.read(4)

            header_offset = struct.unpack("<L", s)[0]
            fobj.seek(header_offset + 4)

            s = fobj.read(2)
            machine = struct.unpack("<H", s)[0]

            if machine == IMAGE_FILE_MACHINE_I386:
                return False
            elif machine == IMAGE_FILE_MACHINE_IA64:
                return True
            elif machine == IMAGE_FILE_MACHINE_AMD64:
                return True
            else:
                raise Exception('Unknown architecture! (%s)' % path)
                return


def get_hash(path, hasher=None, blocksize=DEFAULT_HASHER_BLOCKSIZE):
    """
    By default returns a sha256 hash string digest to compare binary files.

    .. note:: http://stackoverflow.com/a/3431835/469322

    :param str path: Path of the file to get the hash value from.
    :param function hasher: Hasher function None will be made sha256 by default
        (others: md5, sha1, sha244, sha384, sha512)
    :param int blocksize: Size of chunks to read from the given file path.
    :return: Hash string for comparison.
    :rtype: str
    """
    return _get_hasher(path, hasher, blocksize).digest()


def get_hashhex(path, hasher=None, blocksize=DEFAULT_HASHER_BLOCKSIZE):
    """
    By default returns a sha256 hash string hexdigest to compare binary files and
    naming things. The hexdigest contains only hexadecimal letters.

    .. note:: http://stackoverflow.com/a/3431835/469322

    :param str path: Path of the file to get the hash value from.
    :param function hasher: Hasher function None will be made sha256 by default
        (others: md5, sha1, sha244, sha384, sha512)
    :param int blocksize: Size of chunks to read from the given file path.
    :return: Hash string for comparison or naming.
    :rtype: str
    """
    return _get_hasher(path, hasher, blocksize).hexdigest()


def _get_hasher(path, hasher=None, blocksize=DEFAULT_HASHER_BLOCKSIZE):
    if hasher is None:
        # hasher = hashlib.md5()
        hasher = hashlib.sha256

    with open(path, 'rb') as fobj:
        buf = fobj.read(blocksize)
        hasherobj = hasher()
        while len(buf) > 0:
            hasherobj.update(buf)
            buf = fobj.read(blocksize)
    return hasherobj


def explore(path='', try_folder=False, *_args):
    """
    Opens up windows explorer with either given a folder or file selected.

    @param str path: full path location of a file or folder
    @param bool try_folder: If file is unavailable: try to open up the directory of given path.
    """
    import subprocess
    if not path:
        subprocess.Popen(['explorer.exe'])
        return True

    if os.path.isfile(path):
        subprocess.Popen(['explorer.exe', '/select,', os.path.normpath(path)])
        return True
    elif os.path.isdir(path):
        subprocess.Popen(['explorer.exe', os.path.normpath(path)])
        return True
    else:
        if try_folder:
            log.error('Cannot explore to path! Trying its folder ... (%s)' % path)
            path = os.path.dirname(path)
            return explore(path, try_folder=False)

        log.error('Cannot explore to path! Does NOT exists! (%s)' % path)
        return False


def get(path, ext=None, strip_ext=False, fullpath=False, subfolders=False, exclude_pattern=None, _return_tuple=False):
    """
    Returns list of files at a given path.

    :param str path: path to directory to get files from
    :param str or list ext: to include only files with given extension
    :param bool strip_ext: removes extension from list of returned file names
    :param bool fullpath: returns list of full paths, ignores strip_ext!
    :param bool subfolders: to walk down the file structure
    :param str exclude_pattern: fnmatch style pattern to exclude matching files
    :param bool _return_tuple: to return the internally built list of tuples [(path, basename, base_no_ext, ext)]
    :rtype: list
    """
    if not os.path.isdir(path):
        log.error('get: Given path is not an existing directory: %s' % path)
        return []

    if exclude_pattern is not None and not isinstance(exclude_pattern, (tuple, list)):
        exclude_pattern = [exclude_pattern]

    # prepare extention checking
    check_ext = ext is not None
    ext_list = get_extension_list(ext or [])

    # to do the extension split only when needed
    check_split = check_ext or strip_ext or _return_tuple

    def matches_exclude(name, patterns):
        if not patterns:
            return False
        for pat in patterns:
            if fnmatch(name, pat):
                return True
        return False

    def collect_files(filenames, collection, exclude_pattern, check_split, ext_list, check_isfile=False):
        for this_file in filenames:
            file_path = os.path.join(path, this_file)
            if check_isfile and not os.path.isfile(file_path):
                continue

            if matches_exclude(this_file, exclude_pattern):
                continue

            if check_split:
                base, this_ext = os.path.splitext(this_file)
                if check_ext and this_ext.lower() not in ext_list:
                    continue
                collection.append((file_path, this_file, base, this_ext.lower()))
            else:
                collection.append((file_path, this_file))

    # first list all files with (path, name, base, ext)
    file_parts = []
    if subfolders:
        for dirpath, _dirs, filenames in os.walk(path):
            rel_dir = os.path.relpath(dirpath, path)
            # making path relative to original incoming "path"
            if rel_dir != '.':
                filenames = [os.path.join(rel_dir, f) for f in filenames]
            collect_files(filenames, file_parts, exclude_pattern, check_split, ext_list)
    else:
        collect_files(os.listdir(path), file_parts, exclude_pattern, check_split, ext_list, True)

    # finally return to your desires
    if _return_tuple:
        return file_parts
    if not fullpath:
        if strip_ext:
            return [f[2] for f in file_parts]
        else:
            return [f[1] for f in file_parts]
    else:
        if strip_ext:
            # this is a weird combo, but well...
            return [os.path.splitext(f[0])[0] for f in file_parts]
        else:
            return [f[0] for f in file_parts]


def find_files(path, include_expressions, exclude_expressions=None):
    """
    Searches a directory for files matching any of the include expressions, and not matching any of the exclude expressions.

    .. note:: Include and exclude expressions are evaluated relative to the in_directory path.

    :param str path: Path to the directory to search for files.
    :param str or list include_expressions: Include files if their path matches ANY of these regular expressions.
    :param str or list exclude_expressions: Exclude files if their paths matches ANY of these regular expressions.
    :return: List of file paths found matching the criteria
    :rtype: list
    """
    file_paths = []

    if not isinstance(include_expressions, list):
        include_expressions = [include_expressions]

    if not exclude_expressions:
        exclude_expressions = []
    elif not isinstance(exclude_expressions, list):
        exclude_expressions = [exclude_expressions]

    for root, _, filenames in os.walk(path):
        for filename in filenames:

            file_path = os.path.relpath(os.path.join(root, filename), start=path)

            ignore = True

            for exp in include_expressions:
                if fnmatch(file_path, exp):
                    ignore = False
                    continue

            if ignore:
                continue

            for exp in exclude_expressions:
                if fnmatch(file_path, exp):
                    ignore = True
                    continue

            if not ignore:
                file_paths.append(os.path.join(root, filename))

    return file_paths


def get_folders(path, fullpath=False):
    """
    Returns list of folders at a given path.

    :param bool fullpath: returns list of full paths of found folders
    """
    if not os.path.isdir(path):
        log.error('get_folders: Given path is not an existing directory: "%s"' % path)
        return []
    folders = []
    for item in os.listdir(path):
        item_path = os.path.join(path, item)
        if os.path.isdir(item_path):
            if fullpath is True:
                folders.append(item_path)
            elif fullpath is False:
                folders.append(item)
            else:
                folders.append((item, item_path))
    return folders


def get_age_string(path, decimals=0, from_time=None):
    """
    Returns a human understandable 'age' of a file depending on the difference of the current
    to the files modification time. For example:
    2 weeks ago
    1 year ago
    5 minutes ago
    ...

    :param str path: Path to get the age from.
    :param int decimals: Number of digits after the comma.
    :param float from_time: Optional epoch time to feed in. If you want a specific "now"
        to check against.
    :rtype: str
    """
    if from_time is None:
        from_time = time.time()
    age = from_time - os.path.getmtime(path)
    return crypy.util.str.get_human_time_string(age, decimals)


def get_size_string(filepath, decimals=2):
    """
    From a file path creates a human readable size description like:
      44 bytes, 42.3 MB, or 353.23 KB

    :param str filepath: Path of the file to get the size from.
    :param int decimals: digits after the comma if any
    :rtype: str
    """
    return crypy.util.str.get_human_size_string(
        os.path.getsize(filepath), decimals)


def locked(path):
    """
    Checks if a file can, aside from it's permissions, be changed right now (False)
    or is already locked by another process (True).

    :param str path: file to be checked
    :rtype: bool
    """
    if os.name == 'nt':
        import msvcrt
        try:
            fd = os.open(path, os.O_APPEND | os.O_RDWR)
        except OSError:
            return True

        try:
            msvcrt.locking(fd, msvcrt.LK_NBLCK, 1)
            msvcrt.locking(fd, msvcrt.LK_UNLCK, 1)
            os.close(fd)
            return False
        except (OSError, IOError):
            os.close(fd)
            return True
    else:
        raise NotImplementedError('Only on Windows so far!')


def is_legal_name(name):
    """
    Checks if a file name can be a legal windows file name.

    https://msdn.microsoft.com/en-us/library/aa365247(v=vs.85).aspx
    http://stackoverflow.com/a/6984500/469322

    :param str name: name to check
    :rtype: bool
    """
    for l in ILLEGAL_CHARS:
        if l in name:
            log.debug('Has illegal char: %s' % name)
            return False
    base, _ext = os.path.splitext(name)
    if base.lower() in ILLEGAL_NAMES:
        log.debug('Has illegal name: %s' % name)
        return False
    return True


def is_legal_path(path):
    """
    Checks all parts of a path to see if it can be a legal windows path.

    :param str path: path to check
    :rtype: bool
    """
    _drv, path = os.path.splitdrive(path)
    path = path.replace('\\', '/')
    parts = path.split('/')
    for part in parts:
        if not is_legal_name(part):
            return False
    return True


def write_test(path):
    """
    Although you get OK via os.access you might still not be able to write
    to write a file in Program Files for instance.
    This actually tries to open a file in append mode...

    :param str path: Path to file OR directory to test writing.
    :rtype: bool
    """
    if os.path.isfile(path):
        return _write_test(path)
    else:
        return write_dir_test(path)


def write_dir_test(path):
    """
    Although you get OK via os.access you might still not be able to write to
    directories in Program Files for instance ...

    :param str path: Path to directory to test writing.
    :rtype: bool
    """
    path = find_existing_dir(path)
    dummypath = get_dummy_name(path)
    if _write_test(dummypath):
        os.remove(dummypath)
        return True
    return False


def _write_test(path):
    """
    Tries to append-write the given path.

    :rtype: bool
    """
    try:
        with open(path, 'a'):
            pass
        return True
    except IOError:
        return False


def get_dummy_name(path, prefix='', suffix='', ext=''):
    """
    Tries to create a file or folder name guaranteed to be inexistent
    under the given path. For testing, making sure not to overwrite stuff...

    :param str path: Directory path to have file name under.
    :param str prefix: String to prepend a random string.
    :param str suffix: String to append to the random string.
    :param str ext: Extension for the file name.
    :return: Full inexistent path.
    :rtype: str
    """
    import uuid

    def _make_name(p=path, pr=prefix, sfx=suffix, x=ext):
        if x:
            x = crypy.util.str.ensure_prefix(x, '.')
        n = pr + str(uuid.uuid4()) + sfx + x
        return os.path.join(p, n)

    dummypath = _make_name()

    max_tries = 32
    tries = 0
    while os.path.exists(dummypath):
        tries += 1
        if tries > max_tries:
            raise RuntimeError('Could not create a filename after %i tries! (%s)' % (max_tries, path))
        dummypath = _make_name()
    return dummypath


def get_version(path):
    """
    Utilises wmic.exe to get version info from an executable.
    This works like this on commandline no problem! But for some reason may have problems
    via Python ... specifically in the Console. Or in a standalone app like crysetup.

    :param str path: Path to a binary file that might have a file version implemented.
    :return: Version string.
    :rtype: str
    """
    import subprocess
    path = os.path.normpath(path).replace('\\', '\\\\')
    cmd = 'wmic.exe datafile where name="%s" get version /format:list' % path
    version = '0'

    try:
        with open(os.devnull, 'w+') as nul:
            output = subprocess.check_output(cmd, shell=True, stderr=nul)
            output = output.decode('utf-8').strip()

        if output.lower().startswith('version='):
            version = output.split('=', 1)[1]

    except Exception:
        if not os.path.exists(path):
            raise RuntimeError('Unable to get version from INEXISTENT file:\n  %s' % path)
        else:
            log.error(traceback.format_exc().strip())
            raise RuntimeError('Unable to get version from file:\n  %s' % path)

    return version


def find_existing_dir(path):
    """
    Traverses up a given path to find the first existing directory.
    For example::

        >>> # this will give you:
        >>> find_existing_dir('c:/existing1/existing2/NonExistent/madeup/path')
        'c:/existing1/existing2'

    :param str path: Path to analyse.
    :return: Deepest existing part of given path.
    :rtype: str
    """
    if not path:
        raise RuntimeError('find_existing_dir: Empty path given!')

    max_depth = 100
    thisdepth = 0
    lastdir = ''
    while not os.path.isdir(path):
        if lastdir == path:
            raise RuntimeError('find_existing_dir: Highest part of path still inexistent!')
        if thisdepth > max_depth:
            raise RuntimeError('find_existing_dir: maximum loop depth reached!')

        lastdir = path
        path = os.path.dirname(path)
        thisdepth += 1
    return path


def get_drive_letters():
    """
    Looks up the available Windows drive letters like::

        ['c:', 'd:', 'x:', 'y:', 'z:']

    :return: The available lowercase drive letters
    :rtype: list
    """
    if os.name != 'nt':
        raise OSError('Drive letters only exist on Windows!')

    return [l + ':' for l in map(chr, range(97, 123)) if os.path.isdir(l + ':')]


def check_type(file_path, extension_list):
    """
    Properly evaluates a given file path against a list of extension.
    The extension list has to look like::

        ['.exe', '.jpg', '.cgf']

    :param str file_path: Path to the file to check.
    :param list extension_list: List of lower-case dot-leading file extension strings.
    :rtype: bool
    """
    if not extension_list:
        return True

    return os.path.splitext(file_path)[1].lower() in extension_list


def get_extension_list(extensions):
    """
    Creates this list of lower-case dot-leading file extension strings.::

        ['.exe', '.jpg', '.cgf']

    :param (str, list) extensions: Input value as string or list with strings.
    :rtype: list
    """
    extension_list = crypy.util.str.get_string_list(extensions)
    extension_list = [crypy.util.str.ensure_prefix(ext.lower(), '.')
                      for ext in extension_list]
    return extension_list


class change_test(object):
    """
    To be used as `with` context for a simple change check ie.:
        file was created, deleted, modify time changed.

    Example::

        with change_test(filepath) as testobj:
            do_stuff(filepath)
            if not testobj.changed():
                raise RuntimeError('All hell broke loose!!')

    .. warning:: Be aware that this uses getmtime to check for the changetime!
        It has a resolution of 0.01 seconds. So if your file is written within these
        10 milliseconds the change_test will report no change at all!
        Adding a `time.sleep(0.01)` would help to avoid this. Or another change_test
        which creates a hash value upfron and one after.
    """
    def __init__(self, path):
        self.path = path
        self.exists = None
        self.m_time = None

    def changed(self):
        """
        :return: True/False if file was written/is unchanged
        :rtype: bool
        """
        exists_now = os.path.exists(self.path)
        # inexistence didn't change
        if not self.exists and not exists_now:
            return False
        # created
        elif not self.exists and exists_now:
            return True
        # deleted
        elif self.exists and not exists_now:
            return True
        # modify time changed
        elif self.m_time < os.path.getmtime(self.path):
            return True
        else:
            return False

    def __enter__(self):
        self.exists = os.path.exists(self.path)
        if self.exists:
            self.m_time = os.path.getmtime(self.path)
        return self

    def __exit__(self, type_, value, traceback):
        pass


def iterate(path):
    """
    Iterates through file items found in a given directory.
    Yields path and basename per item.

    :param str path: Path to look into.
    :return: 2 element tuple of full file-path and base name.
    :rtype: tuple
    """
    for base in os.listdir(path):
        item_path = os.path.join(path, base)
        if os.path.isfile(item_path):
            yield item_path, base


def iter_type(path, extensions):
    """
    Iterates through file items of given type(s) found in a given directory.
    All without creating the whole list upfront. Similar to os.walk this yields
    a range of per item variables in a tuple:

        * the full path to the item - "d:\\path\\filename.ext"
        * the file base name with its extension - "filename.ext"
        * the base name without the extension - "filename"
        * the extension alone - ".ext"

    For example::

        print('Files of the extension: %s' % ext)
        print('Under this path: %s' % path)

        for item_path, item_base, item_name, ext in crypy.file.iter_type(path, ext):
            print('    full path: %s' % item_path)
            print('    base name: %s' % item_base)
            print('    file name: %s' % item_name)

    :param str path: Path to look into.
    :param str / list of str ext: Extension to include.
    :return: Tuple of full path, base name and base name without extension.
    :rtype: tuple
    """
    extension_list = get_extension_list(extensions)
    for base in os.listdir(path):
        item_path = os.path.join(path, base)

        if not os.path.isfile(item_path):
            continue

        base_no_ext, ext = os.path.splitext(base)
        if ext.lower() not in extension_list:
            continue

        yield item_path, base, base_no_ext, ext


def iter_type_subdirs(path, extensions):
    """
    Iterates through file items of given type(s) found under a given path and any
    subdirectories. Without creating the whole tree upfront. Similar to os.walk
    this yields a range of per item variables in a tuple:

        * the full path to the item - "d:\\path\\filename.ext"
        * the file base name with its extension - "filename.ext"
        * the base name without the extension - "filename"
        * the extension alone - ".ext"

    For example::

        print('Files of the extension: %s' % ext)
        print('Under this path: %s' % path)

        for item_path, item_base, item_name, ext in crypy.file.iter_type(path, ext):
            print('    full path: %s' % item_path)
            print('    base name: %s' % item_base)
            print('    file name: %s' % item_name)

    :param str path: Path to look into.
    :param str / list of str ext: Extension to include.
    :return: Tuple of full path, base name, base name without extension, extension.
    :rtype: tuple
    """
    extension_list = get_extension_list(extensions)
    for dirpath, _dirnames, filenames in os.walk(path):
        for base in filenames:
            item_path = os.path.join(dirpath, base)
            base_no_ext, ext = os.path.splitext(base)
            if ext.lower() not in extension_list:
                continue

            yield item_path, base, base_no_ext, ext


def iter_dirs(path):
    """
    Iterates through directory items found in a given directory.
    Yields path and basename per item.

    :param str path: Path to look into.
    :return: 2 element tuple of full directory-path and base name.
    :rtype: tuple
    """
    for item in os.listdir(path):
        item_path = os.path.join(path, item)
        if os.path.isdir(item_path):
            yield item_path, item


def iter_subdirs(path):
    """
    Iterates through files in any subdirectories at given path.

    Yields path, file name, base name and extension per file.

    :param str path: Path to look into.
    :return: 4 element tuple of full directory-path, file name with extension,
        without extension and extension.
    :rtype: tuple
    """
    for dirpath, _dirnames, filenames in os.walk(path):
        for base in filenames:
            item_path = os.path.join(dirpath, base)
            base_no_ext, ext = os.path.splitext(base)
            yield item_path, base, base_no_ext, ext


def get_original_case(path):
    """
    Loops through a paths items, gets each orininal cased name from os.listdir.

    Although windows is indifferent about the casing of file paths
    for instance perforce is picky about it. E.g. if you query p4 fstat for:

        'C:/techart/dev/Python/lib/common/crypy/file.py'

    It will tell you that there is no such file. Where 'python' is the first
    folder in this row thats mapped to p4. Anything before doesn't even matter.

    :param basepath path: Input path of any case.
    :return: Properly cased path.
    :rtype: str
    """
    if not os.path.exists(path):
        raise RuntimeError('Cannot check inexistent path!\n "%s"' % path)
    if not os.path.isabs(path):
        raise RuntimeError(
            'Can only get original case from absolute path!path!\n "%s"' % path)
    if isinstance(path, bytes):
        path = path.decode('utf8')

    # lower and split everything
    parts = os.path.normcase(path).split(os.path.sep)
    # start with drive letter
    new_path = parts[0].upper() + os.path.sep
    # look up each item in their directory
    for part in parts[1:]:
        items_here = os.listdir(new_path)
        items_lower = [i.lower() for i in items_here]

        srt_part = os.path.splitext(part)[0]
        # try to make sense of windows 95 8 char shrtnm~1
        if len(srt_part) == 8 and '~' in srt_part and part not in items_lower:
            short, index = srt_part.split('~', 1)
            short_len = len(short)
            index = int(index) - 1
            matches = []
            for item in items_here:
                item_short = os.path.splitext(item)[0].replace(' ', '').lower()[:short_len]
                if item_short == short and item_short not in items_lower:
                    matches.append(item)
            if len(matches) > 1:
                # sorted after creation date
                matches.sort(key=lambda x: os.path.getctime(os.path.join(new_path, x)))
            new_path = os.path.join(new_path, matches[index])
            continue

        for item in os.listdir(new_path):
            if item.lower() == part:
                new_path = os.path.join(new_path, item)
                break
        else:
            raise RuntimeError(
                'Could not resolve part "%s" in given path!\n "%s"' % (part, path))
    return new_path


def get_free_space(path):
    """
    Returns available space in bytes at a given path.

    sauce: Stefan Lundstrom https://stackoverflow.com/a/1728106/469322

    :rtype: long
    """
    # result would be 0 for inexistent paths or files!
    if not os.path.exists(path) or os.path.isfile(path):
        path = find_existing_dir(path)

    free_bytes = ctypes.c_ulonglong(0)
    ctypes.windll.kernel32.GetDiskFreeSpaceExW(
        ctypes.c_wchar_p(path), None, None, ctypes.pointer(free_bytes))
    return free_bytes.value


if __name__ == '__main__':
    import crypy.test.test_file
    import unittest
    unittest.main(crypy.test.test_file, verbosity=2)
