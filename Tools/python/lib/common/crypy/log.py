"""
Simple on-demand logging.

Has about the same interface as a Logger from builtin logging module.
A little less setup: No extra basicConfig, getLogger, setLevel.
And actually the reason this was actually done for:
    There is NOTHING run on import!
We have all our loggers at hand, can do global log level changes.

Here is how it works:
So from crypy you get the log module:
    `from crypy import log`

Now when you call a function from log like log.info() it looks up where
it's called from, fetches the calling module, looks for any renaming of the log
module and monkeypatches the module with a proper logging Logger with the actual
calling module name on it. Any further calls to log will then be on the logger
and not on crypy.log anymore. Voila!

Always use it with direct module import!
examples:
DO:
    from crypy import log
    log.info('Muppets!')
DO:
    import crypy.log as _log
    _log.error('this should never happen!')

DON'T:
    import crypy.log
    crypy.log.debug("maybe I'm the fool!")

Copyright 2001-2020 Crytek GmbH / Crytek Group. All rights reserved.
"""
import os
import sys

# global crypy logger list
_cry_loggers = {}
_cry_log_level = None

LOG_LEVEL_CRITICAL = 50
LOG_LEVEL_ERROR = 40
LOG_LEVEL_WARNING = 30
LOG_LEVEL_INFO = 20
LOG_LEVEL_DEBUG = 10

DEFAULT_LOG_FORMAT = '%(levelname)s: [%(name)s] %(message)s'
LOG_CONFIG_NAME = 'log.level'
_module_log_attribute_name = "_log_level"


def debug(msg, *args, **kwargs):
    log = _get_calling_logger()
    log.debug(msg, *args, **kwargs)


def info(msg, *args, **kwargs):
    log = _get_calling_logger()
    log.info(msg, *args, **kwargs)


def warn(msg, *args, **kwargs):
    log = _get_calling_logger()
    log.warn(msg, *args, **kwargs)


def warning(msg, *args, **kwargs):
    log = _get_calling_logger()
    log.warning(msg, *args, **kwargs)


def error(msg, *args, **kwargs):
    log = _get_calling_logger()
    log.error(msg, *args, **kwargs)


def exception(msg, *args, **kwargs):
    log = _get_calling_logger()
    log.exception(msg, *args, **kwargs)


def fatal(msg, *args, **kwargs):
    log = _get_calling_logger()
    log.fatal(msg, *args, **kwargs)


def critical(msg, *args, **kwargs):
    log = _get_calling_logger()
    log.critical(msg, *args, **kwargs)


def setLevel(level):
    log = _get_calling_logger()
    log.setLevel(level)


def _get_calling_logger():
    """
    Should never be called from outside because we're relying on the 3rd frame
    in sys._getframe! This wouldn't be what we want from anywhere else.

    :rtype: logging.Logger
    """
    import imp
    import inspect

    obj = sys._getframe(2)

    caller_module = inspect.getmodule(obj)
    if hasattr(sys, 'frozen') and caller_module is None:
        code = obj.f_code
        filebase = os.path.splitext(code.co_filename)[0]
        filebase = filebase.replace('\\', '.')
        if filebase in sys.modules:
            caller_module = sys.modules.get(filebase)
        else:
            print('ERROR: Not found in sys.modules: %s' % filebase)

    # This generally works, just breaks in interactive sessions.
    # No reason to break balls about it and raise an exeption.
    caller_name = 'log' if caller_module is None else caller_module.__name__

    if caller_name == '__main__' and hasattr(caller_module, '__file__'):
        file_name = caller_module.__file__
        caller_name = os.path.splitext(os.path.split(file_name)[1])[0]

    if caller_name in _cry_loggers:
        return _cry_loggers[caller_name]

    caller_log_name = None
    caller_members = inspect.getmembers(caller_module, predicate=inspect.ismodule)
    # find out how the module is named in caller
    clash_found = False
    for mod_name, module in caller_members:
        if module == sys.modules[__name__]:
            # to not patch the log module in the root module
            # find out if this exists
            try:
                imp.find_module(mod_name, module.__path__)
                caller_log_name = None
                clash_found = True
            except Exception:
                caller_log_name = mod_name
                break

    if not caller_log_name:
        if clash_found:
            raise Exception('crypy.log:ERROR "%s" Clash Found! '
                            'Cannot patch existing module with logger' % (caller_name))

    caller_log = _get_logger(caller_name)
    if caller_log_name:
        setattr(caller_module, caller_log_name, caller_log)
        if hasattr(caller_module, _module_log_attribute_name):
            caller_log.setLevel(getattr(caller_module, _module_log_attribute_name))
    return caller_log


def _get_logger(caller_name, level=None):
    """
    Gets you a logger and lists it with the crypy.log._cry_loggers dict.
    Use this if you don't want to deal with the automatic log bending and
    need access to the actual crypy.log functions.

    :rtype: logging.Logger
    """
    if level is None:
        level = _get_cry_log_level()

    global _cry_loggers
    if caller_name in _cry_loggers:
        caller_log = _cry_loggers[caller_name]
    else:
        import logging
        caller_log = logging.getLogger(caller_name)
        caller_log.setLevel(level)
        _cry_loggers[caller_name] = caller_log
    return caller_log


def _set_log_level(old_level, new_level):
    """
    callback function attached to global config log level value
    """
    global _cry_log_level
    _cry_log_level = new_level

    for log in _cry_loggers.itervalues():
        log.setLevel(new_level)


def _get_cry_log_level():
    """handle initialization just as first logging happens"""
    global _cry_log_level
    if _cry_log_level is None:
        import logging

        class SortedStreamHandler(logging.StreamHandler):
            def emit(self, record):
                if record.levelno >= LOG_LEVEL_ERROR:
                    self.stream = sys.stderr
                else:
                    self.stream = sys.stdout

                super(SortedStreamHandler, self).emit(record)

        # Install our custom stream handler
        default_stream_handler = SortedStreamHandler()
        default_stream_handler.setFormatter(
            logging.Formatter(DEFAULT_LOG_FORMAT, None))
        logging.root.handlers = [default_stream_handler]

        # Aquiring this path should be done with crypy.paths!
        # We do it here without to be independent from other imports!
        path = os.path.dirname(__file__)
        log_cfg_path = os.path.abspath(
            os.path.join(path, '..', '..', '..', '..', LOG_CONFIG_NAME))

        if os.path.isfile(log_cfg_path):
            with open(log_cfg_path) as file_obj:
                try:
                    _cry_log_level = int(file_obj.readline())
                except ValueError:
                    raise ValueError(
                        'Bad value in optional log config file!\n  %s\n  '
                        'Use only integer or delete the file!' % log_cfg_path)
        else:
            _cry_log_level = logging.INFO

    return _cry_log_level


if __name__ == '__main__':
    import unittest
    import test.test__log
    unittest.main(test.test__log, verbosity=2)
