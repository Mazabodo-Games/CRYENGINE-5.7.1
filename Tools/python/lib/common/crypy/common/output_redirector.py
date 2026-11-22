"""
This module allows to hook into stdout and stderr outputs and
use the output in other modules.

    Example::

        from crypy.common import output_redirector

        class Output(QtWidgets.QTextEdit):
            def __init__(self, parent=None):
                super(Output, self).__init__(parent)
                output_redirector.register_out(self.write)

            def write(self, msg):
                self.setText(msg)

            def closeEvent(self, e):
                output_redirector.unregister_out(self.write)

Copyright 2001-2016 Crytek GmbH / Crytek Group. All rights reserved.
"""
import sys
import logging


__std_out = None
__std_err = None


def register_out(callback):
    """
    Register callback method to hook up to stdout output

    :param func callback: method or function taking :class:`str` as parameter
    """
    global __std_out
    if __std_out is None:
        __std_out = _OutputProxy(sys.stdout)
    # make sure our proxy is set
    sys.stdout = __std_out
    __std_out.register(callback)


def register_err(callback):
    """
    Register callback method to hook up to stderr output

    :param func callback: method or function taking :class:`str` as parameter
    """
    global __std_err
    if __std_err is None:
        __std_err = _OutputProxy(sys.stderr)

        # fix for logger stderr already setup before the exchange
        log = logging.getLogger()
        if isinstance(log, logging.RootLogger):
            for handler in log.handlers:
                if (isinstance(handler, logging.StreamHandler) and
                        handler.stream == __std_err.output):
                    handler.stream = sys.stderr
    # make sure our proxy is set
    sys.stderr = __std_err
    __std_err.register(callback)


def unregister_out(callback):
    """
    Unregisters stdout callback method

    :param func callback: previously registered method with :func:`register_out`
    """
    if not __std_out:
        return
    __std_out.unregister(callback)


def unregister_err(callback):
    """
    Unregisters stderr callback method

    :param func callback: previously registered method with :func:`register_err`
    """
    if not __std_err:
        return
    __std_err.unregister(callback)


class OutputSkimmer:
    """
    Context to collect messages written to stdout.

    As via `print` for instance.

    Example ::

        with OutputSkimmer() as oskr:
            do_x_that_prints_something()
        output = oskr.get_output()
    """
    def __init__(self):
        self._msg = ''

    def __enter__(self):
        register_out(self.write)
        return self

    def __exit__(self, _type, _value, _traceback):
        unregister_out(self.write)

    def write(self, msg):
        self._msg += msg

    def get_output(self):
        return self._msg


class _OutputProxy(object):

    def __init__(self, original):
        self.output = original
        self._callbacks = []

    def register(self, callback):
        if callback not in self._callbacks:
            self._callbacks.append(callback)

    def unregister(self, callback):
        if callback in self._callbacks:
            self._callbacks.remove(callback)

    def write(self, text):
        self.output.write(text)
        for callback in self._callbacks:
            callback(text)

    def flush(self):
        try:
            self.output.flush()
        except Exception:
            pass

    def isatty(self):
        return True

    def __getattr__(self, item):
        return getattr(self.output, item)


if __name__ == '__main__':
    import unittest
    from crypy.test import test_common
    unittest.main(test_common, verbosity=2)
