"""
Common functionality for calling the resource compiler.

Module is protected, but public functionality is exposed in the package's __init__

Copyright 2001-2016 Crytek GmbH / Crytek Group. All rights reserved.
"""
import os.path
import subprocess

import crypy.paths

RC_EXECUTABLE = 'rc.exe'


def run_rc_async(args=None, shell=True):
    """
    Run the RC asynchronously with the specified arguments.

    :param list args: String arguments to pass to the RC.
    :param bool shell: To executed through the shell and suppress cmd window popup.
    :return: The running instance of the RC.
    :rtype: subprocess.Popen
    """
    rc_path = get_executable()

    # there are issues with backslashes instroduced. putting it all into a single
    # strings fixes these
    cmd = ' '.join([rc_path] + args)
    # Must PIPE stdin, stdout, AND stderr. Only doing stdout causes
    # "WindowsError: [Error 6] The handle is invalid" exception
    # when running from an EXE without a visible output.
    return subprocess.Popen(cmd, stdin=subprocess.PIPE, stdout=subprocess.PIPE,
                            stderr=subprocess.PIPE, shell=shell)


def run_rc(args=None, shell=True):
    """
    Run the RC with the specified arguments.

    :param list args: String arguments to pass to the RC.
    :param bool shell: To executed through the shell and suppress cmd window popup.
    :return: The standard output of the resource compiler.
    :rtype: str
    """
    process = run_rc_async(args, shell)
    output = str(process.communicate()[0])
    process.kill()
    return output


def get_executable():
    """
    Retreive Resource Compiler executable path. Raise NoRCExecutableError is missing.

    :return: Path to rc executable file.
    :rtype: str
    """
    try:
        RC_PATH = crypy.paths.get_build_tools('rc', RC_EXECUTABLE)
    except crypy.paths.NoRegistryBuildPathError:
        raise NoRCExecutableError('Cannot find %s because a build could not be found!' % RC_EXECUTABLE)

    if not os.path.isfile(RC_PATH):
        raise NoRCExecutableError('Cannot find %s at "%s"' % (RC_EXECUTABLE, RC_PATH))

    return RC_PATH


class NoRCExecutableError(Exception):
    pass
