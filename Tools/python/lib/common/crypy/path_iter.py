"""
Copyright 2001-2019 Crytek GmbH / Crytek Group. All rights reserved.
"""
import os
import crypy.util.str


def items(path):
    """
    Iterate over items in a directory no matter if file of folder.

    :param str path: Directory to lookup.
    :rtype: _PathObj
    """
    item = _PathObj(path)
    if not os.path.isdir(item.root):
        return

    for this in os.listdir(path):
        item.set_name(this)
        yield item


def dirs(path):
    """
    Iterate over directory items in a directory.

    :param str path: Directory to lookup.
    :rtype: _PathObj
    """
    item = _PathObj(path)
    if not os.path.isdir(item.root):
        return

    for this in os.listdir(path):
        item.set_name(this)
        if item.isdir:
            yield item


def dir_tree(path):
    """
    Iterate over directory items in a subdirectory tree.

    :param str path: Directory to lookup.
    :rtype: _PathObj
    """
    item = _PathObj(path)
    if not os.path.isdir(item.root):
        return

    for this_dir, _, these_files in os.walk(item.root):
        dirname, basename = os.path.split(this_dir)
        item.set_dir(dirname)
        item.set_name(basename)
        item.set_files(these_files)
        yield item


def files(path):
    """
    Iterate over file items in a directory.

    :param str path: Directory to lookup.
    :rtype: _PathObj
    """
    item = _PathObj(path)
    if not os.path.isdir(item.root):
        return

    for this in os.listdir(path):
        item.set_name(this)
        if item.isfile:
            yield item


def ext(path, extension):
    """
    Iterate over file items of a given type in a directory.

    :param str path: Directory to lookup.
    :param (str, list) extension: File extension or strings of extensions.
    :rtype: _PathObj
    """
    item = _PathObj(path)
    if not os.path.isdir(item.root):
        return

    ext_list = _get_extension_list(extension)
    for this in os.listdir(item.root):
        item.set_name(this)
        if item.isfile and item.ext in ext_list:
            yield item


def tree(path):
    """
    Iterate over file items in a subdirectory tree.

    :param str path: Directory to lookup.
    :rtype: _PathObj
    """
    item = _PathObj(path)
    if not os.path.isdir(item.root):
        return

    for this_dir, _, these_files in os.walk(item.root):
        item.set_dir(this_dir)
        for this in these_files:
            item.set_name(this)
            yield item


def ext_tree(path, extension):
    """
    Iterate over file items of a given type in a subdirectory tree.

    :param str path: Directory to lookup.
    :param (str, list) extension: File extension or strings of extensions.
    :rtype: _PathObj
    """
    item = _PathObj(path)
    if not os.path.isdir(item.root):
        return

    ext_list = _get_extension_list(extension)
    for this_dir, _, these_files in os.walk(item.root):
        item.set_dir(this_dir)
        for this in these_files:
            item.set_name(this)
            if item.isfile and item.ext in ext_list:
                yield item


def file_name_tree(path, name):
    """
    Iterate over file items with a specific name in a subdirectory tree.

    :param str path: Directory to lookup.
    :param (str, list) name: File name or list of strings names.
    """
    item = _PathObj(path)
    if not os.path.isdir(item.root):
        return

    names = set(crypy.util.str.get_string_list(name))
    for this_dir, _, these_files in os.walk(item.root):
        item.set_dir(this_dir)
        for this in names.intersection(these_files):
            item.set_name(this)
            yield item


class _PathObj(object):
    """
    _PathObj helper class to be used in this path_iter module.

    Provides a range of properties for easy access to path object attributes.
    """
    def __init__(self, root_path):
        path = root_path.path if isinstance(root_path, _PathObj) else root_path
        self._dir = path
        self._initial_path = path
        self._name = ''
        self._path = None
        self._base = None
        self._ext = None
        self._files = None

    @property
    def dir(self):
        """
        The directory path to the object.
        :rtype: str
        """
        return self._dir

    def set_dir(self, path):
        """
        Sets the directory path to the object.
        """
        self._dir = path

    @property
    def name(self):
        """
        True file name with base and extension without the path.
        :rtype: str
        """
        return self._name

    def set_name(self, name):
        """
        Sets the name property of the object,
        so that path, base and ext are refreshed.
        """
        self._name = name
        self._path = None
        self._base = None
        self._ext = None

    @property
    def isfile(self):
        """
        True if the item is an existing file.
        :rtype: bool
        """
        return os.path.isfile(self.path)

    @property
    def isdir(self):
        """
        True if the item is an existing directory.
        :rtype: bool
        """
        return os.path.isdir(self.path)

    @property
    def path(self):
        """
        The full path.
        :rtype: str
        """
        if self._path is None:
            self._path = os.path.join(self._dir, self._name)
        return self._path

    @property
    def base(self):
        """
        The base name without the extension.
        :rtype: str
        """
        if self._base is None:
            self._base, self._ext = os.path.splitext(self._name)
        return self._base

    @property
    def ext(self):
        """
        The lowercase extension.
        :rtype: str
        """
        if self._ext is None:
            self._base, self._ext = os.path.splitext(self._name)
            self._ext = self._ext.lower()
        return self._ext

    @property
    def relative(self):
        """
        The relative path to the directory the iteration started from.

        Say there is a start path `C:\\Python37` a file in `C:\\Python37\\Lib`
        might have the `.relative` path: `Lib\\_pydecimal.py` while the
        `.path` is: `C:\\Python37\\Lib\\_pydecimal.py`.

        For example::

            path = 'C:\\Python37'
            for item in path_iter.tree(path):
                # when in lib
                if item.dir != path:
                    print('relative path: %s' % item.relative)
                # else item.relative == item.name

        :rtype: str
        """
        return os.path.relpath(self.path, self._initial_path)

    def join(self, *sub_items):
        """
        Build path from current + any additional names.

        :rtype: str
        """
        return os.path.join(self.path, *sub_items)

    @property
    def root(self):
        """
        For subtree iterations return the initial start path.

        :rtype: str
        """
        return self._initial_path

    @property
    def files(self):
        """
        For directory items only: Return list of files.
        """
        return self._files

    def set_files(self, file_list):
        """
        For directory items only: Set list of files.
        """
        self._files = file_list

    def __repr__(self):
        # name = self._name or os.path.basename(self._dir)
        return '<%s %s "%s" at %s>' % (
            self.__class__.__name__, ('dir', 'file')[self.isfile],
            self._name, hex(id(self)).upper())


def _get_extension_list(extensions):
    """
    Create list of lower-case dot-leading file extension strings.::

        ['.exe', '.jpg', '.cgf']

    TODO: This stuff needs to go into own module. Shouldn't be in 1 HUGE "file" mod.
    :param (str, list) extensions: Input value as string or list with strings.
    :rtype: list
    """
    return [crypy.util.str.ensure_prefix(x.lower(), '.')
            for x in crypy.util.str.get_string_list(extensions)]


if __name__ == '__main__':
    import unittest
    from crypy.test import test_path_iter
    unittest.main(test_path_iter, verbosity=2)
