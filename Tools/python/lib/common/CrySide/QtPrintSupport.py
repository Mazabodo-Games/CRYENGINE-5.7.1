"""
Copyright 2001-2019 Crytek GmbH / Crytek Group. All rights reserved.
"""
from CrySide import QT_API, PYSIDE, PYSIDE2


if QT_API == PYSIDE2:
    from PySide2.QtPrintSupport import *

elif QT_API == PYSIDE:
    from PySide.QtGui import (
        QAbstractPrintDialog, QPageSetupDialog, QPrintDialog, QPrintEngine,
        QPrintPreviewDialog, QPrintPreviewWidget, QPrinter, QPrinterInfo)
