"""
Copyright 2001-2020 Crytek GmbH / Crytek Group. All rights reserved.
"""
import os
import sys
import collections
from functools import partial

from CrySide import QtCore, QtWidgets

import crypy.settings
import crypy.environment
from crypy import log
from crypy.ui import basetoolwindow
from crypy.ui import util
from crypy.common.decorators import classproperty
from crypy.ui.native import CMultiToolWindowManager
# from .basetoolwindow import BaseToolWindow
from crypy.ui.uifilereader import UIFileReaderMixin

# Disable unused argument warning (throws on functions overriding widget behaviour)
# pylint: disable=W0613


class MultiToolWindowSettings(crypy.settings.SettingsClass):
    user_layout = ""
    user_layout_ = crypy.settings.StringSetting(
        save_if_default=True, scope=crypy.settings.EScope.HostType)
    active_layout = ""
    active_layout_ = crypy.settings.StringSetting(
        save_if_default=True, scope=crypy.settings.EScope.HostType)


class MultiToolWindow(basetoolwindow.BaseToolWindow):
    def __init__(self):
        """
        The MultiToolWindow serves the same purpose as the ToolWindow class,
        but implements support for handling multiple dockable windows within it.
        Useful for more complex tools that are composed of multiple,
        smaller tools, such as the python console.

        Unlike the ToolWindow, you don't set the central widget directly,
        instead, you call register_dockable_window, and pass an instance of
        a widget you would like to add::

            from crypy.ui.multitoolwindow import MultiToolWindow, SubWindow

            class ExampleMultiTool(MultiToolWindow):
                def __init__(self):
                    super(ExampleMultiTool, self).__init__()
                    self.register_sub_window(SubWindow1(self), "Sub-window 1")
                    self.register_sub_window(SubWindow2(self), "Sub-window 2")

            class SubWindow1(SubWindow):
                def __init__(self, parent):
                    super(SubWindow1, self).__init__(parent)

            class SubWindow2(SubWindow):
                def __init__(self, parent):
                    super(SubWindow2, self).__init__(parent)

        Functionality provided by the MultiToolWindow:
            - Multiple sub-windows, which are dockable to eachother.
            - Window menu for toggling dockable window visibility.
            - Dev menu allows for setting of the default window layout.
            - Window menu allows users to save a window layout to restore later,
                or restore the default layout.
            - Saves layout of all sub-windows on close, and restored when opened.
        """
        super(MultiToolWindow, self).__init__()
        self.multi_tool_window_manager = CMultiToolWindowManager(self)
        self.multi_tool_window_manager.WindowVisibilityChanged.connect(
            self.on_window_visibility_changed)

        self._dockable_windows = collections.OrderedDict()
        self.window_menu = None

        self.setMenuBar(self._menu_class(self))
        self._settings = MultiToolWindowSettings.get_subclass_settings(self.__class__)

    """
    .. docgen-meta::
        :ignore-members: on_post_init
                         event
                         setCentralWidget
                         MenuBar
    """

    def register_sub_window(self, widget, name=None):
        """
        :param widget: An instance of the widget you would like to register
            as dockable within the MultiTool.
        :type widget: QWidget
        :param name: The name of the sub-window.
        :type name: str

        Registers a given widget as a dockable window inside of the MultiTool.

        .. note:: While the SubWindow class is designed for easily creating
            custom sub-windows, any QWidget can be registeredas a sub-window.

        .. warning:: This should not be called outside of a derived
            class' __init__ function. Doing so will raise a RuntimeError.
        """
        if not self._initialized:
            self._register_window(widget, name)
        else:
            raise RuntimeError("register_sub_window should not be called outside "
                               "of the multi toolwindow's __init__ function.")

    @QtCore.Slot()
    def on_window_visibility_changed(self, widget, is_visible):
        """
        :param widget: The widget that has changed visibility.
        :type widget: CrySide.QtWidgets.QWidget
        :param is_visible: The new visibility of the widget.
        :type is_visible: Bool

        Called from C++ when a registered tool window's visibility has
        changed (either has been hidden, or has been shown).
        """
        pass

    def bring_to_front(self, widget):
        """
        Brings the specified widget to front. If it is not visible, it is shown.

        :param widget: The widget to bring to front
        :type widget: CrySide.QtWidgets.QWidget
        """
        self.multi_tool_window_manager.BringToFront(widget)

    def set_window_visible(self, widget, visible):
        """
        Shows or hides the visibility of a widget within the MultiToolWindow.

        .. note:: The widget :must: already be registered with the MultiToolWindow.

        :param widget: The widget to set visibility on
        :type widget: CrySide.QtWidgets.QWidget
        :param visible: The new visibility of the widget
        :type visible: Bool
        """
        self.multi_tool_window_manager.SetWindowVisible(widget, visible)

    def save_default_layout(self):
        """
        Saves the current layout of all windows as the default layout for the MultiTool.
        The default layout will be loaded the first time the user starts the tool,
        or if they select "Restore Default Layout" from the window menu. This can be
        called from the Developer menu via "Set Current Layout as Default".

        :return: If the save was successful.
        :rtype: bool
        """
        layout = self.multi_tool_window_manager.GetWindowLayout()
        if layout:
            with open(self._get_default_layout_path(), 'w') as outfile:
                outfile.write(util.encode_layout(layout))
            return True
        else:
            return False

    def load_default_layout(self):
        """
        Set the current window layout from the saved default layout.

        :return: If the load was successful.
        :rtype: bool
        """
        path = self._get_default_layout_path()
        if path is None or not os.path.isfile(path):
            return False
        else:
            try:
                with open(path, 'r') as infile:
                    layout = util.decode_layout(infile.read())
                self.multi_tool_window_manager.SetWindowLayout(layout)
            except Exception as error:
                log.error(error)
                log.error('\n  Failed to load window layout from file. Delete it or '
                          'overwrite with new.:\n  %s' % path)
                return False
            return True

    def save_user_layout(self):
        """
        Save current layout of all windows as the user layout for the MultiTool.
        This is typically called on "Save User Layout" from the window menu.

        :return: If the save was successful.
        :rtype: bool
        """
        layout = self.multi_tool_window_manager.GetWindowLayout()
        if layout:
            self._settings.user_layout = util.encode_layout(layout)
            self._settings.save()
            return True
        else:
            return False

    def load_user_layout(self):
        """
        Set the current window layout from the saved user layout. This is typically
        called when the user selects "Load User Layout" from the window menu.

        :return: If the load was successful.
        :rtype: bool
        """
        layout_data = self._settings.user_layout
        if layout_data:
            self.multi_tool_window_manager.SetWindowLayout(util.decode_layout(layout_data))
            return True
        else:
            return self.load_default_layout()

    def save_active_layout(self):
        """
        Saves the current layout of all windows as the active for the MultiTool.
        This is called whenever the MultiTool is closed.

        :return: If the save was successful.
        :rtype: bool
        """
        layout = self.multi_tool_window_manager.GetWindowLayout()
        if layout:
            self._settings.active_layout = util.encode_layout(layout)
            self._settings.save()
            return True
        else:
            return False

    def load_active_layout(self):
        """
        Set the current window layout from the saved active layout.
        This is called whenever the MultiTool is ran. If no active layout exists,
        the default layout will be loaded.

        :return: If the load was successful.
        :rtype: bool
        """
        layout_data = self._settings.active_layout
        if layout_data:
            self.multi_tool_window_manager.SetWindowLayout(
                util.decode_layout(layout_data))
            return True
        else:
            return self.load_default_layout()

    def setCentralWidget(self, widget):
        raise RuntimeError(
            "The central widget of a MultiToolWindow cannot be set. Use '_register_window' to add a dockable window.")

    @QtCore.Slot()
    def on_post_init(self):
        super(MultiToolWindow, self).on_post_init()
        # Load window layout in post-init so tools have a chance to
        # instantiate the windows in __init__
        QtCore.QTimer.singleShot(0, self.load_active_layout)

    def event(self, event):
        # Save layout on shutdown.
        if event.type() == QtCore.QEvent.Close:
            self.save_active_layout()
            # TODO figure out what happent to ShutDown method in CToolWindowManager
            # self.multi_tool_window_manager._manager.ShutDown()
        return super(MultiToolWindow, self).event(event)

    @QtCore.Slot()
    def _on_window_action_triggered(self, window):
        self.bring_to_front(window)

    def _get_default_layout_path(self):
        try:
            default_layout_dir = os.path.dirname(os.path.realpath(
                sys.modules[self.__class__.__module__].__file__))
        except AttributeError:
            return None

        return os.path.join(
            default_layout_dir, self._layout_key + "_default" + self._layout_file_ext)

    def _register_window(self, widget, name=None):
        if name is None:
            name = widget.windowTitle()

        widget.setObjectName(name)
        widget.setWindowTitle(name)
        self._dockable_windows[widget.objectName()] = widget
        self.multi_tool_window_manager.RegisterDockableWidget(widget)

    @property
    def _config(self):
        config = super(MultiToolWindow, self)._config
        # Borderless on multitoolwindow sub-windows is disabled on Qt4,
        # to avoid issues with reparenting.
        config["borderlessWindow"] = QtCore.__version_info__[0] >= 5
        config["windowType"] = QtCore.Qt.WindowType.Tool
        config["areaUseDocumentMode"] = False
        config["wrappersAreChildren"] = True
        config["singleTabFrame"] = True
        return config

    @property
    def _layout_file_ext(self):
        return ".layout"

    @property
    def _layout_key(self):
        return self.__class__.__name__

    @classproperty
    def _menu_class(cls):
        """
        Override this method to customize MenuBar class for derived MultiToolWindows

        :rtype: MultiToolWindow.MenuBar
        """
        return _MenuBar


class _MenuBar(basetoolwindow._MenuBar):
    def __init__(self, parent):
        super(_MenuBar, self).__init__(parent)

        # Release builds should not be able to modify the default layout.
        if not crypy.environment.is_release():
            self.dev_menu.addAction("Set Current Layout as Default",
                                    self.parentWidget().save_default_layout)

        # This is meant to call super of basetoolwindow._MenuBar
        # NOT MultiToolWindow.MenuBar! So the menu is inserted with
        # the default behaviour of QMenu.
        # pylint: disable=E1003

        self.window_menu = super(
            basetoolwindow._MenuBar, self).addMenu("&Window")
        self.window_menu.aboutToShow.connect(self.rebuild_window_menu)
        self.insertMenu(self.help_menu.menuAction(), self.window_menu)

    def menu_to_insert_before(self):
        return self.window_menu

    def rebuild_window_menu(self):
        menu = self.window_menu
        menu.clear()

        # Disable access to protected member warning:
        # pylint: disable=W0212

        parent = self.parentWidget()
        for name, window in parent._dockable_windows.items():
            window_action = menu.addAction(name, partial(
                parent._on_window_action_triggered, window))
            window_action.setCheckable(True)
            window_action.setChecked(
                parent.multi_tool_window_manager.IsWindowVisible(window))

        menu.addSeparator()
        menu.addAction("Save User Layout", parent.save_user_layout)
        menu.addAction("Load User Layout", parent.load_user_layout)

        menu.addSeparator()
        menu.addAction("Restore Default Layout", parent.load_default_layout)


class SubWindow(QtWidgets.QWidget, UIFileReaderMixin):
    def __init__(self, parent):
        """
        The SubWindow is the parent class of sub-windows inside of a MultiToolWindow.

        SubWindows support automatic loading of QWidget based .ui files.
        """
        QtWidgets.QWidget.__init__(self, parent)
        UIFileReaderMixin.__init__(self)

        self.write_ui_module()
        self.ui = self.load_ui_module(self)


if __name__ == '__main__':
    import crypy.paths
    crypy.paths.add_to_sys_path(crypy.paths.get_python_apps(
        'Examples', 'ExampleMultiToolWindow'))
    # pylint: disable=import-error
    import examplemultitool
    examplemultitool.ExampleMultiTool.run_standalone()
