"""
Copyright 2001-2016 Crytek GmbH / Crytek Group. All rights reserved.
"""
import os
import _rc_common
from crypy import log


SAVESETTINGS_OP = '/savesettings="%s"'
_OUTPUT_MARKER = "1>  0:00   '"


def show_user_dlg(path):
    """
    Show the user dialog for a tif file. This will also set the CryTif settings for the file.

    :param args: Path to the .tif file to show the user dialog for.
    :type args: str
    """
    if ' ' in path:
        path = '"%s"' % path
    _rc_common.run_rc([path, '/userdialog'])


def get_settings(path):
    """
    Use the RC to retreive the current settings from a CryTif.

    :param str path: Path to the .tif file.
    :return: A string containing the settings stored in the .tif file.
    :rtype: str
    """
    path = path.strip()
    if not os.path.isfile(path):
        raise IOError('Cannot find file: "%s"' % path)

    if ' ' in path:
        path = '"%s"' % path

    settings = _parse_output_for_settings(_rc_common.run_rc(['/showsettings', path]))
    return settings


def set_settings(path, settings):
    """
    Use RC to write settings to a crytif file.

    :param str path: Path to the .tif-file.
    :param str settings: The settings string to write.
    :return: Process object
    """
    path, settings = _prepare_settings(path, settings)
    return _rc_common.run_rc_async([settings, path])


def set_settings_wait(path, settings):
    """
    Use RC to write settings to a crytif. Wait for process to finish.

    :param str path: Path to the .tif-file.
    :param str settings: The settings string to write.
    :return: Success according to process return string.
    :rtype: bool
    """
    path, settings_arg = _prepare_settings(path, settings)
    output = _rc_common.run_rc([settings_arg, path])
    settings_now = _parse_output_for_settings(output)
    return settings == settings_now


def _prepare_settings(path, settings):
    path = path.strip()
    if not os.path.isfile(path):
        raise IOError('Cannot find file: "%s"' % path)
    if ' ' in path:
        path = '"%s"' % path

    settings = SAVESETTINGS_OP % settings.replace(' /', '/')
    return path, settings


def _parse_output_for_settings(rc_string):
    # find beginning of wanted line from end
    idx = rc_string.rfind(_OUTPUT_MARKER)
    if idx == -1:
        log.error('Unable to get data from rc return!!')
        return

    # assemble and trim all after the line
    result = rc_string[idx + len(_OUTPUT_MARKER):]
    idx = result.find("'\r")
    result = result[:idx]

    # remove extra quotation marks
    while result.startswith('"') and result.endswith('"'):
        result = result[1:-1]

    # make useful splits in front of slashes /
    result = ' '.join(['/' + s.strip() for s in result.split('/') if s])
    return result


if __name__ == '__main__':
    import unittest
    from crypy.test import test_rc_tif
    unittest.main(test_rc_tif, verbosity=2)
