"""
Module to hook up Exception call mechanism in python.
So we can get notified when error occurs in our module.

Copyright 2001-2016 Crytek GmbH / Crytek Group. All rights reserved.
"""
import re
import sys
import inspect
from crypy.util import five


__exc_backup = None
__callbacks = {}


def connect(func, pattern):
    """
    Register function to be called on exceptions in matching modules.

    :param func: Callback function to call on pattern match.
    :param pattern: Regular expression string to match module names.
    """
    global __exc_backup, __callbacks
    if not __exc_backup:
        __exc_backup = sys.excepthook
        sys.excepthook = __process_error
    if pattern not in __callbacks:
        __callbacks[pattern] = set()
    if func not in __callbacks[pattern]:
        __callbacks[pattern].add(func)


def disconnect(func, pattern=None):
    """
    Unregister function from callback mechanism.

    :param func: Function to unregister.
    :param pattern: If omitted, all occurrences of function are unregistered.
        If patter is provided, unregisters only for this pattern.
    """
    global __callbacks
    if not pattern:
        for pattern, funcs in five.iteritems(__callbacks):
            if func in funcs:
                funcs.remove(func)
    else:
        if pattern in __callbacks and func in __callbacks[pattern]:
            __callbacks[pattern].remove(func)


def __process_error(typ, value, traceback):
    global __exc_backup, __callbacks
    modules = []

    for x in inspect.stack()[1:]:
        mod = inspect.getmodule(x[0]).__name__
        if mod not in modules:
            modules.append(mod)

    for pattern, funcs in five.iteritems(__callbacks):
        for mod in modules:
            if re.match(pattern, mod):
                for func in funcs:
                    func(typ, value, traceback)
                break

    __exc_backup(typ, value, traceback)
