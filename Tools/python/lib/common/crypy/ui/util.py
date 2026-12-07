"""
Copyright 2001-2016 Crytek GmbH / Crytek Group. All rights reserved.
"""
import os
import sys
import json
import traceback

import crypy.paths
from crypy import log
from CrySide import QtCore, QtGui, QtWidgets
from crypy.util.five import STRING_TYPES


def url_to_path(url):
    """
    Converts a QUrl to a local filesystem path.

    :param url: The URL to convert.
    :type url: QtCore.QUrl
    :return: The converted path
    :rtype: str
    """
    return url.toString(QtCore.QUrl.RemoveScheme).strip("/")


def get_current_screen_center():
    """
    Calculates the center of the current (where the mouse pointer is) screen.

    :return: The center point of the current screen.
    :rtype: QtCore.QPoint
    """
    desktop = QtWidgets.QApplication.instance().desktop()
    geo = desktop.screenGeometry(desktop.screenNumber(QtGui.QCursor.pos()))
    return QtCore.QPoint(geo.x() + (geo.width() / 2), geo.y() + (geo.height() / 2))


def center_window(window):
    """
    Moves the window to the center of the current (where the mouse pointer is) screen.

    :param window: Window to move.
    """
    screen_center = get_current_screen_center()
    window.move(screen_center.x() - (window.width() / 2), screen_center.y() - (window.height() / 2))


class LayoutEncoder(json.JSONEncoder):
    """
    JSON encoder that allows serialization of QByteArray objects,
    required for saving window layouts.
    """
    def default(self, obj):
        if isinstance(obj, QtCore.QByteArray):
            return {
                '__type__': 'QByteArray',
                'data': obj.data()
            }
        else:
            return super(LayoutEncoder, self).default(obj)


class LayoutDecoder(json.JSONDecoder):
    """
    JSON decoder that allows deserialization of QByteArray objects,
    required for loading window layouts.
    """
    def __init__(self, **kwargs):
            super(LayoutDecoder, self).__init__(object_hook=self._dict_to_object, **kwargs)

    @staticmethod
    def _dict_to_object(d):
        ob_type = d.get('__type__')
        if ob_type and ob_type == 'QByteArray':
            return QtCore.QByteArray(str(d['data']))
        else:
            return d


def encode_layout(layout):
    """
    :param dict layout: Dict to be encoded to json
    :return: Encoded json string
    :rtype: str
    """
    return json.dumps(layout, sort_keys=True, indent=4, ensure_ascii=True, cls=LayoutEncoder)


def decode_layout(layout):
    """
    :param str layout: Encoded json string
    :return: Decoded dict
    :rtype: dict
    """
    return json.loads(layout, cls=LayoutDecoder)


def edit_ui_file(ui_filepath):
    """
    Finds and calls the QtDesigner tool with the given ui-filepath.

    :param str ui_filepath: Path to the .ui-Designer-file to open.
    """
    designer_path = crypy.paths.get_python_root('Lib', 'site-packages', 'PySide', 'designer.exe')
    # subprocess didn't detach the designer process correctly
    return_value, process_id = start_process_detached(designer_path, [ui_filepath])
    return return_value, process_id


def start_process_detached(path, args=None, working_dir=None):
    """
    Uses QProcess to start an independent process.

    :param str path: Path to the executable to call.
    :param list args: Arguments as a list of strings.
    :return: Tuple of the QProcess return value and the process id
    :rtype: tuple
    """
    if args is None:
        args = []
    elif isinstance(args, STRING_TYPES):
        args = [args]

    process = QtCore.QProcess()
    return_value, process_id = process.startDetached(path, args, working_dir)
    return return_value, process_id


def get_ui_filereader_subclasses():
    """
    From all the currently available modules this finds the classes derrived from
    crypy.ui.uifilereader.UIFileReaderMixin

    :rtype: list
    """
    import inspect
    import crypy.ui.uifilereader
    import crypy.ui.multitoolwindow
    import crypy.ui.about_dialog

    crywindow_classes = (crypy.ui.ToolWindow, crypy.ui.multitoolwindow.SubWindow,
                         crypy.ui.dialog.Dialog, crypy.ui.about_dialog.AboutToolDialog,
                         crypy.ui.uifilereader.UIFileReaderMixin)

    classes = []
    for modname in sys.modules.keys():
        modobj = sys.modules.get(modname)
        if modobj is None:
            continue
        try:
            for _name, member in inspect.getmembers(modobj, inspect.isclass):
                if issubclass(member, crypy.ui.uifilereader.UIFileReaderMixin):
                    if member in crywindow_classes:
                        continue
                    classes.append(member)
        except Exception:
            pass
    return classes


def get_qt_root_classes(class_list):
    """
    From a list of subclassed QWidgets this returns the first root class types it finds.

    :param list class_list: A list of QWidget subclasses to find the root from.
    :return: List of QWidget root classes.
    :rtype: list
    """
    import inspect
    _qwidget_types = [mb for nm, mb in inspect.getmembers(QtWidgets)
                      if nm.startswith('Q')]
    qt_root_classes = {}
    for widget_class in class_list:
        root_class = _get_qt_root_class(widget_class, _qwidget_types)
        qt_root_classes[widget_class.__name__] = root_class
    return qt_root_classes


def _get_qt_root_class(widget_class, qwidget_type_list):
    check_types = [widget_class]
    _cycles, _max_cycles = 0, 100
    _next_types = []
    while _cycles < _max_cycles:
        for this_type in check_types:
            for base in this_type.__bases__:
                if base in qwidget_type_list:
                    return base
                _next_types.append(base)
        check_types = _next_types
        _next_types = []
        _cycles += 1
    raise RuntimeError('Could not get qt_root_class from "%s"' % widget_class)


def get_cryui_classes():
    """
    Browses the widgets subfolder for QtWidgets subclasses.

    :return: Dictionaries containing widgets and dialogs in sub dicts:
        Class, Dialogname: Class key value pairs.
    :rtype: tuple[dict, dict]
    """
    import inspect
    import importlib
    import crypy.ui.widgets
    import crypy.path_iter

    classes = {'widgets': {},
               'dialogs': {}}

    for item in crypy.path_iter.ext(os.path.dirname(crypy.ui.widgets.__file__), 'py'):
        if item.base.startswith('_'):
            continue
        module_name = crypy.ui.widgets.__name__ + '.' + item.base
        try:
            module = importlib.import_module(module_name)
        except ImportError:
            log.debug('Could not import widget module "%s"! Skipping.' % item.base)
            continue

        for name, widget_cls in inspect.getmembers(module, inspect.isclass):
            if name.startswith('_'):
                continue
            if not issubclass(widget_cls, QtWidgets.QWidget):
                continue
            # process only widgets that are defined here
            if widget_cls.__module__ != module_name:
                continue

            if issubclass(widget_cls, QtWidgets.QDialog):
                classes['dialogs'][name] = widget_cls
            else:
                classes['widgets'][name] = widget_cls

    return classes


def compile_ui_file(ui_file, python_file):
    from crysideuic import compileUi
    with open(python_file, 'w') as fobj:
        try:
            compileUi(ui_file, fobj)
        except Exception as error:
            log.error(traceback.format_exc().strip())
            error_parts = str(error).split()
            if 'line' in error_parts:
                nr = error_parts[error_parts.index('line') + 1].strip(',')
                raise SyntaxError(
                    'Error compiling module "%s" with crysideuic\n'
                    '  File "%s", line %s,\n  %s' % (ui_file, ui_file, nr, error))
            raise SyntaxError('Error compiling module "%s" with crysideuic\n'
                              '  File "%s"\n  %s' % (ui_file, ui_file, error))


if __name__ == '__main__':
    classes = get_cryui_classes()
    x = get_qt_root_classes([classes['widgets']['SnippetField']])
    print('test: %s' % x)
