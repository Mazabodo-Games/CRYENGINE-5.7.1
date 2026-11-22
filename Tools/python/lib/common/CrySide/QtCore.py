"""
Copyright 2001-2019 Crytek GmbH / Crytek Group. All rights reserved.
"""
from CrySide import QT_API, PYSIDE, PYSIDE2


if QT_API == PYSIDE2:
    from PySide2.QtCore import *
    from PySide2.QtCore import __version__
    from PySide2.QtCore import __version_info__
    # this chaged from 5.6 to newer versions:
    try:
        from PySide2.QtGui import QStringListModel
    except ImportError:
        from PySide2.QtCore import QStringListModel

elif QT_API == PYSIDE:
    from PySide.QtCore import *
    from PySide.QtCore import __version__
    from PySide.QtCore import __version_info__
    from PySide.QtGui import (
        QAbstractProxyModel, QItemSelection, QItemSelectionModel,
        QItemSelectionRange, QSortFilterProxyModel, QStringListModel)
