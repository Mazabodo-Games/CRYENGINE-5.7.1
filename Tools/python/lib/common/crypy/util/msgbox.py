"""
Most simple Message boxes that work within Qt environments and outside.

Copyright 2001-2019 Crytek GmbH / Crytek Group. All rights reserved.
"""
import sys
import ctypes

from crypy import log
from ctypes import pythonapi, c_void_p, py_object

pythonapi.PyCObject_AsVoidPtr.restype = c_void_p
pythonapi.PyCObject_AsVoidPtr.argtypes = [py_object]
DEFAULT_INFO_TITLE = 'Information'
DEFAULT_ERROR_TITLE = 'Error!'
CAN_USE_QT = True


def info(msg, title=None, parent=None):
    """
    Simple information popup with OK button.

    :param str msg: A message to display in the dialog.
    :param str title: A title for the popup window.
    :param object parant: A parent window object to attach the popup to.
        (Only Qt so far)
    """
    if title is None:
        title = DEFAULT_INFO_TITLE

    use_qt, parent = _check_qt(parent)
    if use_qt:
        _q_info(msg, title, parent)
    else:
        _c_info(msg, title, parent)


def error(msg, title=None, parent=None):
    """
    Simple error popup with OK button.

    :param str msg: A message to display in the dialog.
    :param str title: A title for the popup window.
    :param object parant: A parent window object to attach the popup to.
        (Only Qt so far)
    """
    if title is None:
        title = DEFAULT_ERROR_TITLE

    use_qt, parent = _check_qt(parent)
    if use_qt:
        _q_critical(msg, title, parent)
    else:
        _c_critical(msg, title, parent)


def canceled(msg, title=None, parent=None):
    """
    Shows an Error popup with OK and Cancel buttons.::

        from crypy.util import msgbox
        if msgbox.canceled('There was a problem. Want to proceed?'):
            return

    :param str msg: A message to display in the dialog.
    :param str title: A title for the popup window.
    :param object parant: A parent window object to attach the popup to.
        (Only Qt so far)
    :return: True if the dialog was canceled.
    :rtype: bool
    """
    if title is None:
        title = DEFAULT_ERROR_TITLE

    use_qt, parent = _check_qt(parent)
    if use_qt:
        return _q_canceled(msg, title, parent)
    else:
        return _c_canceled(msg, title, parent)


def accepted(msg, title=None, parent=None):
    """
    Shows an Info popup with OK and Cancel buttons.::

        from crypy.util import msgbox
        if msgbox.accepted("We're about to do this now! OK?"):
            do_something()
            ...

    :param str msg: A message to display in the dialog.
    :param str title: A title for the popup window.
    :param object parant: A parent window object to attach the popup to.
        (Only Qt so far)
    :return: True if the dialog was accepted.
    :rtype: bool
    """
    if title is None:
        title = DEFAULT_INFO_TITLE

    use_qt, parent = _check_qt(parent)
    if use_qt:
        return _q_accepted(msg, title, parent)
    else:
        return _c_accepted(msg, title, parent)


def _ctypes_msgbox(title, msg, parent=None, mode=0x0):
    """
    Standard Windows ctypes MessageBox.

    The mode codes can be found at:
    https://docs.microsoft.com/en-us/windows/desktop/api/winuser/nf-winuser-messagebox
    """
    if parent is None:
        parent = 0
    elif not isinstance(parent, int):
        try:
            parent = pythonapi.PyCObject_AsVoidPtr(parent.winId())
        except AttributeError:
            parent = 0

    from ctypes import wintypes as w
    user32 = ctypes.WinDLL('user32')
    MessageBox = user32.MessageBoxW
    MessageBox.argtypes = w.HWND, w.LPCWSTR, w.LPCWSTR, w.UINT
    MessageBox.restype = ctypes.c_int

    return MessageBox(parent, msg, title, mode)


def _c_info(msg, title, parent=None):
    _ctypes_msgbox(title, msg, parent, 0x40)


def _c_critical(msg, title, parent=None):
    _ctypes_msgbox(title, msg, parent, 0x10)


def _c_canceled(msg, title, parent=None):
    result = _ctypes_msgbox(title, msg, parent, mode=0x1 | 0x10)
    return result == 0x2


def _c_accepted(msg, title, parent=None):
    result = _ctypes_msgbox(title, msg, parent, mode=0x1 | 0x40)
    return result == 0x1


def _q_info(msg, title, parent=None):
    from CrySide import QtWidgets
    parent = _q_get_parent(parent)

    QtWidgets.QMessageBox.information(
        parent, title, msg)


def _q_critical(msg, title, parent=None):
    from CrySide import QtWidgets
    parent = _q_get_parent(parent)

    QtWidgets.QMessageBox.critical(
        parent, title, msg)


def _q_canceled(msg, title, parent=None):
    from CrySide import QtWidgets
    parent = _q_get_parent(parent)

    result = QtWidgets.QMessageBox.critical(
        parent, title, msg, QtWidgets.QMessageBox.Ok | QtWidgets.QMessageBox.Cancel)
    return result == QtWidgets.QMessageBox.Cancel


def _q_accepted(msg, title, parent=None):
    from CrySide import QtWidgets
    parent = _q_get_parent(parent)

    result = QtWidgets.QMessageBox.information(
        parent, title, msg, QtWidgets.QMessageBox.Ok | QtWidgets.QMessageBox.Cancel)
    return result == QtWidgets.QMessageBox.Ok


def _check_qt(parent=None):
    qt_mods = [m for m in sys.modules.keys() if 'QtWidgets' in m]
    if qt_mods:
        try:
            log.debug('trying Qt module: %s' % qt_mods[0])
            QtWidgets = sys.modules[qt_mods[0]]
            q_instance = QtWidgets.QApplication.instance()
            if q_instance is None:
                log.debug('No QApp instance!')
                return False, parent

            widgets = q_instance.allWidgets()
            if not widgets:
                log.debug('No QWidgets')
                return False, parent

            focus_widgets = [w for w in widgets if w.hasFocus()]
            if not focus_widgets:
                log.debug('No focussed QWidgets! Getting ptr of first widget ...')
                hWnd = pythonapi.PyCObject_AsVoidPtr(widgets[-1].winId())
                return False, hWnd
            elif CAN_USE_QT:
                visible = [w for w in focus_widgets if w.isVisible()]
                if visible:
                    log.debug('Found focussed visible QWidget! ...')
                    return True, visible[0]
                else:
                    log.debug('Found focussed QWidget! ...')
                    return True, focus_widgets[-1]
            else:
                if parent is None:
                    hWnd = pythonapi.PyCObject_AsVoidPtr(q_instance.winId())
                else:
                    hWnd = pythonapi.PyCObject_AsVoidPtr(parent.winId())
                return False, hWnd

        except Exception:
            pass

    return False, parent


def _q_get_parent(parent):
    """
    Having no parent is OK for a Qt dialog but it will not have
    the native styling and might be far off from where the user is
    currently active. So this tries to pass a widget with focus or
    the currently active window.
    """
    if parent is None:
        from CrySide import QtWidgets
        widgets = QtWidgets.QApplication.instance().allWidgets()
        widgets = [w for w in widgets if w.hasFocus()]
        if widgets:
            return widgets[0]
        parent = QtWidgets.QApplication.instance().activeWindow()

    return parent


if __name__ == '__main__':
    def test_msgboxes():
        info('Well, this is some information stuff', 'Yea Infomashunz!!')
        error('Error error error! We`re all gonna die!!!', 'AAAHHH!')
        if canceled('This might blow! Do you want to proceed?', 'Eeeeeek - Attention!'):
            print('Pchew! it was canceled!')
        else:
            print('it was NOT canceled!')

        if accepted('I got this here. Ok, right?', 'Nice things coming up!'):
            print('Yay! accepted!')
        else:
            print('it was NOT accepted!')
    # test without Qt
    test_msgboxes()
    # test with Qt
    from CrySide import QtWidgets
    app = QtWidgets.QApplication([])
    test_msgboxes()
