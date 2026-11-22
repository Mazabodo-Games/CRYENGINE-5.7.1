# -*- coding: utf-8 -*-
"""
This package contains the python code editor widget
"""
import sys
from pyqode.core.api import ColorScheme
from pyqode.generic.backend import server
from pyqode.generic.backend import workers
from pyqode.qt import QtCore, QtGui
from pyqode.core import api
from pyqode.core import modes
from pyqode.core import panels
#from pyqode.python import managers as pymanagers
from pyqode.generic import modes as genmodes
from pyqode.generic import panels as genpanels
from pyqode.core.modes import PygmentsSH
from pyqode.core.api import CodeEdit, Panel, SyntaxHighlighter, CharBasedFoldDetector, IndentFoldDetector, ColorScheme 



class GenCodeEditBase(api.CodeEdit):
    """
    Base class for creating a python code editor widget. The base class
    takes care of setting up the syntax highlighter.

    .. note:: This code editor widget use PEP 0263 to detect file encoding.
              If the opened file does not respects the PEP 0263,
              :py:func:`locale.getpreferredencoding` is used as the default
              encoding.
    """

    def __init__(self, parent=None, create_default_actions=True):
        super(GenCodeEditBase, self).__init__(parent, create_default_actions)
       # self.file = pymanagers.PyFileManager(self)


class GenCodeEdit(GenCodeEditBase):
    """
    Extends PyCodeEditBase with a set of hardcoded modes and panels specifics
    to a python code editor widget.
    """
    DARK_STYLE = 0
    LIGHT_STYLE = 1
    
    def __init__(self, parent=None, server_script=server.__file__,
                 interpreter=sys.executable, args=None,
                 create_default_actions=True, color_scheme='qt',
                 reuse_backend=False):
        super(GenCodeEdit, self).__init__(
            parent=parent, create_default_actions=create_default_actions)
        self.backend.start(server_script, interpreter, args,
                           reuse=reuse_backend)
        self.setLineWrapMode(self.NoWrap)
        self.setWindowTitle("pyQode - Python Editor")

        
        # panels
        self.panels.append(panels.SearchAndReplacePanel(),
                           panels.SearchAndReplacePanel.Position.BOTTOM)
        self.panels.append(panels.FoldingPanel())
        self.panels.append(panels.LineNumberPanel())
        self.panels.append(panels.CheckerPanel())
        self.panels.append(panels.GlobalCheckerPanel(),
                           panels.GlobalCheckerPanel.Position.RIGHT)
        self.add_separator()

        # modes
        # generic
        self.modes.append(modes.ExtendedSelectionMode())
        self.modes.append(modes.CaseConverterMode())
        self.modes.append(modes.CaretLineHighlighterMode())
        self.modes.append(modes.FileWatcherMode())
        
        self.modes.append(modes.ZoomMode())
        self.modes.append(modes.SymbolMatcherMode())
        codeComl = modes.CodeCompletionMode()
        codeComl.smart_completion = False
        self.modes.append(codeComl)
        self.modes.append(modes.OccurrencesHighlighterMode())
        self.modes.append(modes.SmartBackSpaceMode())       
        


        # append modes
        self.modes.append(modes.AutoCompleteMode())
        self.modes.append(modes.AutoIndentMode())
        self.modes.append(modes.IndenterMode())               
        self.panels.append(panels.EncodingPanel(), Panel.Position.TOP)


    def set_highlight(self, scheme, mime_type):
        sh = self.modes.append(PygmentsSH(self.document()))
        sh.color_scheme = scheme #'monokai'
        sh.set_mime_type(mime_type) # 'text/x-sass'
        self.syntax_highlighter.fold_detector = CharBasedFoldDetector() 
        

    def clone(self):
        clone = self.__class__(
            parent=self.parent(), server_script=self.backend.server_script,
            interpreter=self.backend.interpreter, args=self.backend.args,
            color_scheme=self.syntax_highlighter.color_scheme.name)
        return clone

    def __repr__(self):
        return 'GenCodeEdit(path=%r)' % self.file.path
