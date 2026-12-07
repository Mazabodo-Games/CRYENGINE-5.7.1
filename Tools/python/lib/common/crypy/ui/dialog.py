"""
A dialog window class to display short messages and alerts.

Copyright 2001-2016 Crytek GmbH / Crytek Group. All rights reserved.
"""
from crypy import log
from CrySide import QtGui, QtCore, QtWidgets
from .native import CDialog
from .stylemanager import StyleManager
from .uifilereader import UIFileReaderMixin


class Dialog(CDialog, UIFileReaderMixin):

    def __init__(self, parent, windowFlags=0, close_on_escape_key=True):
        """
        :param QWidget parent: the parent of the dialog
        :param windowFlags: flags from QtCore.Qt. ...
        :param bool close_on_escape_key: To make the dialog exit when the user hits the Esc key
        """
        CDialog.__init__(self, parent, windowFlags)
        UIFileReaderMixin.__init__(self)
        self.setStyleSheet(StyleManager().active_style.stylesheet)
        self.write_ui_module()
        self.ui = self.load_ui_module(self)
        if close_on_escape_key:
            QtWidgets.QShortcut(QtGui.QKeySequence(QtCore.Qt.Key_Escape), self, self.close)

    def exec_(self, *args, **kwargs):
        self._set_window_modality()
        return super(Dialog, self).exec_(*args, **kwargs)

    def show(self, *args, **kwargs):
        self._set_window_modality()
        return super(Dialog, self).show(*args, **kwargs)

    def _set_window_modality(self):
        """
        Make sure the frame's modality matches the Dialog modality on show/exec.
        """
        try:
            self.widgetFrame.setWindowModality(self.windowModality())
        except AttributeError:
            log.debug('widgetFrame.setWindowModality was not set!')
