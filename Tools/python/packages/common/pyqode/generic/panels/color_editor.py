# -*- coding: utf-8 -*-
"""
Contains the quick documentation panel
"""
from pyqode.core import icons
from pyqode.qt import QtCore, QtWidgets
from pyqode.core.api import Panel, TextHelper
# from pyqode.python.backend.workers import quick_doc
from pyqode.generic.backend.workers import scss_extract_colors


class ColorButton(QtWidgets.QPushButton):

    @property
    def data(self):
        return self._data

    @data.setter
    def data(self, value):
        self._data = value
        self.set_color(self.get_qcolor())

    def set_color(self, col):
        if col.isValid():
            self.setStyleSheet("QWidget { background-color: %s }" % col.name())
            self._color = col

    def get_qcolor(self):
        newColor = QtWidgets.QColor()
        if self.data['type'] == "#":
            newColor.setNamedColor(self.data['color'])
        else:
            components = [255, 255, 255, 255]
            act = 0
            for x in self.data['values']:
                components[act] = x
                act += 1
            if self.data['type'] == "rgb(" or self.data['type'] == "rgba(":
                newColor.setRgb(components[0], components[1], components[2], components[3])
            elif self.data['type'] == "hsv(" or self.data['type'] == "hsva(":
                newColor.setHsv(components[0], components[1], components[2], components[3])

        return newColor

    def has_alfa(self):
         return self.data['type'] == "rgba(" or self.data['type'] == "hsva("

    def get_color_string(self):
        if self.data['type'] == "#":
            return self._color.name()

        elif self.data['type'] == "rgb(":
            return "rgb(%i, %i, %i)" % (self._color.red(), self._color.green(), self._color.blue())
        elif self.data['type'] == "rgba(":
            return "rgba(%i, %i, %i, %i)" % (self._color.red(), self._color.green(), self._color.blue(), self._color.alpha())
        elif self.data['type'] == "hsv(":
            return "hsv(%i, %i, %i)" % (self._color.hue(), self._color.saturation(), self._color.value())
        elif self.data['type'] == "hsva(":
            return "hsva(%i, %i, %i, %i)" % (self._color.hue(), self._color.saturation(), self._color.value(), self._color.alpha())

    def __init__(self, *args, **kwargs):
        super(ColorButton, self).__init__(*args, **kwargs)
        self._data = None
        self._color = QtWidgets.QColor()


class ColorEditorPanel(Panel):
    """ Shows the python documentation for the word under the text cursor.

    This panel quickly shows the documentation of the symbol under
    cursor.
    """
    _KEYS = ['panelBackground', 'background', 'panelForeground',
             'panelHighlight']

    def __init__(self):
        super(ColorEditorPanel, self).__init__(dynamic=True)
        # layouts
        self.layout = QtWidgets.QHBoxLayout()
        self.setLayout(self.layout)
        self.buttons = []
        # child_layout = QtWidgets.QVBoxLayout()

        # A QTextEdit to show the doc
        # self.text_edit = QtWidgets.QTextEdit()
        # self.text_edit.setReadOnly(True)
        # self.text_edit.setAcceptRichText(True)
        # layout.addWidget(self.text_edit)

        # A QPushButton (inside a child layout for a better alignment)
        # to close the panel
        # self.bt_close = QtWidgets.QPushButton()
        # self.bt_close.setIcon(icons.icon(
        #    'window-close', ':/pyqode-icons/rc/close.png', 'fa.close'))
        # self.bt_close.setIconSize(QtCore.QSize(16, 16))
        # self.bt_close.clicked.connect(self.hide)
        # child_layout.addWidget(self.bt_close)
        # child_layout.addStretch()
        # layout.addLayout(child_layout)

    def on_install(self, editor):
        super(ColorEditorPanel, self).on_install(editor)
        self.setVisible(False)

    def on_state_changed(self, state):
        super(ColorEditorPanel, self).on_state_changed(state)
        if state:
            self.editor.cursorPositionChanged.connect(self._on_get_color)
        else:
            self.editor.cursorPositionChanged.disconnect(
                self._on_get_color)

    def _on_get_color(self):
        # need tu scan current row  for present colors, could be probably cool to just add all colors from current row
        current_line = self.editor.textCursor().block().text()
        request_data = {'code' : current_line , 'line' : self.editor.textCursor().blockNumber()}
        self.editor.backend.send_request(
            scss_extract_colors, request_data, on_receive=self._on_results_available)
        i = 8

    def _on_btn_click(self):
        current_button = self.sender()

        col_dlg = QtWidgets.QColorDialog(current_button.get_qcolor())
        col_dlg.blockSignals(True)
        col_dlg.currentColorChanged.connect(current_button.set_color)
        if current_button.has_alfa():
            col_dlg.setOption(QtWidgets.QColorDialog.ColorDialogOption.ShowAlphaChannel, True)
        col_dlg.blockSignals(False)
        col_dlg.exec_()

        if col_dlg.selectedColor().isValid():
            current_color = col_dlg.selectedColor().name()
            current_button.setStyleSheet("QWidget { background-color: %s }" % col_dlg.selectedColor().name())
            # need to change the actual text.
            curs = self.editor.textCursor()
            pos = curs.block().position() + current_button.data['column_start']
            pos_end = pos + (current_button.data['column_end'] - current_button.data['column_start'])
            curs.setPosition(pos)
            curs.setPosition(pos_end, QtWidgets.QTextCursor.KeepAnchor)
           # curs.removeSelectedText()
            # curs.setPosition(pos)
            curs.insertText(current_button.get_color_string())

    def _on_results_available(self, results):
        self.setVisible(False)
        for btn in self.buttons:
            btn.hide()
            self.layout.removeWidget(btn)
            del btn

        self.buttons = []

        for color in results['colors']:
            btn = ColorButton('Color')
            btn.data = color
            btn.clicked.connect(self._on_btn_click)
            self.buttons.append(btn)
            self.layout.addWidget(btn)

        self.editor.panels.refresh()
        self.setVisible(len(results['colors']))
