"""
QSplitter re-implementation which waits a moment to post about a change
via the signal `sizes_changed`.

Why? QSplitter only has 1 signal to indicate a change! And it fires per pixel!
Hooking into mouseReleaseEvent somehow does not work. Probably one would need
to reimplement QSplitterHandle to fix that. Well. This was a little easier.

Copyright 2001-2019 Crytek GmbH / Crytek Group. All rights reserved.
"""
from CrySide import QtWidgets, QtCore


CHANGE_SIGNAL_TIMEOUT = 1000


class Splitter(QtWidgets.QSplitter):
    sizes_changed = QtCore.Signal(tuple)

    def __init__(self, parent):
        super(Splitter, self).__init__(parent)
        self.splitterMoved.connect(self._on_splitter_move)

        self._resize_timer = QtCore.QTimer()
        self._resize_timer.setInterval(CHANGE_SIGNAL_TIMEOUT)
        self._resize_timer.timeout.connect(self._post_sizes)

    def _on_splitter_move(self):
        self._resize_timer.start()

    def _post_sizes(self):
        self._resize_timer.stop()
        self.sizes_changed.emit(self.sizes())


if __name__ == '__main__':
    import crypy.paths
    crypy.paths.add_to_sys_path(crypy.paths.get_python_apps('Examples', 'widgets'))
    import splitter_example
    splitter_example.show()
