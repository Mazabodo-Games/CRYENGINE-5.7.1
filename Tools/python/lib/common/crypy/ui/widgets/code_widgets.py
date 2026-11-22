"""
Widgets with monospaced font to display code, log events and such.

Copyright 2001-2016 Crytek GmbH / Crytek Group. All rights reserved.
"""
from threading import Lock

import crypy.log
from CrySide import QtCore, QtGui, QtWidgets
from crypy.ui.stylemanager import StyleManager
from crypy.util.five import STRING_TYPES


class CodeField(QtWidgets.QTextEdit):
    """
    Simple QTextEdit that's just styled with a monospace font.
    """
    def __init__(self, *args, **kwargs):
        super(CodeField, self).__init__(*args, **kwargs)

    def set_line_wrap(self, state):
        """
        Turns on or off the automatic line break or "text wrapping".

        :param bool state: True means "DO wrap" and False: don't.
        :rtype: QtWidgets.QTextEdit.LineWrapMode
        """
        mode = [QtWidgets.QTextEdit.NoWrap, QtWidgets.QTextEdit.WidgetWidth][state]
        self.setLineWrapMode(mode)
        return mode


class OutputWidget(CodeField):
    """
    Widget to display text output information in thread safe manner.
    By default it also displays standard output and standard error.
    """

    def __init__(self, parent=None, register_standard_outputs=True):
        """
        By default widget hooks up to standard output and error
        and displays as a content. This can be changed on initialization
        by specifying setting `register_standard_outputs=False`.

        :param QtWidgets.QWidget parent: potential parent object
        :param bool register_standard_outputs: Marks if hook to standard
            output and error should be skipped.
        """
        super(OutputWidget, self).__init__(parent)
        from crypy.common import output_redirector, initialize_invoker

        self._lock = Lock()
        self._register_standard_outputs = register_standard_outputs
        initialize_invoker()

        if self._register_standard_outputs:
            output_redirector.register_out(self.write)
            output_redirector.register_err(self.write_error)

        self.setReadOnly(True)
        self.destroyed.connect(self.unregister_outputs)
        self._user_scrolled = False

    def _scroll(self, value_before=None):
        # scrolling to last location if user scrolled away from bottom
        if value_before is not None and self._user_scrolled:
            self.verticalScrollBar().setValue(value_before)
        else:
            self.verticalScrollBar().setValue(self.verticalScrollBar().maximum())
            self.horizontalScrollBar().setValue(self.horizontalScrollBar().minimum())

    @QtCore.Slot()
    def clear(self):
        """
        Clear window content
        """
        QtWidgets.QTextEdit.clear(self)

    def close(self):
        """
        Overridden function for closing the widget.
        """
        if self._register_standard_outputs:
            self.unregister_outputs()
        super(OutputWidget, self).close()

    def write_error(self, msg):
        """
        Prints an error in the widget

        :param str msg: Message to print
        """
        self.write(msg, level=crypy.log.LOG_LEVEL_ERROR)

    def write_warning(self, msg):
        """
        Prints an error in the widget

        :param str msg: Message to print
        """
        self.write(msg, level=crypy.log.LOG_LEVEL_WARNING)

    def write(self, msg, level=crypy.log.LOG_LEVEL_INFO):
        """
        Prints a message in the widget.

        :param str msg: Message to print.
        :param int level: Logging level value to determine format of message.
        """
        from crypy.common import invoke_in_main_thread
        self._lock.acquire()
        invoke_in_main_thread(self._write, msg, level)
        self._lock.release()

    def _write(self, msg, level):
        char_format = QtGui.QTextCharFormat()
        if level < crypy.log.LOG_LEVEL_WARNING:
            try:
                char_format.setForeground(StyleManager().active_style.alert_color_neutral)
            except AttributeError:
                char_format.setForeground(QtGui.QColor("#222222"))
        elif crypy.log.LOG_LEVEL_WARNING <= level < crypy.log.LOG_LEVEL_ERROR:
            try:
                char_format.setForeground(StyleManager().active_style.alert_color_warning)
            except AttributeError:
                char_format.setForeground(QtGui.QColor("#FFFF00"))
        elif level >= crypy.log.LOG_LEVEL_ERROR:
            try:
                char_format.setForeground(StyleManager().active_style.alert_color_error)
            except AttributeError:
                char_format.setForeground(QtGui.QColor("#FF0000"))

        value_before = self.verticalScrollBar().value()
        self._print_with_format(msg, char_format)
        self._scroll(value_before)

    def _print_with_format(self, msg, format_):
        self.moveCursor(QtGui.QTextCursor.End)
        self.setCurrentCharFormat(format_)

        if isinstance(msg, STRING_TYPES):
            try:
                self.insertPlainText(msg.decode('utf-8'))
            except AttributeError:
                self.insertPlainText(msg)
            except UnicodeDecodeError:
                self.insertPlainText(msg.decode('latin-1'))
        else:
            self.insertPlainText(msg)

    def unregister_outputs(self):
        from crypy.common import output_redirector
        output_redirector.unregister_out(self.write)
        output_redirector.unregister_err(self.write_error)

    def wheelEvent(self, event):
        if self.verticalScrollBar().value() != self.verticalScrollBar().maximum():
            self._user_scrolled = True
        else:
            self._user_scrolled = False
        return CodeField.wheelEvent(self, event)


class LogDisplay(CodeField):
    """
    Derivative of CodeField designed for time-stamped displaying a log of some sort.
    """

    def __init__(self, parent=None):
        """
        Text is read-only, with no wrapping, and it scrolls down automatically when the contents is changed.
        :param parent: The Parent widget.
        :type parent: QtWidgets.QWidget
        """
        super(LogDisplay, self).__init__(parent)
        self.setReadOnly(True)
        self.textChanged.connect(self._on_text_changed)

    def log(self, msg):
        """
        Write a message to this log display.

        :param msg: Message to write.
        """
        date_time = QtCore.QDateTime.currentDateTimeUtc().toString("hh:mm:ss")
        self.append(date_time + ": " + str(msg))

    def log_error(self, msg):
        """
        Write an error to this log display.
        Message will be colored with the current style's error color.

        :param msg: Message to write.
        """
        error_color = StyleManager().active_style.alert_color_error.name()
        self.log("<font color=\"" + error_color + "\">Error: " + str(msg) + "</font>")

    def log_warning(self, msg):
        """
        Write a warning to this log display.
        Message will be colored with the current style's warning color.

        :param msg: Message to write.
        """
        warning_color = StyleManager().active_style.alert_color_warning.name()
        self.log("<font color=\"" + warning_color + "\">Warning: " + str(msg) + "</font>")

    def _on_text_changed(self):
        self.verticalScrollBar().setValue(self.verticalScrollBar().maximum())
        # Make sure to process events after text has changed, so this gets shown right away.
        QtWidgets.QApplication.instance().processEvents()


class SnippetField(QtWidgets.QPlainTextEdit):
    """
    A self-resizing text field for monospace code snippets.
    """

    def __init__(self, *args, **kwargs):
        super(SnippetField, self).__init__(*args, **kwargs)

        self.blockCountChanged.connect(self._blockHeightCheck)
        self.line_height = self.cursorRect().height() - 1
        self._max_lines_visible = None
        self._min_lines_visible = 1
        self.extra_height = 13

        self.setWordWrapMode(QtGui.QTextOption.NoWrap)
        self.setVerticalScrollBarPolicy(QtCore.Qt.ScrollBarAlwaysOff)
        self.setHorizontalScrollBarPolicy(QtCore.Qt.ScrollBarAlwaysOff)
        self._blockHeightCheck(1)

        sizePolicy = QtWidgets.QSizePolicy(QtWidgets.QSizePolicy.Expanding, QtWidgets.QSizePolicy.Maximum)
        sizePolicy.setHorizontalStretch(0)
        sizePolicy.setVerticalStretch(0)
        sizePolicy.setHeightForWidth(self.sizePolicy().hasHeightForWidth())
        self.setSizePolicy(sizePolicy)

    @property
    def max_lines_visible(self):
        return self._max_lines_visible

    @max_lines_visible.setter
    def max_lines_visible(self, value):
        self._max_lines_visible = value
        self._blockHeightCheck()

    @property
    def min_lines_visible(self):
        return self._min_lines_visible

    @min_lines_visible.setter
    def min_lines_visible(self, value):
        self._min_lines_visible = value
        self._blockHeightCheck()

    def _blockHeightCheck(self, num_blocks=None):
        if num_blocks is None:
            num_blocks = self.blockCount()

        if self.max_lines_visible is not None:
            if num_blocks > self.max_lines_visible:
                self.setVerticalScrollBarPolicy(QtCore.Qt.ScrollBarAsNeeded)
            else:
                self.setVerticalScrollBarPolicy(QtCore.Qt.ScrollBarAlwaysOff)
            num_blocks = min(num_blocks, self.max_lines_visible)

        num_blocks = max(num_blocks, self.min_lines_visible)

        h = (self.line_height * num_blocks) + self.extra_height
        self.setMaximumHeight(h)
        self.setMinimumHeight(h)

    def set_text(self, text):
        self.setPlainText(text)


if __name__ == '__main__':
    import crypy.paths
    crypy.paths.add_to_sys_path(crypy.paths.get_python_apps('Examples'))
    from widgets.code_widgets_example import CodeWidgetsExample
    CodeWidgetsExample.run_standalone()
