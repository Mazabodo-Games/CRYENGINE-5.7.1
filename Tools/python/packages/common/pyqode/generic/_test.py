import codeintel
import logging
logging.basicConfig()

import sys
from pyqode.qt import QtWidgets
from pyqode.generic.backend import server
from pyqode.generic.widgets import GenCodeEdit
from pyqode.generic.widgets import code_edit



app = QtWidgets.QApplication(sys.argv)
window = QtWidgets.QMainWindow()
editor = GenCodeEdit(server_script=server.__file__)
# show the PyCodeEdit module in the editor
editor.file.open(code_edit.__file__.replace('.pyc', '.py'))
window.setCentralWidget(editor)
window.show()
app.exec_() 
