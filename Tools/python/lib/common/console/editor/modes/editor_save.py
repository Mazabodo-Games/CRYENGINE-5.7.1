"""
Copyright 2001-2016 Crytek GmbH / Crytek Group. All rights reserved.
"""

from pyqode.core.api.mode import Mode


class EditorSave(Mode):

    def __init__(self, target_name):
        super(EditorSave, self).__init__()
        self._file_name = target_name

    @property
    def file_name(self):
        return self._file_name

    @file_name.setter
    def file_name(self, value):
        self._file_name = value

    def on_state_changed(self, state):
        if state:
            self.editor.textChanged.connect(self._on_text_changed)
        else:
            self.editor.textChanged.disconnect(self._on_text_changed)

    def _on_text_changed(self):
        if not self.file_name:
            return
        with open(self.file_name, 'w') as f:
            f.write(self.editor.toPlainText().encode('utf-8'))
