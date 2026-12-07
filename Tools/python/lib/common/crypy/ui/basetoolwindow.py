"""
Copyright 2001-2016 Crytek GmbH / Crytek Group. All rights reserved.
"""
import os
import sys
import traceback

from CrySide import QtGui, QtCore, QtWidgets

import crypy.tool
import crypy.environment
from crypy import log
from crypy.util import jayson, five
from crypy.common.decorators import classproperty
import crypy.ui
from crypy.ui.stylemanager import StyleManager
from crypy.ui.toolmanager import ToolManager
from crypy.ui.native import CToolWindow

# Disable unused argument warning (throws on functions overriding widget behaviour)
# pylint: disable=W0613,no-self-argument,redefined-outer-name

_DEFAULT_DOCS_URL = 'http://docs.cryengine.com/dosearchsite.action?queryString='
_DEFAULT_UPDATE_DELAY = 2000


class _BaseToolWindowType(type(CToolWindow)):
    """
    QObject has its own metaclass, so using normal Singleton threw errors.
    This metaclass derives from Shiboken.ObjectType, but it is unknown how to
    import this type, so using type(QObject) instead.
    """

    # Disable 'Method should have "self" as first argument'
    # pylint: disable=E0213
    # Disable 'Access to member before its definition'
    # pylint: disable=E0203
    # Disable 'Attribute defined outside __init__'
    # pylint: disable=W0201

    def __call__(cls, *args, **kwargs):
        if ToolManager().instantiating_tool:
            return super(_BaseToolWindowType, cls).__call__(*args, **kwargs)
        else:
            return cls.run(*args, **kwargs)


class BaseToolWindow(CToolWindow):
    """
    CToolWindow is based on `QMainWindow <https://doc.qt.io/qtforpython/PySide2/QtWidgets/
    QMainWindow.html>`_ class, so all its functionality is inherited by BaseToolWindow.
    """

    __metaclass__ = _BaseToolWindowType
    style_changed = QtCore.Signal(QtCore.QEvent)
    _tool_meta = None
    _tool_name = None

    def __init__(self):
        """
        BaseToolWindow is designed to be used as a base-class of all of tool windows
        created in the crypy.ui framework.

        .. note:: BaseToolWindow should not be subclassed directly. Instead,
          inherit from either ToolWindow, or MultiToolWindow.

        Functionality provided by the BaseToolWindow:
            - Dockable to other tool windows running in the same python environment.
            - Styled using the appropriate style for the running environment.
            - Custom window frame.
            - Help menu with link to documentation (and keyboard shortcut).
            - User feedback mechanism in help menu.
            - Meta data off-loaded as much as possible to side-car file tool_meta.json
            - Developer menu
                - reload themes
                - open .py script
                - open / create .ui
                - Open Cadtnip to edit the tools meta data
                - Example tools for Icons, Qt Dialogs,
                - Open Python Console
                - Open according directories
                - Useful web links
            - Automatically remembering positioning on close / restore on next run.
            - ready_to_close mechanic to prevent users from accidentally deleting data.
            - update mechanism to call scrips on tool startup
            - optional tool settings display from File Menu

        Planned future functionality:
            - In Standalone always run a Comsole Output in background so it
              can be opened up from Help menu

        """
        super(BaseToolWindow, self).__init__(None, self._config)
        self._initialized = False
        super(BaseToolWindow, self).setWindowIcon(self.get_tool_window_icon())
        self.setMenuBar(_MenuBar(self))
        self.setWindowTitle(self.tool_name)
        self.setObjectName(self.tool_name)

        self.about_dialog = None
        self.settings_dialog = None

        self.__post_init_ran = False
        StyleManager()

        self._ready_to_close_reply = (True, 0.0)

        self._startup_update_check = True
        QtCore.QTimer(self).singleShot(
            _DEFAULT_UPDATE_DELAY, self._call_update_check_silent)
    """
    .. docgen-meta::
        :ignore-members: changeEvent
                         MenuBar
    """

    @classmethod
    def get_splash_screen(cls):
        """Return image path for a splash screen."""
        return cls.tool_meta.get('splash_screen')

    @property
    def docs_url(self):
        """
        Allows the tool window to link to documentation
        from the help menu, or F1 keyboard shortcut.

        :return: URL of documentation.
        :rtype: str
        """
        url = self.tool_meta.get('docs_url')
        if not url:
            if crypy.environment.is_release():
                # Avoid throwing errors on release.
                return _DEFAULT_DOCS_URL + self.__class__.__name__
            else:
                raise NotImplementedError("Tool must provide a documentation URL")
        else:
            return url

    @classproperty
    def version_major(cls):
        """
        :return: Major version number
        :rtype: int
        """
        return cls.tool_meta.get('version_major', 0)

    @classproperty
    def version_minor(cls):
        """
        :return: Minor version number
        :rtype: int
        """
        return cls.tool_meta.get('version_minor', 0)

    @classproperty
    def version_patch(cls):
        """
        :return: Patch version number
        :rtype: int
        """
        return cls.tool_meta.get('version_patch', 0)

    @classproperty
    def authors(cls):
        """
            :return: List of tool authors
            :rtype: list
        """
        return cls.tool_meta.get('authors', [])

    @classproperty
    def tool_name(cls):
        """
        A read-only property that returns the tool window's name.
        This can be overridden in deriving classes.

        :return: The tool name.
        :rtype: str
        """
        # Get name from meta or insert spaces into "PascalCased" class name.
        if cls._tool_name is None:
            cls._tool_name = cls.tool_meta.get('name')
            if cls._tool_name is None:
                import crypy.util.str
                cls._tool_name = crypy.util.str.make_pretty_name(cls.__name__)
        return cls._tool_name

    @classproperty
    def settings_classes(cls):
        """
        A read-only property that returns a list of the settings classes used by this
        tool window. Override to specify in derived classes. These settings are, by
        default, used to display the tool's settings menu, and are automatically saved
        when the window closes.
        :return: List of settings classes
        :rtype: list
        """
        return []

    @classmethod
    def get_tool_window_icon(cls):
        """
        A read-only property that returns the tool's icon.
        Can be overridden in deriving classes to set a custom icon.

        :return: Instance of an icon.
        :rtype: QtGui.QIcon
        """
        return QtGui.QIcon(cls.tool_meta.get('icon') or
                           ":CrypyUI/gfx/editor_icon.ico")

    @classmethod
    def get_tool_source_dir(cls, *sub_path):
        """
        :return: Directory path of the toolwindow class module.
        :rtype: str
        """
        if hasattr(sys, 'frozen'):
            # can't do anything about PyInstaller here
            # pylint: disable=protected-access
            path = sys._MEIPASS
        else:
            path = os.path.dirname(os.path.abspath(
                sys.modules[cls.__module__].__file__))

        if sub_path:
            return cls._find_source_dir_file(path, *sub_path)
        else:
            return path

    @classmethod
    def find_source_dir_file(cls, *sub_path):
        """
        From relative path try different dirs to find valid absolute one.

        :param str sub_path: Relative path
        """
        root_dir = cls.get_tool_source_dir()
        return cls._find_source_dir_file(root_dir, *sub_path)

    @classmethod
    def _find_source_dir_file(cls, root_dir, *sub_path):
        # 1st try a given root directory
        test_path = os.path.join(root_dir, *sub_path)
        if os.path.exists(test_path):
            return test_path
        # 2nd try cwd as a cry_python executable could be used
        _test_path = os.path.join(os.getcwd(), *sub_path)
        if os.path.exists(_test_path):
            return _test_path
        # 3rd try a directory up
        _test_path = os.path.join(os.path.dirname(root_dir), *sub_path)
        if os.path.exists(_test_path):
            return _test_path
        # 4st try paths in sys.path, cry_python executables could be
        # created off-path.
        for syspath in sys.path:
            _test_path = os.path.join(syspath, *sub_path)
            if os.path.exists(_test_path):
                return _test_path
        # if these fail return the initial tool source dir one
        # although it might fail
        return test_path

    @classmethod
    def run(cls, *args, **kwargs):
        """
        Tool windows cannot be directly instantiated. Instead, they are run via this function.

        A QApplication must exist before calling run().

        :return: The ToolWindow that was shown.
        :rtype: ToolWindow
        """
        if QtWidgets.QApplication.instance() is not None:
            return ToolManager().run_tool(cls, *args, **kwargs)
        else:
            raise RuntimeError('Cannot run "{0}", QApplication has not yet been instantiated!\n'
                               '  Call "{0}.run_standalone()" instead.'.format(cls.__name__))

    @classmethod
    def run_standalone(cls, *args, **kwargs):
        """
        Run this tool as a standalone tool.

        This will create a QApplication, run the tool, and return when the window has closed,
        and the application has exit.

        :return: Application's return code.
        :rtype: Int
        """
        if QtWidgets.QApplication.instance() is None:
            QtWidgets.QApplication(sys.argv)
            return ToolManager().run_standalone(cls, *args, **kwargs)
        else:
            raise RuntimeError('Cannot run "{0}" as standalone app!\n'
                               '  QApplication has already been instantiated!\n'
                               '  Call "{0}.run()" instead.'.format(cls.__name__))

    @QtCore.Slot()
    def on_post_init(self):
        """
        Called after __init__ functions have been executed. Allows for
        post-initialization functionality after the tool window has been fully setup.
        """
        self._initialized = True

    def has_user_editable_settings(self):
        """Tell if there are any user editable settings."""
        return any(setting.any_user_editable() for setting in self.settings_classes)

    def open_docs_page(self):
        """
        Opens the tool window's documentation page in a new tab of a web browser.
        """
        import webbrowser
        webbrowser.open_new_tab(self.docs_url)

    def show_positive_feedback_dlg(self):
        """
        Presents a positive feedback dialog to the user.
        """
        from crypy import feedback  # imported on-demand to prevent circular dependency.
        feedback.show("positive", self.tool_name, parent=self)

    def show_negative_feedback_dlg(self):
        """
        Presents a negative feedback dialog to the user.
        """
        from crypy import feedback  # imported on-demand to prevent circular dependency.
        feedback.show("negative", self.tool_name, parent=self)

    def show_suggestion_feedback_dlg(self):
        """
        Presents a suggestion feedback dialog to the user.
        """
        from crypy import feedback  # imported on-demand to prevent circular dependency.
        feedback.show("comment", self.tool_name, parent=self)

    def get_version_string(self):
        """Assemble and return semantic versioning string."""
        return '%s.%s.%s' % (self.version_major, self.version_minor, self.version_patch)

    def show_about_dlg(self):
        """
        Presents the about dialog for this tool to the user.
        """
        if not self.about_dialog:
            from crypy.ui.about_dialog import AboutToolDialog
            self.about_dialog = AboutToolDialog(self)
            self.about_dialog.setAttribute(QtCore.Qt.WA_DeleteOnClose)
            self.about_dialog.destroyed.connect(self._about_dlg_destroyed)

        self.about_dialog.show()

    def _about_dlg_destroyed(self):
        self.about_dialog = None

    def show_settings_dialog(self):
        """Present the settings dialog to the user."""
        if not self.settings_dialog:
            from crypy.ui.settings_dialog import SettingsDialog
            self.settings_dialog = SettingsDialog(self.settings_classes, self)
            self.settings_dialog.setAttribute(QtCore.Qt.WA_DeleteOnClose)
            self.settings_dialog.destroyed.connect(self._settings_dlg_destroyed)

        self.settings_dialog.show()

    def _settings_dlg_destroyed(self):
        self.settings_dialog = None

    @property
    def _config(self):
        return {}

    def changeEvent(self, event):
        if event.type() == QtCore.QEvent.StyleChange:
            try:
                self.style_changed.emit(event)
            except RuntimeError:
                pass
        return super(BaseToolWindow, self).changeEvent(event)

    def showEvent(self, event):
        if not self.__post_init_ran:
            self.on_post_init()
            self.__post_init_ran = True
        try:
            return super(BaseToolWindow, self).showEvent(event)
        except TypeError:
            print(event.Type)
            return super(BaseToolWindow, self).showEvent(QtGui.QShowEvent(event))

    def closeEvent(self, event):
        if not self._ready_to_close():
            event.ignore()
            return
        for setting_class in self.settings_classes:
            setting_class.save()
        return super(BaseToolWindow, self).closeEvent(event)

    def setWindowIcon(self, *args, **kwargs):
        raise RuntimeError(
            'setWindowIcon() should not be called on a ToolWindow directly! '
            'To set the icon, put it into the tool meta or as a last resort:'
            'override the classmethod "get_tool_window_icon" '
            'and return your QIcon')

    def close(self):
        ToolManager().close_tool(self)

    def on_bring_to_front(self, *args, **kwargs):
        """
        Gets called when the Toolmanager brings the tool to front somewhen
        after it got initialized. To be overridden by a subclassing ToolWindow.
        """
        pass

    @classproperty
    def tool_meta(cls):
        """Provide the tools meta data from its side-car json-file."""
        # to fetch the whole thing just once
        if cls._tool_meta is None:
            tool_meta_path = cls.find_source_dir_file(crypy.tool.TOOL_META_FILENAME)
            cls._tool_meta = jayson.read_dict(tool_meta_path)
            cls._check_tool_meta_paths()
        return cls._tool_meta

    @classmethod
    def _check_tool_meta_paths(cls):
        """Repair meta data paths if needed"""
        for attr in ('icon', 'splash_screen'):
            if attr not in cls._tool_meta:
                continue
            path = cls._tool_meta[attr]
            if not os.path.isabs(path):
                class_path = cls.find_source_dir_file(path)
                if os.path.isfile(class_path):
                    cls._tool_meta[attr] = class_path

    def call_update_check(self, silent=False):
        """
        Look for updater check script, import and call it.

        :param bool silent: To tell the update checker to stay silent when
            there is No update available, only popup when there is one.
        """
        update_script = self.tool_meta.get('update_script')
        if not update_script:
            return
        updater_path = self.find_source_dir_file(update_script)
        if not os.path.isfile(updater_path):
            raise RuntimeError('Cannot find Update Script:\n  %s' %
                               updater_path)
        try:
            import imp
            updater_module = imp.load_source("_update_script", updater_path)
            updater_module.check(self, silent)
        except Exception:
            if not silent:
                print('\n' + traceback.format_exc().strip() + '\n')
                raise RuntimeError('Error Calling Update Script!')

    def _call_update_check_silent(self):
        if self._startup_update_check:
            self.call_update_check(silent=True)

    def suspend_startup_update(self):
        """Prevent the calling the updater already."""
        self._startup_update_check = False

    def ready_to_close(self):
        """
        Tell if the window can be closed.

        To be overridden if you want to implement an on-close-check dialog.

        :return: True if window can be closed already.
        :rtype: bool
        """
        return True

    def _ready_to_close(self):
        """
        Cache requests to close checker.

        Needs to be called from different spots because of the Toolmanager. We don't want
        it to remove data about the window before deciding it shall not be closed already.

        :rtype: bool
        """
        import time
        reply, last_check = self._ready_to_close_reply
        if last_check:
            now = time.time()
            if now - last_check < 0.2:
                return reply
        reply = self.ready_to_close()
        if reply is None:
            log.error('BAD implementation of "ready_to_close"! Should return bool!')
            reply = False
        self._ready_to_close_reply = (reply, time.time())
        return reply


class _MenuBar(QtWidgets.QMenuBar):

    def __init__(self, parent):
        super(_MenuBar, self).__init__(parent)

        # HACK: need to keep a ref to parent!
        # otherwise causes crashes when closing the tool window!
        self._parent = self.parent()

        self.file_menu = _FileMenu(self)
        super(_MenuBar, self).addMenu(self.file_menu)

        self.help_menu = super(_MenuBar, self).addMenu("&Help")

        self.docs_action = self.help_menu.addAction(
            crypy.ui.CryIcon("icons:Tools/Go_To_Documentation.ico"),
            "Go To Documentation", parent.open_docs_page)
        self.docs_action.setShortcut(QtGui.QKeySequence.HelpContents)

        self._feedback_handled = False
        self.help_menu.aboutToShow.connect(self._finish_help_menu)

        self.about_action = self.help_menu.addAction(
            parent.get_tool_window_icon(), "About " + parent.tool_name,
            parent.show_about_dlg)

        if 'update_script' in parent.tool_meta:
            self.help_menu.addAction(
                crypy.ui.CryIcon('icons:Navigation/Rotate_Classic.ico'),
                'Check For Updates', parent.call_update_check)

        if not crypy.environment.is_release():
            try:
                from crypy.ui.toolwindow_dev import DevMenu
                self.dev_menu = DevMenu("&Developer", self, parent)
                super(_MenuBar, self).addMenu(self.dev_menu)
            except ImportError:
                log.error(traceback.format_exc().strip())
                log.error('Although set non-release creating the DevMenu failed!')

    def menu_to_insert_before(self):
        """Return default menu to be inserted before. So it stays at the end."""
        return self.help_menu

    def addMenu(self, menu):
        if isinstance(menu, five.STRING_TYPES):
            new_menu = super(_MenuBar, self).addMenu(menu)
        elif isinstance(menu, QtWidgets.QMenu):
            new_menu = menu
        else:
            raise RuntimeError('Need string or QMenu object to addMenu!')

        self.insertMenu(self.menu_to_insert_before().menuAction(), new_menu)
        return new_menu

    def _finish_help_menu(self):
        if not self._feedback_handled:
            # pylint: disable=redefined-outer-name
            import crypy.config
            if crypy.config.Config().feedback:
                menu = self.help_menu.addMenu("&Feedback")
                self.help_menu.insertMenu(self.about_action, menu)
                menu.addAction(
                    crypy.ui.CryIcon(":CrypyUI/gfx/feedback_happy.png"),
                    self._parent.tool_name + " made me happy!",
                    self._parent.show_positive_feedback_dlg)
                menu.addAction(
                    crypy.ui.CryIcon(":CrypyUI/gfx/feedback_sad.png"),
                    self._parent.tool_name + " made me sad",
                    self._parent.show_negative_feedback_dlg)
                menu.addAction(
                    crypy.ui.CryIcon("icons:ObjectTypes/node_comment.ico"),
                    "I have a suggestion for " + self._parent.tool_name,
                    self._parent.show_suggestion_feedback_dlg)
            self._feedback_handled = True


class _FileMenu(QtWidgets.QMenu):

    def __init__(self, parent):
        super(_FileMenu, self).__init__("&File", parent)
        self.exit_seperator = None
        tool = parent.parentWidget()
        if tool.has_user_editable_settings():
            self.settings_action = QtWidgets.QAction(
                crypy.ui.CryIcon("icons:General/Options.ico"),
                tool.tool_name + " &Settings", self)
            self.settings_action.triggered.connect(
                tool.show_settings_dialog)
        else:
            self.settings_action = None

        self.exit_action = QtWidgets.QAction(
            crypy.ui.CryIcon("icons:Window/Window_Close.ico"),
            "&Close", self)

        self.exit_action.triggered.connect(tool.close)
        self.exit_action.setShortcut(QtGui.QKeySequence.Close)

        self.add_file_menu()

    def remove_file_menu(self):
        """Delete the whole menu."""
        if self.settings_action:
            self.removeAction(self.settings_action)

        if self.exit_seperator:
            self.removeAction(self.exit_seperator)

        self.removeAction(self.exit_action)

    def add_file_menu(self):
        """Add the menu."""
        file_menu = super(_FileMenu, self)

        if self.settings_action:
            file_menu.addAction(self.settings_action)

        if not self.exit_seperator:
            self.exit_seperator = file_menu.addSeparator()
        else:
            file_menu.addAction(self.exit_seperator)

        file_menu.addAction(self.exit_action)

    def addAction(self, *args, **kwargs):
        self.remove_file_menu()
        action = super(_FileMenu, self).addAction(*args, **kwargs)
        self.add_file_menu()
        return action

    def addMenu(self, *args, **kwargs):
        self.remove_file_menu()
        menu = super(_FileMenu, self).addMenu(*args, **kwargs)
        self.add_file_menu()
        return menu


if __name__ == '__main__':
    import crypy.paths
    crypy.paths.add_to_sys_path(crypy.paths.get_python_apps(
        'Examples', 'ExampleToolWindow'))
    # pylint: disable=import-error
    import exampletool
    exampletool.ExampleTool.run_standalone('Whoop')
