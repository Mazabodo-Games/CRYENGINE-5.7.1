"""
JSON loading/dumping is super easy to write but spread in different versions
all over the place. Often with the same mistakes like trying to read unicode
without opening the file with utf8 encoding. This might happen if a json is
written with `ensure_ascii` turned off. It needs some catching and import of
codecs ... Finally this makes it all possible inline with 1 import.

Copyright 2001-2018 Crytek GmbH / Crytek Group. All rights reserved.
"""
import os
import json
import codecs
import traceback
from crypy import log


DEFAULT_INDENT = 2
COMPACT_SEPARATORS = (',', ':')

# : Deserialize a ``str`` or ``unicode`` instance containing a JSON document
# : to a Python object.
loads = json.loads


def read_dict(path, _silent=True):
    """
    Error catching, one line json file reader.

    As JSON always makes unicode string objects out of any string it doesn't
    really matter that we open the file as utf8 right away.

    :param str path: Path to a json file.
    :return: Data object of the given json file path or empty dictionary is case of errors.
    :rtype: dict
    """
    return read(path, {}, _silent)


def read(path, default=None, _silent=True):
    """
    Error catching, one line json file reader.

    As JSON always makes unicode string objects out of any string it doesn't
    really matter that we open the file as utf8 right away.

    :param str path: Path to a json file.
    :param None default: Variable object to be returned in case of an error.
    :return: Data object of the given json file path or default.
    :rtype: any
    """
    try:
        return _read(path)
    except (WindowsError, IOError, ValueError):
        if not _silent:
            log.error(traceback.format_exc().strip())
        return default


def _read(path):
    """Uses json.load on a file object opened with utf-8 encoding."""
    with codecs.open(path, encoding='utf-8-sig') as file_obj:
        return json.load(file_obj)


def write(path, data, indent=DEFAULT_INDENT, sort_keys=True):
    """
    Writes a human readable JSON file from a given data object.

    Actually converts to indented JSON first, then tries to write to disk.

    :param str path: Path of the target json file.
    :param dict data: Data object to write as JSON.
    :param int indent: Optional. Number of spaces to indent the JSON code.
        Default is 2.
    """
    content = json.dumps(data, ensure_ascii=True, indent=indent,
                         sort_keys=sort_keys)
    safe_write(path, content)


def write_compact(path, data, sort_keys=True):
    """
    Writes a most compact JSON file from a given data object.

    The result will probably be not so nicely readable right away.
    Actually converts to compact JSON first, then tries to write to disk.

    :param str path: Path of the target json file.
    :param dict data: Data object to write as JSON.
    """
    content = json.dumps(data, ensure_ascii=True, separators=COMPACT_SEPARATORS,
                         sort_keys=sort_keys)
    safe_write(path, content)


def safe_write(path, content):
    """
    Writes content with utf8 fallback to disk.

    Tries to write with simple open 'w' first and falls back to
    codecs.open with utf-8 encoding if the former fails.

    :param str path: Path of the target file.
    :content str content: String content to write.
    """
    if not os.path.isfile(path):
        dirname = os.path.dirname(path)
        if dirname and not os.path.isdir(dirname):
            os.makedirs(dirname)

    try:
        if str(content) == content:
            with open(path, 'w') as file_obj:
                file_obj.write(content)
        else:
            _write_utf8(path, content)
    except UnicodeEncodeError:
        _write_utf8(path, content)


def _write_utf8(path, content):
    with codecs.open(path, 'w', encoding='utf-8-sig') as file_obj:
        file_obj.write(content)


if __name__ == '__main__':
    import unittest
    import test.test_jayson
    unittest.main(test.test_jayson, verbosity=2)
