"""
Copyright 2001-2019 Crytek GmbH / Crytek Group. All rights reserved.
"""
import crypy.util.str

from CrySide import QtWidgets, QtGui
from crypy.ui.widgets.code_widgets import SnippetField


COLOR_FROM = 'red'
COLOR_TO = 'lightgreen'


class TextDiffField(QtWidgets.QWidget):
    def __init__(self, parent=None, top_label='',
                 from_label='From:', to_label='To:'):
        super(TextDiffField, self).__init__(parent)
        self._text_one = ''
        self._text_two = ''
        self._top_label = top_label
        self._from_label = from_label
        self._to_label = to_label

        self.form_layout = QtWidgets.QFormLayout(self)
        self.form_layout.setContentsMargins(0, 0, 0, 0)
        self.top_label = QtWidgets.QLabel(self)
        self.form_layout.addRow(self.top_label)
        self.set_top_label(self._top_label)

        self.from_label = QtWidgets.QLabel(self._from_label, self)
        self.from_field = SnippetField(self)
        self.from_field.setReadOnly(True)
        self.to_label = QtWidgets.QLabel(self._to_label, self)
        self.to_field = SnippetField(self)
        self.to_field.setReadOnly(True)
        self.form_layout.addRow(self.from_label, self.from_field)
        self.form_layout.addRow(self.to_label, self.to_field)

        from_scrollbar = self.from_field.verticalScrollBar()
        to_scrollbar = self.to_field.verticalScrollBar()
        from_scrollbar.valueChanged.connect(to_scrollbar.setValue)
        to_scrollbar.valueChanged.connect(from_scrollbar.setValue)

        self._formats = []
        for color in (None, COLOR_FROM, COLOR_TO):
            this_format = QtGui.QTextCharFormat()
            if color:
                this_format.setForeground(QtGui.QColor(color))
            self._formats.append(this_format)
        self.max_lines_visible = 5

    def set_top_label(self, text):
        self._top_label = text
        if text:
            self.top_label.setText(text)
            self.top_label.setVisible(True)
        else:
            self.top_label.hide()

    def set_texts(self, text_one, text_two):
        self._text_one = text_one
        self._text_two = text_two
        self.show_diff()

    def show_diff(self):
        seq_a, seq_b = crypy.util.str.get_diff_sequences(
            self._text_one, self._text_two)

        for sequence, field, field_format in (
                (seq_a, self.from_field, self._formats[1]),
                (seq_b, self.to_field, self._formats[2])):
            field.clear()
            for is_changed, chunk in sequence:
                if is_changed:
                    if not chunk.strip():
                        chunk = chunk.replace(' ', '_')
                    field.setCurrentCharFormat(field_format)
                else:
                    field.setCurrentCharFormat(self._formats[0])
                field.insertPlainText(chunk)

    @property
    def max_lines_visible(self):
        return self.from_field.max_lines_visible

    @max_lines_visible.setter
    def max_lines_visible(self, value):
        self.from_field.max_lines_visible = value
        self.to_field.max_lines_visible = value


if __name__ == '__main__':
    import crypy.paths
    crypy.paths.add_to_sys_path(crypy.paths.get_python_apps('Examples', 'widgets'))
    import text_diff_example
    text_diff_example.Example.run_standalone()
