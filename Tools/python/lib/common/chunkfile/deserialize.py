"""
WIP - Module to extract data from the binary chunk files. For debugging, testing, ...
all kinds of purposes.

Copyright 2001-2018 Crytek GmbH / Crytek Group. All rights reserved.
"""
import os
import json
from collections import OrderedDict

from crypy import log

from chunkfile import chunks
import chunkfile
from chunkfile.chunk import VersionError


class TYPE(object):
    Timing = 'Timing'
    SourceInfo = 'SourceInfo'
    BoneNameList = 'BoneNameList'
    MotionParameters = 'MotionParameters'
    Controller = 'Controller'
    _controllers = '_controllers'
    bones = 'bones'


def to_dict(path):
    """
    Opens a chunk data file such as CFG, CAF ... and loops through the found
    elements to extract data.

    :param path basestrin: Path to the chunkfile.
    :return: Dictionary with extracted data.
    :rtype: dict
    """
    chunkobj = chunkfile.load_chunk_file(path)
    data_dict = {'file_path': path}
    for entry in chunkobj.chunk_entries:
        name = chunks.chunk_typecode_to_name_map[entry.chunk.typecode]
        if name in single_entries:
            _get_single_entry_data(name, entry, data_dict)
        else:
            func = type_func_map.get(name)
            if func is None:
                print('Unhandled chunk "%s" ...' % name)
                continue
            func(entry, data_dict)

    if TYPE._controllers in data_dict and TYPE.BoneNameList in data_dict:
        if len(data_dict[TYPE._controllers]) == len(data_dict[TYPE.BoneNameList]):
            data_dict[TYPE.bones] = OrderedDict()
            for i, ctrl_data in enumerate(data_dict[TYPE._controllers].values()):
                bone_name = data_dict[TYPE.BoneNameList][i][1]
                data_dict[TYPE.bones][bone_name] = ctrl_data
        del data_dict[TYPE._controllers]
    return data_dict


def to_json(path, json_path=None):
    """
    Writes a compact Json file out of a Crytek chunk file.

    :param path basestrin: Path to the chunkfile.
    :param json_path basesting: Optional target json-file-path. If None: It will be put
        next to the original file with the ending .json.
    :return: Target file path.
    :rtype: str
    """
    return _write_json(path, json_path, (',', ':'))


def to_json_indented(path, json_path=None):
    """
    Writes a human readable Json file out of a Crytek chunk file.

    :param path basestrin: Path to the chunkfile.
    :param json_path basesting: Optional target json-file-path. If None: It will be put
        next to the original file with the ending .json.
    :return: Target file path.
    :rtype: str
    """
    return _write_json(path, json_path, 2)


def _write_json(path, json_path, compact=True):
    if compact:
        separators, indent = (',', ':'), None
    else:
        separators, indent = None, 2

    if json_path is None:
        base, _ = os.path.splitext(path)
        json_path = base + '.json'

    data = to_dict(path)

    with open(json_path, 'w') as fobj:
        json.dump(data, fobj, indent=indent, separators=separators, sort_keys=True)
    return json_path


def _get_single_entry_data(name, entry, data_dict):
    if name in data_dict:
        raise RuntimeError('%s already collected for this file?!?' % name)
    try:
        data_dict[name] = entry.chunk.get_data()
    except VersionError:
        log.debug('skipping "%s" chunk because of a VersionError' % name)
    except AttributeError:
        log.debug('unhandled chunkname: %s' % name)


def _get_controller_data(entry, data_dict):
    """
    There can be data for the same controller id on different chunks.
    Here we try to gather the data into a dictionary with the controller id as key.
    """
    ctrl_id = entry.chunk.read_controller_id()
    if ctrl_id is None:
        log.debug('unable to get controller_id from chunk %s' % entry.chunk)
    else:
        data_dict.setdefault(TYPE._controllers, OrderedDict())
        ctrl_dict = data_dict[TYPE._controllers].setdefault(ctrl_id, {})
        key_data = entry.chunk.get_keys_data()
        if key_data:
            ctrl_dict.update(key_data)
        else:
            ctrl_dict.update(entry.chunk.get_data())


single_entries = set([
    'Timing', 'SourceInfo', 'BoneNameList', 'MotionParameters', 'ExportFlags',
    'SceneProps'])


type_func_map = {
    TYPE.Controller: _get_controller_data}


if __name__ == '__main__':
    import chunkfile.test.test_deserialize
    import unittest
    unittest.main(chunkfile.test.test_deserialize, verbosity=2)
