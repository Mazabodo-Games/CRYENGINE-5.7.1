"""
Copyright 2001-2016 Crytek GmbH / Crytek Group. All rights reserved.
"""
import os

from CrySide import QtCore, QtGui
from crypy.ui.widgets import code_widgets
from crypy.util.five import STRING_TYPES

from console.shared import Executor


# : cap printing stuff at 128 kb
MAX_PRINT_SIZE = 2 ** 17
MAX_PRINT_SIZE_REACHED = 'Output > %s! Clamped to prevent slowdonws!'
pprint = None


# subclassing output widget so we can subscire to
# executor callbacks and turn on off command echoing
class ConsoleOutput(code_widgets.OutputWidget):

    def __init__(self, parent=None, register_standard_outputs=True):
        super(ConsoleOutput, self).__init__(parent, register_standard_outputs=register_standard_outputs)
        Executor().register_command_callback(self._command_callback)
        Executor().register_result_callback(self._result_callback)
        self._echo_commands = True
        self.set_line_wrap(False)

    def _command_callback(self, string):
        if self._echo_commands:
            self.print_info(string)
            self._scroll()

    def _result_callback(self, string):
        self.print_info(string)
        self._scroll()

    @QtCore.Slot(bool)
    def echo_commands(self, value):
        self._echo_commands = value

    def close(self):
        Executor().unregister_command_callback(self._command_callback)
        Executor().unregister_result_callback(self._result_callback)
        super(ConsoleOutput, self).close()

    def print_info(self, msg_obj, add_new_line=True):
        char_format = QtGui.QTextCharFormat()
        append_max_size_warn = False

        # prettyprint certain constructs
        # pylint: disable=protected-access
        if isinstance(msg_obj, STRING_TYPES):
            msg = msg_obj
        if isinstance(msg_obj, (tuple, list, set, dict)):
            msg = self._pprint(msg_obj)
        elif isinstance(msg_obj, os._Environ):
            msg = self._pprint(dict(msg_obj))
        elif str(msg_obj.__class__) in ('optparse.Values'):
            msg = self._pprint(dict(msg_obj.__dict__))
        else:
            msg = str(msg_obj)

        if len(msg) > MAX_PRINT_SIZE:
            msg = msg[:MAX_PRINT_SIZE]
            msg += '\n...'
            append_max_size_warn = True

        char_format.setFontWeight(QtGui.QFont.Bold)
        if add_new_line:
            msg += "\n"

        self._print_with_format(msg, char_format)

        if append_max_size_warn:
            import crypy.util.str
            self.write_warning(
                MAX_PRINT_SIZE_REACHED % crypy.util.str.human_size(MAX_PRINT_SIZE))

    @staticmethod
    def _pprint(msg_obj):
        global pprint
        if pprint is None:
            import pprint
        return pprint.pformat(msg_obj)
