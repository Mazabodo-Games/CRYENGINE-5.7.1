"""
Copyright 2001-2019 Crytek GmbH / Crytek Group. All rights reserved.
"""
import os
import sys
import traceback

from crypy import log
from crypy import pytek
from crypy.util import five


# object names to skip browsing members of imported ui module for main UI class
_IGNORE_OBJECTS = ('__doc__', '__builtins__', '__file__', '__package__',
                   '__name__', 'QtGui', 'QtWidgets', 'QtCore')


class UIFileReaderMixin(object):
    """
    This is a mixin class, that adds functionality for automatically
    loading .ui files that are located alongside the deriving class
    and named "modulename.classname.ui"

    .. note:: The UI file must be based on the same type as is passed into
        load_ui_module.

    The classes crypy.ui.ToolWindow and crypy.ui.multitoolwindow.SubWindow
    use this mixin to automatically load their UI files.
    """

    def __init__(self):
        super(UIFileReaderMixin, self).__init__()
        self._ui_module_name = None

    @property
    def ui_filename(self):
        """
        :return: Default name of the ui file without extension.
            Formatted "modulename.classname"
        :rtype: str
        """
        return self.build_ui_filename()

    @property
    def ui_filepath(self):
        """
        :return: The default path of the tools ui file. (using the ui_filename property)
        :rtype: str
        """
        return self.get_ui_filepath()

    @property
    def ui_module_name(self):
        """
        :return: The name of the resulting module. Formatted "modulename-classname_ui"
        :rtype: str
        """
        if self._ui_module_name is None:
            base_name = pytek.get_module_basename(self.__class__)
            class_name = self.__class__.__name__
            self._ui_module_name = base_name + '-' + class_name + "_ui"
        return self._ui_module_name

    def write_ui_module(self):
        """
        Writes a python module and UI setup class from the .ui file.
        :return: True if .ui parse and .py write were successful.
        :rtype: bool
        """
        try:
            pytek.get_module_basename(self.__class__)
        except AttributeError:
            # Probably not in a module associated with a python file.
            return False

        ui_file = self.get_ui_filepath()
        # we don't even need to go further if there is no ui file
        if not os.path.isfile(ui_file):
            return False

        python_file = self.ui_module_name + '.py'
        python_file = os.path.join(os.path.dirname(os.path.realpath(
            sys.modules[self.__class__.__module__].__file__)), python_file)

        mtime = os.path.getmtime
        if not os.path.isfile(python_file) or mtime(ui_file) > mtime(python_file):
            import crypy.ui.util
            try:
                crypy.ui.util.compile_ui_file(ui_file, python_file)
            except IOError as error:
                if not os.access(python_file, os.W_OK):
                    log.warn('Unable to write compiled UI-file! '
                             'File is read-only!\n  %s' % python_file)
                else:
                    log.error(traceback.format_exc().strip())
                    raise error

            return True
        else:
            return False

    def load_ui_module(self, onto_widget):
        """
        Dynamically loads the UI module, applies the UI to the specified widget.

        :param onto_widget: The Widget to setup the UI on.
        :type onto_widget: QWidget
        :return: The UI object that was created. Contains references to all
            created widgets. Returns None if no UI.
        module was found.
        """
        try:
            pytek.get_module_basename(self.__class__)
            module_dir = os.path.dirname(
                sys.modules[self.__class__.__module__].__file__)

        except AttributeError as error:
            # Probably not in a module associated with a python file...
            log.debug('Error loading ui module. Probably not in a module '
                      'associated with a python file...\n%s' % error)
            # So create an empty object for it
            return type('UI', (object,), {})()

        ui_obj, file_path = None, None
        try:
            ui_module, file_path = _import_module(self.ui_module_name, module_dir)

            for name, obj in five.iteritems(ui_module.__dict__):
                if name in _IGNORE_OBJECTS:
                    continue
                # making sure it's the local ui-object and not something foreign
                if isinstance(obj, type) and obj.__module__ == ui_module.__name__:
                    inst = obj()
                    inst.setupUi(onto_widget)
                    ui_obj = inst
                    break

            if self.ui_module_name in sys.modules:
                del sys.modules[self.ui_module_name]

        except ImportError as error:
            if file_path and os.path.isfile(file_path):
                log.error(traceback.format_exc().strip())
            else:
                log.debug('Error loading ui module...\n%s' % error)
            # In case of error create empty object for .ui
            ui_obj = type('UI', (object,), {})()

        return ui_obj

    @classmethod
    def build_ui_filename(cls):
        """
        :return: Default name of ui file without extension.
            Formatted "modulename.classname"
        :rtype: str
        """
        base = pytek.get_module_basename(cls)
        return base + '.' + cls.__name__

    @classmethod
    def get_ui_filepath(cls):
        """
        :return: The default path of the tools ui file.
            (using the build_ui_filename classmethod)
        :rtype: str
        """
        try:
            ui_file = os.path.join(
                os.path.dirname(os.path.realpath(sys.modules[cls.__module__].__file__)),
                cls.build_ui_filename() + '.ui')
            return ui_file
        except AttributeError:
            return ''


if five.PY3:
    import importlib

    def _import_module(name, module_dir=None):
        specs = importlib.util.find_spec(name)
        if specs is None:
            # trying again with package name
            if module_dir is not None:
                pack_name = os.path.basename(module_dir)
                specs = importlib.util.find_spec(name, pack_name)

            if specs is not None:
                ui_module = importlib.util.module_from_spec(specs)

        if specs is None and module_dir is not None:
            # trying straight import
            pack_name = os.path.basename(module_dir)
            module_pack = pack_name + '.' + name
            ui_module = importlib.import_module(module_pack)

        return ui_module, ui_module.__file__

else:
    import imp

    def _import_module(name, module_dir=None):
        if module_dir:
            file_obj, file_path, desc = imp.find_module(name, [module_dir])
        else:
            file_obj, file_path, desc = imp.find_module(name)

        ui_module = imp.load_module(name, file_obj, file_path, desc)
        file_obj.close()
        return ui_module, file_path
