"""
Implements a module stub so people can work with "sandbox" Python packages
as it is supposed at least within their code.
Direct subpackage importing and importing from is broken at the time!

This is how things should be written::

    import sandbox.general
    level_name = sandbox.general.get_current_level_name()


Currently "general" cannot be imported on top of "sandbox" this way.
This module offers the workaround::

    import sandbox_fix
    sandbox = sandbox_fix.import_sandbox()
    level_name = sandbox.general.get_current_level_name()


Copyright 2001-2020 Crytek GmbH / Crytek Group. All rights reserved.
"""
import sys
import types


_sandbox_module_wrapper = None
_debug = False


class _SandboxModuleStub(types.ModuleType):
    _path__ = []  # mark as package

    def __init__(self, x):
        self._names = {}

        _global_obj = globals().get('object')
        try:
            _builtin_obj = __builtins__.object
        except AttributeError as error:
            if isinstance(__builtins__, dict):
                _builtin_obj = __builtins__['object']
            else:
                raise error

        if _global_obj is not _builtin_obj:
            _debug_print('Fixing buildin "object" ...')
            globals()['object'] = _builtin_obj

    def _fetch_from_sys_modules(self, name):
        sandbox_name = 'sandbox.' + name
        _debug_print('  trying to get %s from sys.modules ...' % sandbox_name)
        mod = sys.modules.get(sandbox_name)
        if mod is not None:
            _debug_print('  Found!: %s' % mod)
            self._names[name] = mod
            return mod

    def __getattr__(self, name):
        if not name.startswith('__'):
            _debug_print('  trying to get name: %s' % name)
            try:
                return self._names[name]

            except KeyError:
                module = self._fetch_from_sys_modules(name)
                if module is None:
                    cmd = 'import sandbox.' + name
                    _debug_print('  trying to import: "%s"' % cmd)
                    try:
                        exec(cmd, globals())
                    except ImportError:
                        raise ImportError('Unable to get sandbox sub-package: "%s"' % name)

                    module = self._fetch_from_sys_modules(name)
                    if module is None:
                        raise ImportError('Unable to get sandbox sub-package: "%s"' % name)

                return module

        else:
            _debug_print('name requested: %s' % name)
        return

    def __repr__(self):
        return ('<SandboxModuleStub %i modules stored>\n'
                '  %s' % (len(self._names), '\n  '.join(self._names.keys())))


def import_sandbox(*args):
    global _sandbox_module_wrapper
    if _sandbox_module_wrapper is None:
        _sandbox_module_wrapper = _SandboxModuleStub('sandbox_stub')
    return _sandbox_module_wrapper


def _debug_print(msg):
    if _debug:
        for line in msg.split('\n'):
            print(line)


if __name__ == '__main__':
    if _debug:
        sandbox = import_sandbox()
        _debug_print('sandbox: %s' % sandbox)
        _debug_print('sandbox.general: %s' % sandbox.general)
        level_name = sandbox.general.get_current_level_name()
        _debug_print('level_name: "%s"' % level_name)
        _debug_print('sandbox: %s' % sandbox)
