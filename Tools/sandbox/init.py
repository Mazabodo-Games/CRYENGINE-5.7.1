"""
Lookup and start crysandbox python tools.

Copyright 2001-2020 Crytek GmbH / Crytek Group. All rights reserved.
"""
import os
import sys
import traceback
import SandboxBridge


def _add_to_sys_path(path):
    if path not in sys.path:
        print('Added path: ' + path)
        sys.path.insert(0, path)


def _main():
    # Modify sys.path so it contains all our custom package folders.
    sandbox_tools_path = os.path.abspath(os.path.dirname(__file__))
    print('sandbox_tools_path: ' + sandbox_tools_path)
    tools_path = os.path.abspath(os.path.join(sandbox_tools_path, '..'))

    _add_to_sys_path(os.path.join(tools_path, 'python', 'lib', 'common'))

    import packages_loader

    packages_loader.add_py_packages()

    import inherit

    _add_to_sys_path(os.path.join(sandbox_tools_path, 'lib\\common'))
    _add_to_sys_path(os.path.join(sandbox_tools_path, 'tools'))
    inherit.register_path(os.path.join(sandbox_tools_path, 'lib\\override\\common'))
    print('Registered override path : ' + os.path.join(sandbox_tools_path, 'lib\\override\\common'))

    # Add the startup_path, let it register its stuff and remove startup_path again.
    startup_path = os.path.join(sandbox_tools_path, 'startup')
    _add_to_sys_path(startup_path)
    try:
        import crysandbox_startup

        crysandbox_startup.register_menus()
    # This is supposed to catch broad. We print a traceback right after.
    # pylint: disable=broad-except
    except Exception:
        # traceback.print_exc()
        print(traceback.format_exc().strip())

    sys.path.remove(startup_path)


_main()
