# -*- coding: utf-8 -*-
"""
pyqode.python is an extension of pyqode.core that brings support
for the python programming language. It provides a set of additional modes and
panels for the frontend and a series of worker for the backend (code
completion, documentation lookups, code linters, and so on...).

"""

__version__ = '2.6.3'
#import codeintel
#import logging
#logging.basicConfig(level=logging.DEBUG)
## optionally, set the qt api to use (in ['pyqt4', 'pyqt5', 'pyside'])
#import os; os.environ['QT_API'] = 'pyside'
#import sys
#from pyqode.qt import QtWidgets
#from pyqode.generic.backend import server
#from pyqode.generic.widgets import GenCodeEdit
#from pyqode.generic.widgets import code_edit



#app = QtWidgets.QApplication(sys.argv)
#window = QtWidgets.QMainWindow()
#editor = GenCodeEdit(server_script=server.__file__)
## show the PyCodeEdit module in the editor
#editor.file.open(code_edit.__file__.replace('.pyc', '.py'))
#window.setCentralWidget(editor)
#window.show()
#app.exec_() 

#import logging
#logging.basicConfig()
## optionally, set the qt api to use (in ['pyqt4', 'pyqt5', 'pyside'])
## import os; os.environ['QT_API'] = 'pyside'
#import sys
#from pyqode.qt import QtWidgets
#from pyqode.python.backend import server
#from pyqode.python.widgets import PyCodeEdit
#from pyqode.python.widgets import code_edit


#app = QtWidgets.QApplication(sys.argv)
#window = QtWidgets.QMainWindow()
#editor = PyCodeEdit(server_script=server.__file__)
## show the PyCodeEdit module in the editor
#editor.file.open(code_edit.__file__.replace('.pyc', '.py'))
#window.setCentralWidget(editor)
#window.show()
#app.exec_()