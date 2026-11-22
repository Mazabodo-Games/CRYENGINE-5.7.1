"""
Package to allow us handle different versions of PySide without modifying the code.

Copyright 2001-2020 Crytek GmbH / Crytek Group. All rights reserved.
"""
import os

PYSIDE = 'pyside'
PYSIDE2 = 'pyside2'
QT_API = PYSIDE2

PLUGIN_PATH = ''
__version__ = 42


def _import_right_version(version, _):
    pyside = __import__(version)
    # pylint: disable=global-statement
    global PLUGIN_PATH
    global __version__

    PLUGIN_PATH = pyside.__path__
    __version__ = pyside.__version__

    # Make sure plugins in according pyside dir are available.
    from CrySide import QtWidgets

    lib_paths = [os.path.normcase(p) for p in QtWidgets.QApplication.libraryPaths()]
    for plugins_dir in [os.path.join(p, 'plugins') for p in PLUGIN_PATH]:
        if os.path.normcase(plugins_dir) not in lib_paths:
            print('Adding plugins_dir: %s' % plugins_dir)
            QtWidgets.QApplication.addLibraryPath(plugins_dir)


def _check_vcredist_error(_main_version, error):
    """If this fails on PySide1 might be the user is missing vs redistributables."""

    dll_error_str = 'DLL load failed'

    if _main_version[0].lower() == PYSIDE2:
        return True
    if hasattr(error, 'message') and not error.message.startswith(dll_error_str):
        return True
    if dll_error_str not in str(error):
        return True

    print('_check_vcredist_error: %s' % str(error))

    winsys_path = os.path.join(os.environ['SYSTEMROOT'], 'system32')
    dll_names = ['MSVC%s110.dll' % c for c in 'PR']

    if all(os.path.isfile(os.path.join(winsys_path, dll)) for dll in dll_names):
        return True

    update_name = 'Visual C++ Redistributable for Visual Studio 2012 Update 4'
    msg = (
        'Seems you\'re missing the DLLs: "%s"\nYou can get these with the:\n"%s"\n\n'
        'Can you try to download and install it, try again \n'
        'and tell us if it worked? Please? Thanks! :)' % (', '.join(dll_names), update_name)
    )

    from crypy.util import msgbox

    if msgbox.canceled(msg, 'Error running Qt for Python: DLLs Missing!'):
        return True

    import webbrowser

    webbrowser.open_new_tab('https://www.microsoft.com/en-au/download/confirmation.aspx?id=30679')
    return False


def _main():
    _main_version = ('PySide', ['QtCore', 'QtGui'])
    _backup_version = ('PySide2', ['QtCore', 'QtGui', 'QtWidgets'])

    if 'QT_API' in os.environ and os.environ['QT_API'] == PYSIDE2:
        _main_version, _backup_version = _backup_version, _main_version

    # pylint: disable=global-statement
    global QT_API
    QT_API = _main_version[0].lower()

    try:
        _import_right_version(*_main_version)
    except ImportError as error:
        if _check_vcredist_error(_main_version, error):
            QT_API = _backup_version[0].lower()
            _import_right_version(*_backup_version)


_main()
