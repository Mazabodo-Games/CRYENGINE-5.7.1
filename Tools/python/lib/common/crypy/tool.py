"""
Because it's used over different areas here is now the common "Tool" foundation.

Copyright 2001-2020 Crytek GmbH / Crytek Group. All rights reserved.
"""
import os
from crypy.util import jayson

# : name of the JSON meta data file to make define a tool.
TOOL_META_FILENAME = 'tool_meta.json'
# : Used for bending meta data from a tool to the library to be able to author
# : this data once and use it in multiple places.
META_OVERRIDE_ATTR = '_meta_override_path'


def get_meta(tool_path):
    """
    Read the available meta data from a tools path.

    :param str tool_path: Path to a tool directory.
    :rtype: dict
    """
    if not os.path.isdir(tool_path):
        return {}

    return load_meta(os.path.join(tool_path, TOOL_META_FILENAME))


def load_meta(tool_meta_path):
    """
    Load tool meta data directly from a given meta data json-file.

    :param str tool_meta_path: Path to a tool_meta.json file.
    :rtype: dict
    """
    _, data = resolve_tool_meta_path(tool_meta_path)
    return data


def resolve_tool_meta_path(tool_meta_path):
    """
    Load meta data from given path. Follow override path if needed.

    :param str tool_meta_path: Path to a tool_meta.json file.
    :rtype: tuple[str, dict]
    """
    base = os.path.basename(tool_meta_path)
    if base != TOOL_META_FILENAME:
        raise RuntimeError('Cannot load from non tool-meta-file!\n  %s' % tool_meta_path)

    _data = jayson.read_dict(tool_meta_path)

    if META_OVERRIDE_ATTR in _data:
        tool_path = os.path.dirname(tool_meta_path)
        rel_path = _data[META_OVERRIDE_ATTR]
        path = os.path.abspath(os.path.join(tool_path, rel_path, TOOL_META_FILENAME))
        if not os.path.isfile(path):
            raise RuntimeError('Given Override Path does not exist!\n  %s' % path)
        _data = jayson.read_dict(path)
        if _data:
            tool_meta_path = path

    return tool_meta_path, _data


if __name__ == '__main__':
    import unittest
    import test.test_crypytool
    unittest.main(test.test_crypytool, verbosity=2)
