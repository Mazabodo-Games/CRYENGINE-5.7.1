"""
Copyright 2001-2016 Crytek GmbH / Crytek Group. All rights reserved.
"""
import os
import _rc_common
from _rc_common import get_executable, NoRCExecutableError, RC_EXECUTABLE


def run_rc_async(args=None, shell=True):
    """
    Run the RC asynchronously with the specified arguments.

    :param list args: String arguments to pass to the RC.
    :param bool shell: To executed through the shell and suppress cmd window popup.
    :return: The running instance of the RC.
    :rtype: subprocess.Popen
    """
    return _rc_common.run_rc_async(args, shell)


def run_rc(args=None, shell=True):
    """
    Run the RC with the specified arguments

    :param list args: String arguments to pass to the RC.
    :param bool shell: To executed through the shell and suppress cmd window popup.
    :return: The standard output of the resource compiler.
    :rtype: str
    """
    return _rc_common.run_rc(args, shell)


if __name__ == '__main__':
    rc_path = get_executable()
    print('rc_path: %s' % rc_path)
