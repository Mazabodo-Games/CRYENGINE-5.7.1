"""
Copyright 2001-2016 Crytek GmbH / Crytek Group. All rights reserved.
"""
import os
import sys
import inherit

def host_name():
    return 'Sandbox'


def host_type():
    return 'sandbox'


def using_tool_manager():
    return False


def python_interpreter():
    """
    Returns path to standalone python interpreter, because in embedded environments default sys.executable points to main application

    :rtype: str
    """
    sandbox_python = os.path.join(os.path.dirname(sys.executable), 'sandboxpython.exe')

    if os.path.exists(sandbox_python):
        return sandbox_python
    else:
        return inherit.base.python_interpreter()
