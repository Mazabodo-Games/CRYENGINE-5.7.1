"""
Copyright 2001-2019 Crytek GmbH / Crytek Group. All rights reserved.
"""
# pylint: disable=missing-docstring,invalid-name

try:
    import CryQt
    from CrySide import QtCore, QtGui, QtWidgets

    class CToolManagerClassFactory(CryQt.QToolWindowManagerClassFactory):
        def __init__(self, config):
            super(CToolManagerClassFactory, self).__init__()
            self._config = config
            self._wrappers = []

        def createWrapper(self, manager):
            if self._config.get('borderlessWindow', True):
                wrapper = CryQt.QToolWindowCustomWrapper(manager)
            else:
                wrapper = CryQt.QToolWindowWrapper(
                    manager, self._config.get('windowType', QtCore.Qt.Window)
                )

            self._wrappers.append(wrapper)
            return wrapper

    class CMultiToolWindowManager(QtWidgets.QWidget):
        WindowVisibilityChanged = QtCore.Signal(QtWidgets.QWidget, bool)

        def __init__(self, tool_window, factory_class=CToolManagerClassFactory):
            super(CMultiToolWindowManager, self).__init__(None)
            self._tool_window = tool_window
            self._factory = factory_class(tool_window.config)
            self._manager = CryQt.QToolWindowManager(tool_window, tool_window.config, self._factory)

            # Hack, because we've disabled this function in MultiToolWindow
            CToolWindow.setCentralWidget(self._tool_window, self._manager)
            self._manager.toolWindowVisibilityChanged.connect(self._NotifyWindowVisibilityChanged)

        def _NotifyWindowVisibilityChanged(self, widget, visible):
            self.WindowVisibilityChanged.emit(widget, visible)

        def RegisterDockableWidget(self, widget):
            self._manager.addToolWindow(widget)

        def UnregisterDockableWidget(self, widget):
            self._manager.releaseToolWindow(widget, True)

        def BringToFront(self, widget):
            try:
                widget.raise_()
            except AttributeError:
                if not isinstance(widget, QtWidgets.QWidget):
                    raise TypeError('"widget" not a QWidget!: %s' % widget)

            if not widget.isVisible():
                self._manager.bringToFront(widget)

            if not widget.isVisible():
                parent_window = self._manager.window()
                while parent_window and not parent_window.isVisible():
                    parent_window = parent_window.parentWidget()
                    if parent_window:
                        parent_window = parent_window.window()

                q_app = QtCore.QCoreApplication.instance()

                if parent_window:
                    within_rect = parent_window.geometry()
                else:
                    within_rect = q_app.desktop().screenGeometry(
                        q_app.desktop().screenNumber(QtGui.QCursor.pos())
                    )

                geometry = QtWidgets.QStyle.alignedRect(
                    QtCore.Qt.LeftToRight,
                    QtCore.Qt.AlignCenter,
                    widget.window().sizeHint(),
                    within_rect,
                )
                self._manager.moveToolWindow(
                    widget, None, CryQt.QToolWindowAreaReference.Floating, -1, geometry
                )

        def GetWrapperGeometryForTool(self, widget):
            return str(self._manager.areaOf(widget).wrapper().saveGeometry().toBase64())

        def SetWrapperGemetryForTool(self, widget, geometry):
            ba = QtCore.QByteArray.fromBase64(QtCore.QByteArray(geometry))
            self._manager.areaOf(widget).wrapper().restoreGeometry(ba)

        def IsWindowVisible(self, widget):
            return self._manager.areaOf(widget) is not None

        def SetWindowVisible(self, widget, visible):
            if visible:
                self._manager.moveToolWindow(widget, None)
            else:
                self._manager.moveToolWindow(widget, CryQt.QToolWindowAreaReference.Hidden)

        def GetWindowLayout(self):
            return self._manager.saveState()

        def SetWindowLayout(self, layout):
            self._manager.restoreState(layout)

    class CToolManager(CMultiToolWindowManager):
        def __init__(self, parent, config_overrides, factory_class=CToolManagerClassFactory):
            self._main_window = CToolWindow(parent, config_overrides)
            super(CToolManager, self).__init__(self._main_window, factory_class=factory_class)

        def RegisterTool(self, widget):
            self._manager.addToolWindow(widget, CryQt.QToolWindowAreaReference.Hidden)

        def SetMasterToolWindowManagerStyle(self, stylesheet):
            self._main_window.setStyleSheet(stylesheet)
            self._manager.setStyleSheet(stylesheet)

    class CDialog(QtWidgets.QDialog):
        def __init__(self, parent, flags):
            super(CDialog, self).__init__(parent, flags)

    def get_default_config():
        return {
            'borderlessWindow': True,
            'windowType': QtCore.Qt.Window,
            'areaUseImageHandle': False,
            'areaUseDocumentMode': True,
            'areaTabsClosable': True,
            'areaTabPosition': QtWidgets.QTabWidget.North,
            'areaAllowFrameDragFromEmptySpace': True,
            'wrapperRegisterAsTaskbarButton': True,
            'thumbnailTimerInterval': 1000,
            'areaTabIcons': False,
            'releasePolicy': CryQt.QTWMReleaseCachingPolicy.rcpWidget,
            'alwaysCloseWidgets': False,
            'wrappersAreChildren': False,
            'raiseDelay': 500,
            'retitleWrapper': True,
            'singleTabFrame': True,
            'bringAllToFront': True,
            'preserveSplitterSizes': True,
        }

    class CToolWindow(QtWidgets.QMainWindow):
        def __init__(self, parent, config_overrides):
            super(CToolWindow, self).__init__(parent)
            self.config = get_default_config()
            for key, value in config_overrides.items():
                self.config[key] = value

            self.setAttribute(QtCore.Qt.WA_DeleteOnClose, True)

        def getCustomWindowFrame(self):
            return None


except ImportError:
    # Use old crypy_ui_native
    import os
    import CrySide.QtCore
    import crypy.environment

    try:
        binary_folder = crypy.environment.host_type()
    except RuntimeError:
        # Fallback to standalone if no host type is defined
        binary_folder = crypy.environment.STANDALONE_NAME

    binary_folder += '_qt' + str(CrySide.QtCore.__version_info__[0])
    full_path = os.path.join(__path__[0], binary_folder)

    if not os.path.exists(full_path):
        raise RuntimeError('Could not locate a compatible crypy.ui.native binary at ' + full_path)
    else:
        __path__.append(full_path)
        try:
            from crypy_ui_native_binding import *
        except ModuleNotFoundError:

            raise ModuleNotFoundError(
                'Unable to load custom Qt plugins for environment "%s"\n  (%s)'
                % (binary_folder, full_path)
            )
