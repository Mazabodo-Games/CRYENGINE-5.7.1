"""
Utility for windows shortcut handling.

Copyright 2001-2020 Crytek GmbH / Crytek Group. All rights reserved.
"""
import os
import subprocess

import crypy.file
import crypy.paths


SCRIPT_TEMPLATE = (
    'set shell_obj = wscript.createobject("WScript.Shell")\n'
    'set link_obj = shell_obj.createshortcut("%s")\n'
)
SCRIPT_TARGET_PATH = 'link_obj.targetpath'
SCRIPT_WORK_DIR = 'link_obj.workingdirectory'
SCRIPT_ICON_PATH = 'link_obj.iconlocation'
SCRIPT_SAVE = 'link_obj.save'
SCRIPT_SETPATH = ' = "%s"\n'
SCRIPT_ECHO = 'wscript.echo '
COMMAND = 'cscript.exe'


def create(link_path, target_path, working_dir=None, icon_path=None):
    """
    Write a Windows shortcut lnk-file.

    :param str link_path: Location of the shortcut lnk-file.
    :param str target_path: Path of the directory of program to open.
    :param str working_dir: Working directory to open the program in.
        Will be directory of target by default.
    :param str icon_path: Path of an ico-file to set.
    Return bool if written.
    """
    script = SCRIPT_TEMPLATE % link_path
    script += SCRIPT_TARGET_PATH + SCRIPT_SETPATH % target_path

    if working_dir is None:
        working_dir = os.path.dirname(target_path)
    script += SCRIPT_WORK_DIR + SCRIPT_SETPATH % working_dir

    if icon_path:
        script += SCRIPT_ICON_PATH + SCRIPT_SETPATH % icon_path

    script += SCRIPT_SAVE

    dummy_script_path = _write_dummy(script)

    with crypy.file.change_test(link_path) as test_obj:
        subprocess.call([COMMAND, dummy_script_path])
        success = test_obj.changed()
    os.unlink(dummy_script_path)

    return success


def read(link_path):
    """
    Read attributes from an lnk-file.
    :param str link_path: Location of the shortcut lnk-file.
    :rtype: dict
    """
    script = SCRIPT_TEMPLATE % link_path
    script += SCRIPT_ECHO + SCRIPT_TARGET_PATH + '\n'
    script += SCRIPT_ECHO + SCRIPT_WORK_DIR + '\n'
    script += SCRIPT_ECHO + SCRIPT_ICON_PATH

    dummy_script_path = _write_dummy(script)
    output = subprocess.check_output([COMMAND, dummy_script_path])
    os.unlink(dummy_script_path)

    output_lines = output.strip().split('\n')[3:]
    data = {}
    for i, key in enumerate(('target', 'work_dir', 'icon')):
        data[key] = output_lines[i].strip()
    return data


def _write_dummy(script):
    dummy_script_path = crypy.file.get_dummy_name(
        crypy.paths.get_temp(), prefix='_shortcut_script', ext='.vbs')

    with open(dummy_script_path, 'w') as file_obj:
        file_obj.write(script)
    return dummy_script_path


if __name__ == "__main__":
    import unittest

