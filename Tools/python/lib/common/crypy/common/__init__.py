"""
Package to hold coding helpers like commonly used base classes, decorators etc.

Copyright 2001-2016 Crytek GmbH / Crytek Group. All rights reserved.
"""
import time
from crypy.common.singleton import Singleton
from crypy.common.decorators import deprecated
from crypy.common.rolling_list import RollingList
from crypy.common.system_mutex import NamedMutex


__all__ = ["Singleton", "deprecated", "RollingList", "NamedMutex", "stop_watch"]


class stop_watch:
    """
    stop_watch has to be used as "with" statement to measure performance ::

        with stop_watch("The action description"):
            "lengthy operation"

    will output
    >>> The action description: 13.625 seconds

    """
    def __init__(self, text='time taken', if_at_least=None):
        self.text = text
        self.start = None
        self.end = None
        self.dur = None
        self.if_at_least = if_at_least

    def __enter__(self):
        self.start = time.time()
        return self

    def __exit__(self, _type, _value, _traceback):
        self.end = time.time()
        self.dur = self.end - self.start
        # TODO: log to logger of executing parent module?
        if self.if_at_least is None or self.dur > self.if_at_least:
            if self.dur % 1.0:
                dur = ('%.5f' % self.dur).rstrip('0')
            else:
                dur = '%i' % self.dur
            print("%s: %s seconds" % (self.text, dur))


def get_method_kwargs_with_defaults(method):
    """
    Analyzes passed method, and returns its keyword arguments
    with default values as OrderedDict.

    :param func method: method to analyze
    :rtype: OrderedDict
    """
    from collections import OrderedDict

    keyword_arguments_with_defaults = OrderedDict()
    try:
        args_start = method.__code__.co_argcount - len(method.__defaults__)
        args_end = len(method.__defaults__) + args_start
        keyword_arguments = method.__code__.co_varnames[args_start:args_end]
        for i, arg_name in enumerate(keyword_arguments):
            keyword_arguments_with_defaults[arg_name] = method.__defaults__[i]
    except Exception:
        pass

    return keyword_arguments_with_defaults


def initialize_invoker():
    """
    Call to initialize the invoker object used by the invoke_in_main_thread function.
    .. note:: This must be called from the main thread.
    """

    import threading
    if not isinstance(threading.current_thread(), threading._MainThread):
        raise RuntimeError("initialize_invoker must be called from main thread")

    from CrySide import QtCore

    if not QtCore.QCoreApplication.instance():
        raise RuntimeError("No QCoreApplication instance exists")

    # Initialize invoker
    if not invoke_in_main_thread.invoker:
        class Invoker(QtCore.QObject):
            def event(self, event):
                event.result = event.fn(*event.args, **event.kwargs)
                return True

        invoke_in_main_thread.invoker = Invoker()


def invoke_in_main_thread(fn, *args, **kwargs):
    """
    Queues a function to be called on the main thread. Returns immediately.
    If this is called from the main thread, it will simply call the function.
    .. warning:: initialize_invoker() must first be called from the main thread,
        before calling invoke_in_main_thread from another thread.
    .. warning:: A QApplication must be running before calling this function.

    :param fn: Function to invoke.
    """
    import threading

    if isinstance(threading.current_thread(), threading._MainThread):
        fn(*args, **kwargs)
        return

    if not invoke_in_main_thread.invoker:
        raise RuntimeError('Invoker has not been initialized. initialize_invoker()'
                           'must first be called from the main thread')

    from CrySide import QtCore

    if not QtCore.QCoreApplication.instance():
        raise RuntimeError("No QCoreApplication instance exists")

    # Initialize invoke event type
    if not invoke_in_main_thread.invoke_event_t:
        class InvokeEvent(QtCore.QEvent):
            EVENT_TYPE = QtCore.QEvent.Type(QtCore.QEvent.registerEventType())

            def __init__(self, fn, *args, **kwargs):
                QtCore.QEvent.__init__(self, InvokeEvent.EVENT_TYPE)
                self.fn = fn
                self.args = args
                self.kwargs = kwargs
                self.result = None

        invoke_in_main_thread.invoke_event_t = InvokeEvent

    # Create an evoke event, and send it to the invoker.
    event = invoke_in_main_thread.invoke_event_t(fn, *args, **kwargs)
    QtCore.QCoreApplication.postEvent(invoke_in_main_thread.invoker, event)


invoke_in_main_thread.invoker = None
invoke_in_main_thread.invoke_event_t = None


if __name__ == '__main__':
    import unittest
    from crypy.test import test_common
    unittest.main(test_common, verbosity=2)
