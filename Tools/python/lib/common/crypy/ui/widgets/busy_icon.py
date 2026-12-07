"""
Copyright 2001-2019 Crytek GmbH / Crytek Group. All rights reserved.
"""
import crypy.ui
from CrySide import QtWidgets, QtCore, QtGui


DEFAULT_ICON_SIZE = 16
DEFAULT_ICON = 'icons:ObjectTypes/Time_Hourglass.ico'
DEFAULT_INTERVAL = 40
DEFAULT_ROTATION_SPEED = 20


class BusyIcon(QtWidgets.QLabel):
    """
    A rotating animated image label.
    """
    def __init__(self, parent, size=None, icon=None):
        super(BusyIcon, self).__init__(parent)
        self.anim_timer = QtCore.QTimer()
        self.anim_timer.setInterval(DEFAULT_INTERVAL)
        self.anim_timer.timeout.connect(self._update_rotation)

        if icon is None:
            self.icon = crypy.ui.CryIcon(DEFAULT_ICON)
        else:
            self.icon = icon

        self.set_icon_size(size)
        self.rotation_speed = DEFAULT_ROTATION_SPEED

        self.setPixmap(None)

        self._state = False
        self._rotation = 0

    def set_icon_size(self, size=None):
        """
        Lock down the size of this widget.
        """
        if size is None:
            self._icon_size = DEFAULT_ICON_SIZE
        else:
            self._icon_size = size
        self.setMaximumHeight(self._icon_size)
        self.setMinimumHeight(self._icon_size)
        self.setMaximumWidth(self._icon_size)
        self.setMinimumWidth(self._icon_size)

    def set_busy(self):
        """Make the widget visable and start animating."""
        self.setVisible(True)
        self.anim_timer.start()

    def set_idle(self):
        """Make the animation stop."""
        self.setPixmap(None)
        self.anim_timer.stop()

    def hide(self):
        """Make the widget disappear so that parent layouts would collapse it."""
        self.set_idle()
        return QtWidgets.QLabel.hide(self)

    def _update_rotation(self):
        self._rotation = self._rotation + self.rotation_speed % 360
        pixmap = self.icon.pixmap(self._icon_size, self._icon_size)
        pixmap = pixmap.transformed(QtGui.QTransform().rotate(self._rotation),
                                    QtCore.Qt.SmoothTransformation)
        xoff = (pixmap.width() - self._icon_size) / 2
        yoff = (pixmap.height() - self._icon_size) / 2
        self.setPixmap(pixmap.copy(xoff, yoff, self._icon_size, self._icon_size))


if __name__ == '__main__':
    # pylint: disable=ungrouped-imports
    from crypy.ui.widgets import _example_runner
    _example_runner.run_widgets()
