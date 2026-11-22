"""
Copyright 2001-2016 Crytek GmbH / Crytek Group. All rights reserved.
"""
import os

import crypy.settings
import crypy.ui.util
from crypy import log
from crypy.util.five import STRING_TYPES
from CrySide import QtCore, QtWidgets


class ToolWindowManagerSettings(crypy.settings.SettingsClass):
    restore_layout = True

    previous_layout = ''
    previous_layout_ = crypy.settings.StringSetting(
        save_if_default=True, scope=crypy.settings.EScope.HostName
    )
    # Dictionary of module and class names of tools that were previously open.
    open_tools = {}
    open_tools_ = crypy.settings.DictSetting(
        save_if_default=True, scope=crypy.settings.EScope.HostName
    )
    # Dictionary of where key is module and class name and
    # value is tool geometry so we can cache it easily
    tools_geometry_cache = {}
    tools_geometry_cache_ = crypy.settings.DictSetting(
        save_if_default=True, scope=crypy.settings.EScope.HostName
    )


class _ToolManagerSingletonType(type(QtCore.QObject)):
    """
    QObject has its own metaclass, so using normal Singleton threw errors.
    This metaclass derives from Shiboken.ObjectType,
    but it is unknown how to import this type, so using type(QObject) instead.
    """

    # Disable 'Method should have "self" as first argument'
    # Disable 'Access to member before its definition'
    # Disable 'Attribute defined outside __init__'
    # pylint: disable=E0213, E0203, W0201

    def __call__(cls, *args, **kwargs):
        if not cls._instance:
            cls._instance = super(_ToolManagerSingletonType, cls).__call__(*args, **kwargs)
        return cls._instance


class ToolManager(QtCore.QObject):
    """
    The ToolManager handles loading resources, and managing tools.
    In the DCC, it takes care of making sure instantiated tool windows are
    properly parented under the main application window.

    .. note:: The ToolManager is tightly coupled with the ToolWindow base classes. It should not
        be interacted with directly from outside of the ToolWindow base classes.
    """

    # Deriving form Singleton doesn't work here because of metaclass conflicts,
    # so need to implement and use own metaclass.
    __metaclass__ = _ToolManagerSingletonType
    _instance = None

    def __init__(self):
        # Load resources, and set icons path.
        this_dir = os.path.dirname(os.path.realpath(__file__))
        resource_dir = os.path.join(this_dir, 'resources')

        # Load all .rcc files in the crypy/ui/resource folder.
        for resource_file in os.listdir(resource_dir):
            if resource_file.endswith('.rcc'):
                QtCore.QResource.registerResource(os.path.join(resource_dir, resource_file))

        QtCore.QDir.setSearchPaths('icons', [':/icons'])
        QtCore.QDir.setSearchPaths('svg', [':/svg'])

        QtCore.QObject.__init__(self, None)

        if self.docking_enabled:
            self.c_tool_manager = self._initialize_ctoolmanager()
        else:
            self.c_tool_manager = None

        self._tools = {}
        self._standalone_tool_class = None
        self._instantiating_tools = 0
        self._restoring_layout = 0
        self._closing = False

    def _initialize_ctoolmanager(self):
        from .native import CToolManager

        return CToolManager(None, self._get_config())

    def _get_config(self):
        return {
            'wrappersAreChildren': False,
            'areaTabIcons': True,
            'borderlessWindow': QtCore.__version_info__[0] >= 5,
            'windowType': QtCore.Qt.WindowType.Window,
            'supportSimpleTools': True,
        }

    def eventFilter(self, obj, event):
        if event.type() == QtCore.QEvent.Close and obj.testAttribute(QtCore.Qt.WA_DeleteOnClose):
            if not self._tool_is_ready_to_close(obj):
                event.ignore()
                return False

            del self._tools[obj.__class__]
            if not self._standalone_tool_class == obj.__class__ and not self._closing:
                geometry = self.c_tool_manager.GetWrapperGeometryForTool(obj)
                ToolWindowManagerSettings.tools_geometry_cache[obj.__class__.__name__] = geometry

        if event.type() == QtCore.QEvent.Close and self._standalone_tool_class == obj.__class__:
            self._closing = True
            self.save_window_layout()

            for tool_window in self._tools.values():
                self.close_tool(tool_window)
        return False

    def run_tool(self, tool_cls, *args, **kwargs):
        # If we have no c_tool_manager, then we don't keep track of instances ourselves.
        if not self.c_tool_manager:
            tool_instance = self._instantiate_tool(tool_cls, *args, **kwargs)
            # c_tool_manager usually handles the stylesheets, but if it's not being used,
            # then apply directly to the tool window.
            from crypy.ui import stylemanager

            tool_instance.setStyleSheet(stylemanager.StyleManager().active_style.stylesheet)
            return tool_instance

        tool_instance = self._tools.get(tool_cls)

        # Temp hack, because the C++ object can get deleted.
        if tool_instance:
            try:
                tool_instance.objectName()
            except RuntimeError:
                tool_instance = None

        if not tool_instance:
            tool_instance = self._instantiate_tool(tool_cls, *args, **kwargs)

            tool_instance.installEventFilter(self)
            self._tools[tool_cls] = tool_instance

        if self.c_tool_manager and not self._restoring_layout:
            self.c_tool_manager.BringToFront(tool_instance)
            tool_instance.on_bring_to_front(*args, **kwargs)
            if tool_instance.__class__.__name__ in ToolWindowManagerSettings.tools_geometry_cache:
                self.c_tool_manager.SetWrapperGemetryForTool(
                    tool_instance,
                    ToolWindowManagerSettings.tools_geometry_cache[
                        tool_instance.__class__.__name__
                    ],
                )

        return tool_instance

    def run_standalone(self, tool_cls, *args, **kwargs):
        _splash_screen = tool_cls.get_splash_screen()
        splash_screen = None

        if _splash_screen:
            if isinstance(_splash_screen, QtWidgets.QSplashScreen):
                splash_screen = _splash_screen
            elif isinstance(_splash_screen, STRING_TYPES) and os.path.isfile(_splash_screen):
                splash_screen = QtWidgets.QSplashScreen(_splash_screen)
            if splash_screen:
                splash_screen.show()

        if isinstance(tool_cls.tool_name, property):
            raise RuntimeError('%s tool_name must be @classproperty!' % tool_cls)

        import crypy.environment

        crypy.environment.STANDALONE_NAME = tool_cls.tool_name

        self._standalone_tool_class = tool_cls

        QtWidgets.QApplication.instance().setWindowIcon(tool_cls.get_tool_window_icon())

        QtWidgets.QApplication.instance().lastWindowClosed.connect(self._process_last_window)

        self._restoring_layout += 1
        tool_instance = self.run_tool(tool_cls, *args, **kwargs)
        self.restore_window_layout()
        self._restoring_layout -= 1
        self.c_tool_manager.BringToFront(tool_instance)

        if splash_screen:
            splash_screen.finish(tool_instance.window())

        if os.name is 'nt':  # Windows
            import ctypes

            app_id = 'crytek.tools.%s.%s' % (
                tool_instance.tool_name.lower().replace(' ', ''),
                tool_instance.get_version_string(),
            )
            ctypes.windll.shell32.SetCurrentProcessExplicitAppUserModelID(app_id)

        # After adding restore_window_layout(), there seems to be a crash in the
        # application event loop. Somehow, calling processEvents() before exec_()
        # fixes it. Not sure how, but it does.
        QtWidgets.QApplication.instance().processEvents()

        return QtWidgets.QApplication.instance().exec_()

    def _process_last_window(self):
        QtWidgets.QApplication.instance().quit()

    def close_tool(self, tool):
        # prevent the tool from closing if wanted
        if not self._tool_is_ready_to_close(tool):
            return

        self.c_tool_manager.UnregisterDockableWidget(tool)
        # for some reason lastWindowClosed is not triggered when you close a tool
        # via code. So: Make QApplication quit if standalone and no tools left
        if not self._tools and self._standalone_tool_class is not None:
            QtWidgets.QApplication.instance().quit()

    def set_style_sheet(self, style_sheet):
        if self.c_tool_manager:
            self.c_tool_manager.SetMasterToolWindowManagerStyle(style_sheet)

    @property
    def instantiating_tool(self):
        return self._instantiating_tools > 0

    @property
    def docking_enabled(self):
        return True

    def save_window_layout(self):
        if self.c_tool_manager:
            # Save Open Window Types
            ToolWindowManagerSettings.open_tools.clear()
            for tool_cls in self._tools:
                if tool_cls.__module__ and tool_cls.__module__ != '__main__':
                    ToolWindowManagerSettings.open_tools[tool_cls.__module__] = tool_cls.__name__

            # Save Layout
            layout = self.c_tool_manager.GetWindowLayout()
            ToolWindowManagerSettings.previous_layout = crypy.ui.util.encode_layout(layout)

            ToolWindowManagerSettings.save()

    def restore_window_layout(self, force=False):
        """
        :param bool force: If True, window layout will be loaded, regardless
             of the value of the ToolWindowManagerSettings.restore_layout setting.
        """
        if self.c_tool_manager:
            self._restoring_layout += 1

            if ToolWindowManagerSettings.restore_layout or force:
                import importlib
                from crypy.ui import basetoolwindow

                # Open previously open windows
                for module_name, class_name in ToolWindowManagerSettings.open_tools.items():
                    try:
                        module = importlib.import_module(module_name)
                        class_ = getattr(module, class_name)
                    except ImportError as error:
                        log.error(error)
                        continue
                    except AttributeError as error:
                        log.error(error)
                        continue

                    if issubclass(class_, basetoolwindow.BaseToolWindow):
                        try:
                            self.run_tool(class_)
                        # As this should work for ANY tool broad exception is expected!
                        # pylint: disable=broad-except
                        except Exception as error:
                            import traceback

                            log.error('\n' + traceback.format_exc() + '\n')
                            log.error(
                                'Error restoring tool class %s!\n Class: %s\n '
                                'Error: %s' % (class_.__name__, class_, error)
                            )

                # Restore layout
                layout_data = ToolWindowManagerSettings.previous_layout
                if layout_data:
                    self.c_tool_manager.SetWindowLayout(crypy.ui.util.decode_layout(layout_data))

            self._restoring_layout -= 1

    def _instantiate_tool(self, tool_cls, *args, **kwargs):
        self._instantiating_tools += 1
        new_tool = tool_cls(*args, **kwargs)
        if self.c_tool_manager:
            self.c_tool_manager.RegisterTool(new_tool)
        self._instantiating_tools -= 1
        return new_tool

    def _tool_is_ready_to_close(self, tool_object):
        try:
            ready_to_close = getattr(tool_object, '_ready_to_close')
            return ready_to_close()
        except AttributeError:
            return True
