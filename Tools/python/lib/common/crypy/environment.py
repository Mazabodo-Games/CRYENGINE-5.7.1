"""
Copyright 2001-2018 Crytek GmbH / Crytek Group. All rights reserved.
"""
import os
import sys
import ctypes
import crypy.paths


STANDALONE_NAME = 'standalone'
CRY_PYTHON_EXECUTABLE_VAR = 'IS_CRY_PYTHON_EXECUTABLE'


def is_release():
    """
    To check if we are in a "dev" environment.

    :rtype: bool
    """
    return not os.path.isfile(crypy.paths.get_tools('is.dev'))


def host_name():
    """
    The host_name is the name of the application hosting this python environment.

    .. note:: host_name needs to be set to the name of the tool window when running
        standalone, which is first known in the run_standalone function call,
        so it's then monkeypatched from there.

    :return: The Name of host. In max or maya, it will be the same as host_type().
        In standalone, it will be the name of the tool window that was run.
    .. note:: If not overridden, returns a blank string,
        so users can check it with 'if not environment.host_name():'
    :rtype: str
    """
    # Defined via overrides or by monkey patching (in standalone).
    # To make it work for standalone settings we're checking the python executable.
    if is_standalone():
        init_standalone()
        return STANDALONE_NAME.title()
    else:
        raise RuntimeError(
            'crypy.environment.host_name() not set!\n'
            'Make sure it is overridden via inherit or '
            'patched with init_standalone()!'
        )


def host_type():
    """
    .. note:: This function is overridden in DCC,
        and for consistency with host_name, monkey-patched in standalone.

    :return: The Type of host, currently there are 4: '3dsmax', 'maya',
        'standalone' and 'sandbox'.
    :rtype: str
    """
    # Defined via overrides or by monkey patching (in standalone).
    # To make it work for standalone settings we're checking the python executable.
    if is_standalone():
        init_standalone()
        return STANDALONE_NAME
    else:
        raise RuntimeError(
            'crypy.environment.host_type() not set!\n'
            'Make sure it is overridden via inherit '
            'or patched with init_standalone()!'
        )


def python_interpreter():
    """
    Returns path to standalone python interpreter, because in embedded
    environments default sys.executable points to main application.

    :rtype: str
    """
    return os.path.join(crypy.paths.get_python_root(), 'python.exe')


def using_tool_manager():
    """
    For environments that have an embedded ToolManager (like Sandbox)
    to be overridden there.

    :rtype: bool
    """
    return True


def is_admin():
    """
    Returns True/False according to if the current process has admin rights
    http://stackoverflow.com/a/1026626/469322

    :rtype: bool
    """
    return ctypes.windll.shell32.IsUserAnAdmin() != 0


def init_standalone():
    """
    To be done on any standalone python app
    if it wants to use the crypy settings and ui properly.
    """

    def standalone_host_type():
        return STANDALONE_NAME

    global host_type
    host_type = standalone_host_type

    def standalone_host_name():
        return STANDALONE_NAME.title()

    global host_name
    host_name = standalone_host_name


def is_standalone():
    """
    Our known checks for a standalone environment.

    Now including pyinstaller-built aka 'frozen' ones.

    :rtype: bool
    """
    py_exe_dir = os.path.dirname(sys.executable)
    if py_exe_dir == crypy.paths.get_python_root():
        return True
    elif CRY_PYTHON_EXECUTABLE_VAR in os.environ:
        return True
    elif hasattr(sys, 'frozen'):
        return True
    elif os.path.isfile(os.path.join(py_exe_dir, 'lib', 'site-packages', 'crypython.pth')):
        return True
    else:
        return False
