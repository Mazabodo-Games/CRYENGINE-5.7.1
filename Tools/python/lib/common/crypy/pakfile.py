"""
Stuff for working with CRYENGINE-pak files. Which are basically ZipFiles but
with less tight rules on lower/uppercase forward/backslash internal file naming.

Copyright 2001-2017 Crytek GmbH / Crytek Group. All rights reserved.
"""
import os
import zipfile
from fnmatch import fnmatch

import crypy.file
import crypy.paths
import crypy.util.str

from crypy import log
from crypy.util import five
from crypy.common import stop_watch


_PAK_MAP = {}
_GAME_FOLDER = None
_PAKS_SCANNED = set()
_FOLDER_PAKFILE_MAP = {}
_PAKFILE_FOLDER_MAP = {}
_PAKFILE_OBJ_MAP = {}
_OBJ_PAKFILE_MAP = {}


def list_folder(relative_path, ext=None, pakfile_name=None, game_folder=None):
    """
    Lists combined contents of a given path in game folders .pak files or existing local dirs.

    :param str relative_path: Path within a game folder structure to look up.
    :param str ext: File extension of the files to fetch.
    :param str pakfile_name: In case you already know where to look and speed is an issue.
    :param str game_folder: Optional path to game folder. Fetched from current build if None.
    :rtype: list
    """
    game_folder = _get_game_folder(game_folder)
    files_local = list_local(relative_path, ext, game_folder)
    files_pak = list_pak(relative_path, ext, pakfile_name, game_folder)
    result_list = sorted(set(files_pak).union(files_local), key=lambda x: x.lower())
    return result_list


def list_local(relative_path, ext=None, game_folder=None):
    """
    Lists contents of a given path in game folders local directory.

    :param str relative_path: Path within a game folder structure to look up.
    :param str ext: File extension of the files to fetch.
    :param str game_folder: Optional path to game folder. Fetched from current build if None.
    :rtype: list
    """
    game_folder = _get_game_folder(game_folder)
    local_path = os.path.join(game_folder, relative_path)
    file_list = []
    if os.path.isdir(local_path):
        file_list = crypy.file.get(local_path, ext=ext)
        file_list = [f.lower() for f in file_list]
    return file_list


def list_pak(relative_path, ext=None, pakfile_name=None, game_folder=None):
    """
    Lists contents of a given path in game folders .pak files.

    :param str relative_path: Path within a game folder structure to look up.
    :param str ext: File extension of the files to fetch.
    :param str pakfile_name: In case you already know where to look and speed is an issue.
    :param str game_folder: Optional path to game folder. Fetched from current build if None.
    :rtype: list
    """
    game_folder = _get_game_folder(game_folder)

    relative_path = relative_path.replace('\\', '/').lower()

    if relative_path not in _PAK_MAP:
        if pakfile_name is None:
            scan_all(game_folder)
        elif not pak_scanned(pakfile_name):
            scan_pak(pakfile_name, game_folder)

    file_list = []
    for this_pak_dir in _PAK_MAP:
        if not fnmatch(this_pak_dir, relative_path):
            continue
        for this_file in _PAK_MAP[this_pak_dir]:
            if ext is not None and not this_file.endswith(ext):
                continue
            this_rel_file = this_pak_dir + '/' + this_file
            file_list.append(this_rel_file)
    return file_list


def open_file(relative_path, pakfile_name=None, game_folder=None):
    """
    Opens file from local existing path OR pak file.

    :param str relative_path: Path within a game folder structure.
    :param str pakfile_name: Name of the pak file to use for opening.
    :param str game_folder: Optional path to game folder. Fetched from current build if None.
    :rtype: file
    """
    game_folder = _get_game_folder(game_folder)
    local_path = os.path.join(game_folder, relative_path)
    if os.path.isfile(local_path):
        fobj = open(local_path)
    else:
        if pakfile_name:
            pak = PakFile(os.path.join(game_folder, pakfile_name))
            fobj = pak.open(relative_path)
        else:
            raise RuntimeError('File unavailable locally and no pakfile name given!')
    return fobj


def open_pak_file(relative_path, pakfile_name=None, game_folder=None):
    """Open a pak file in one line, return file object."""
    pakobj = PakFile(os.path.join(game_folder, pakfile_name))
    fobj = pakobj.open(relative_path)
    return fobj


def pak_scanned(path):
    """
    Tell if the given pak file was already scanned.

    :rtype: bool
    """
    return os.path.basename(path).lower() in _PAKS_SCANNED


def scan_pak(path, game_folder=None):
    """
    Open a given pak file and amend global _PAK_MAP dictionary with its
    folder- and file-names.

    :param str path: Path to the pak file to scan.
    :param str game_folder: Optional path to game folder. Fetched from current build if None.
    """
    pak_base = os.path.basename(path).lower()

    if pak_scanned(pak_base):
        log.debug('Already scanned "%s"! Rescanning ...' % pak_base)

    if not os.path.isabs(path):
        path = os.path.join(_get_game_folder(game_folder), path)

    if not os.path.isfile(path):
        log.error('No such pak file here! %s' % path)
        return

    scanned_assets = 0
    with PakFile(path) as pak_zip:
        for filename in pak_zip.namelist():
            filename = filename.lower()
            this_dir, this_base = os.path.split(filename)
            _PAK_MAP.setdefault(this_dir, set()).add(this_base)
            _FOLDER_PAKFILE_MAP.setdefault(this_dir, set()).add(pak_base)
            _PAKFILE_FOLDER_MAP.setdefault(pak_base, set()).add(this_dir)
            _PAKFILE_OBJ_MAP.setdefault(pak_base, set()).add(filename)
            _OBJ_PAKFILE_MAP[filename] = pak_base
            scanned_assets += 1

    _PAKS_SCANNED.add(pak_base)

    log.debug(' scanned_assets: %i' % scanned_assets)
    log.debug(' pak map folders now: %i' % len(_PAK_MAP))


def iter_scan_all(game_folder=None, exclude=None):
    """
    Loop over available pak files and scan them.

    :param str game_folder: Optional path to game folder. Fetched from current build if None.
    :param list exclude: List of pak files not to scan.
    :return: Yields tuple (current nr/nr of all paks)
    :rtype: tuple(int, int)
    """
    game_folder = _get_game_folder(game_folder)
    paks = crypy.file.get(game_folder, ext='pak', fullpath=True)
    num_paks = len(paks)
    for i, pak in enumerate(paks):
        if exclude is not None:
            if os.path.basename(pak).lower() in exclude:
                continue
        if not pak_scanned(pak):
            scan_pak(pak, game_folder)

        yield i, num_paks


def scan_all(game_folder=None, exclude=None):
    """
    Scan all the available pak files.

    :param str game_folder: Optional path to game folder. Fetched from current build if None.
    :return: Number of scanned paks.
    :rtype: int
    """
    result = list(iter_scan_all(game_folder, exclude))
    return result[0][1]


def get_pak_names(game_folder=None):
    """
    From the game_folder list all the available pak file names.

    :param str game_folder: Optional path to game folder. Fetched from current build if None.
    """
    game_folder = _get_game_folder(game_folder)
    paks = crypy.file.get(game_folder, 'pak')
    return paks


def get_scanned_pak_names():
    """
    The names of the currently scanned pak files.

    :rtype: set
    """
    return _PAKS_SCANNED


def get_pak_dict(game_folder=None):
    """
    Give the whole currently scanned pak file structure in a flat dictionary form::

        {'': set(['file.one', 'file.two', ...]),
         'folder': set(['another.file', ...]),
         'folder/subfolder': set([...])}

    So in '' are the root files and each folder has the whole path as a key here!
    The files are in sets!

    :param str game_folder: Optional path to game folder. Fetched from current build if None.
    :rtype: dict
    """
    if not _PAK_MAP:
        scan_all(game_folder)
    return _PAK_MAP


def iterpak(asset_ext=None):
    """
    Iterator over all scanned paks and their folders and files.

    :param str asset_ext: Optional filter for assets with certain extension.
    :return: Yields (relative_path, file_names) tuple
    :rtype: tuple
    """
    if asset_ext is None:
        for folder, assets in five.iteritems(_PAK_MAP):
            yield folder, assets
    else:
        asset_ext = crypy.util.str.ensure_prefix(asset_ext, '.').lower()
        for folder, assets in five.iteritems(_PAK_MAP):
            these_assets = [a for a in assets if a.endswith(asset_ext)]
            if these_assets:
                yield folder, these_assets


class PakFile(zipfile.ZipFile):
    """
    Less strict ZipFile subclass to use with Crytek pak files.
    """
    def __init__(self, filepath, mode="r", compression=zipfile.ZIP_STORED, allowZip64=False):
        super(PakFile, self).__init__(filepath, mode, compression, allowZip64)

    def getinfo(self, name):
        """Return the instance of ZipInfo given 'name'."""
        info = self.NameToInfo.get(name)
        if info is None:
            lowname = name.replace('\\', '/').lower()
            for key, info in five.iteritems(self.NameToInfo):
                if key.replace('\\', '/').lower() == lowname:
                    return info

            raise KeyError(
                'There is no item named %r in the archive' % name)

        return info

    def open(self, name, mode="r", pwd=None):
        """Return file-like object for 'name'."""
        if mode not in ("r", "U", "rU"):
            raise RuntimeError('open() requires mode "r", "U", or "rU"')
        if not self.fp:
            raise RuntimeError("Attempt to read ZIP archive that was already closed")

        # Only open a new file for instances where we were not
        # given a file object in the constructor
        if self._filePassed:
            zef_file = self.fp
            should_close = False
        else:
            zef_file = open(self.filename, 'rb')
            should_close = True

        try:
            # Make sure we have an info object
            if isinstance(name, zipfile.ZipInfo):
                # 'name' is already an info object
                zinfo = name
            else:
                # Get info object for name
                zinfo = self.getinfo(name)

            zef_file.seek(zinfo.header_offset, 0)

            # Skip the file header:
            fheader = zef_file.read(zipfile.sizeFileHeader)
            if len(fheader) != zipfile.sizeFileHeader:
                raise zipfile.BadZipfile("Truncated file header")
            fheader = zipfile.struct.unpack(zipfile.structFileHeader, fheader)

            # Yes zipfile "protects" these. *shrug*.
            # pylint: disable=protected-access
            if fheader[zipfile._FH_SIGNATURE] != zipfile.stringFileHeader:
                raise zipfile.BadZipfile("Bad magic number for file header")

            fname = zef_file.read(fheader[zipfile._FH_FILENAME_LENGTH])
            if fheader[zipfile._FH_EXTRA_FIELD_LENGTH]:
                zef_file.read(fheader[zipfile._FH_EXTRA_FIELD_LENGTH])

            if fname.replace('\\', '/').lower() != zinfo.orig_filename.replace('\\', '/').lower():
                raise zipfile.BadZipfile('File name in directory "%s" and header "%s" differ.' %
                                         (zinfo.orig_filename, fname))

            # check for encrypted flag & handle password
            is_encrypted = zinfo.flag_bits & 0x1
            zdecrypter = None
            if is_encrypted:
                if not pwd:
                    pwd = self.pwd
                if not pwd:
                    raise RuntimeError("File %s is encrypted, "
                                       "password required for extraction" % name)

                zdecrypter = zipfile._ZipDecrypter(pwd)
                # The first 12 bytes in the cypher stream is an encryption header
                #  used to strengthen the algorithm. The first 11 bytes are
                #  completely random, while the 12th contains the MSB of the CRC,
                #  or the MSB of the file time depending on the header type
                #  and is used to check the correctness of the password.
                if zinfo.flag_bits & 0x8:
                    # compare against the file type from extended local headers
                    check_byte = (zinfo._raw_time >> 8) & 0xff
                else:
                    # compare against the CRC otherwise
                    check_byte = (zinfo.CRC >> 24) & 0xff

                byts = zef_file.read(12)
                headbytes = map(zdecrypter, byts[0:12])
                if ord(headbytes[11]) != check_byte:
                    raise RuntimeError("Bad password for file", name)

            return zipfile.ZipExtFile(zef_file, mode, zinfo, zdecrypter,
                                      close_fileobj=should_close)
        except Exception:
            if should_close:
                zef_file.close()
            raise


def _get_game_folder(game_folder=None):
    if game_folder is None:
        global _GAME_FOLDER
        if _GAME_FOLDER is None:
            _GAME_FOLDER = crypy.paths.get_game_folder()
        return _GAME_FOLDER
    return game_folder


def _test():
    scan_pak('_editor.pak')
    ed_ext = {}
    for _, files in iterpak():
        exts = [os.path.splitext(f)[1] for f in files]
        for ext in set(exts):
            ed_ext.setdefault(ext, 0)
            ed_ext[ext] += exts.count(ext)
    print('ed_ext: %s' % ed_ext)

    from pprint import pprint
    print('prefabs:')
    stuff = list_pak('prefabs', pakfile_name='gamedata.pak')
    pprint(stuff)

    log.setLevel(10)
    with stop_watch():
        for pak in [p for p in get_pak_names() if p.startswith('objects')]:
            print('\npak: %s' % pak)
            scan_pak(pak)

    scanned_paks = get_scanned_pak_names()
    print('scanned_paks: %s' % scanned_paks)


if __name__ == '__main__':
    _test()
