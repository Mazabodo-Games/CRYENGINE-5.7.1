"""
Copyright 2001-2016 Crytek GmbH / Crytek Group. All rights reserved.
"""
from CrySide import QtWidgets

from .basetoolwindow import BaseToolWindow
from .uifilereader import UIFileReaderMixin


class ToolWindow(UIFileReaderMixin, BaseToolWindow):

    def __init__(self):
        """
        The ToolWindow class is designed to be used as a base-class of tool windows created in the crypy framework.

        To implement your own tool window, inherit from crypy.ui.ToolWindow, and implement as you would a QMainWindow::

            import crypy.ui

            class ExampleTool(crypy.ui.ToolWindow):
                def __init__(self):
                    super(ExampleTool, self).__init__()

        Functionality provided by the ToolWindow:
            - Fills the centralWidget with a QFrame.
            - Automatically compile .ui file to a ui setup class, and run.
        """
        super(ToolWindow, self).__init__()
        self.setCentralWidget(QtWidgets.QWidget(self))
        self.write_ui_module()
        self._ui = self.load_ui_module(self.centralWidget())

    @property
    def ui(self):
        """
        :return: An instance of the UI setup class for this tool window.
        """
        return self._ui


"""
.. docgen-meta::
    :synopsis: UI class for tool windows.
"""
