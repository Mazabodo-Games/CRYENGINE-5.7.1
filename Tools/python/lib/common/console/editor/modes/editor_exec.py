"""
Copyright 2001-2016 Crytek GmbH / Crytek Group. All rights reserved.
"""

from CrySide import QtCore
from pyqode.core.api.mode import Mode


class EditorExec(Mode):

    def __init__(self):
        super(EditorExec, self).__init__()

    def on_state_changed(self, state):
        if state:
            self.editor.key_pressed.connect(self._on_key_released)
        else:
            self.editor.key_pressed.disconnect(self._on_key_released)

    def _on_key_released(self, event):
        if event.key() == QtCore.Qt.Key_Enter:
            # enter pressed, so we can procced form this point
            self.editor.actionExecuteLine.trigger()
            event.setAccepted(True)
        return
