"""
An Advanced PyCode CodeCompletionMode that extends the completion with the
stuff available in the currently active runtime.

Copyright 2001-2020 Crytek GmbH / Crytek Group. All rights reserved.
"""
import types
import inspect
import traceback

from CrySide import QtCore

import crypy.log
from pyqode.core.modes.code_completion import CodeCompletionMode
from console.shared import ConsoleSettings

log = crypy.log
ICON_CLASS = ['code-class', ':/pyqode_python_icons/rc/class.png']
ICON_FUNC = ['code-function', ':/pyqode_python_icons/rc/func.png']
ICON_FUNC_PRIVATE = ['code-function', ':/pyqode_python_icons/rc/func_priv.png']
ICON_FUNC_PROTECTED = ['code-function', ':/pyqode_python_icons/rc/func_prot.png']
ICON_NAMESPACE = ['code-context', ':/pyqode_python_icons/rc/namespace.png']
ICON_VAR = ['code-variable', ':/pyqode_python_icons/rc/var.png']
ICON_KEYWORD = ['quickopen', ':/pyqode_python_icons/rc/keyword.png']


def _icon_and_tooltip_from_type(name, value):
    if isinstance(value, (types.BuiltinMethodType, types.BuiltinFunctionType,
                          types.FunctionType)):
        if name.startswith("__"):
            return ICON_FUNC_PRIVATE, 'function private'
        elif name.startswith("_"):
            return ICON_FUNC_PROTECTED, 'function protected'
        else:
            return ICON_FUNC, 'function'
    elif isinstance(value, types.ClassType):
        return ICON_CLASS, 'Class'
    elif isinstance(value, types.ModuleType):
        return ICON_NAMESPACE, 'module'
    else:
        return ICON_VAR, 'variable'


class AdvancedCodeCompletionMode(CodeCompletionMode):

    def __init__(self):
        super(AdvancedCodeCompletionMode, self).__init__()

        if ConsoleSettings.enable_console_debug_log:
            log.setLevel(crypy.log.LOG_LEVEL_DEBUG)
        else:
            log.setLevel(crypy.log.LOG_LEVEL_INFO)

        # to be fillen with each results available call
        self._results = {}
        self._names = set()

    def _on_results_available(self, results):
        self._names.clear()
        self._results = {'': [], '_': [], '__': []}
        try:
            line, column, request_id = results[0]

            pre_cursor_txt = self._helper.line_text(line)[:column - len(self.completion_prefix)]
            # check for dot-completion
            dot_completion = pre_cursor_txt != '' and pre_cursor_txt[-1] == '.'

            for resultlist in results[1:]:
                for item in resultlist:
                    if not isinstance(item, dict):
                        continue
                    self._collect_result(item, dot_completion)

            if dot_completion:
                txt = pre_cursor_txt[:-1].lstrip()
                # get last word separated by space
                last_block = txt.rsplit('= ', 1)[-1]
                if last_block:
                    import __main__
                    words = last_block.split('.')
                    if words[0] in __main__.__dict__:
                        obj = __main__.__dict__[words[0]]
                        try:
                            for name, value in inspect.getmembers(obj):
                                if name not in self._names:
                                    icon, tt = _icon_and_tooltip_from_type(name, value)
                                    self._collect_result(
                                        {'name': name, 'icon': icon, 'tooltip': tt})
                        except Exception:
                            print(traceback.format_exc().strip())
        except IndexError:
            return

        self._last_request_id = request_id
        if line == self._last_cursor_line and column == self._last_cursor_column:
            if self.editor:
                def get_name_key(d):
                    return d.get('name', '')

                all_results = []
                # sort all items like public, private, protected
                for p in '', '_', '__':
                    these = self._results.get(p)
                    all_results.extend(sorted(these, key=get_name_key))
                    self._show_completions(all_results)
        else:
            log.debug('outdated request, dropping')

    def _add_results_from_main(self, results):
        pass

    def _show_popup(self, index=0):
        """
        Shows the popup at the specified index.
        :param index: index
        :return:
        """
        full_prefix = self._helper.word_under_cursor(select_whole_word=False).selectedText()
        if self._case_sensitive:
            self._completer.setCaseSensitivity(QtCore.Qt.CaseSensitive)
        else:
            self._completer.setCaseSensitivity(QtCore.Qt.CaseInsensitive)
        # set prefix
        self._completer.setCompletionPrefix(self.completion_prefix)
        cnt = self._completer.completionCount()
        selected = self._completer.currentCompletion()
        if (full_prefix == selected) and cnt == 1:
            log.debug('user already typed the only completion that we have')
            self._hide_popup()
        else:
            # show the completion list
            if self.editor.isVisible():
                if self._completer.widget() != self.editor:
                    self._completer.setWidget(self.editor)

                self._completer.complete(self._get_popup_rect())
                if self._completer.completionMode() != self._completer.UnfilteredPopupCompletion:
                    self._completer.popup().setCurrentIndex(
                        self._completer.completionModel().index(index, 0))

                else:
                    self._completer.popup().setCurrentIndex(self._completer.currentIndex())

                log.debug("popup shown: %r" % self._completer.popup().isVisible())
            else:
                log.debug('cannot show popup, editor is not visible')

    def _collect_result(self, entry, dot_completion=False):
        name = entry['name']
        if name in self._names:
            return

        if list(entry.keys()) == ['name']:
            # we do not want document words when we do dot-completion
            if dot_completion:
                return
            # otherwise let's make them a little more pretty
            else:
                entry['tooltip'] = 'Document word'
                entry['icon'] = ICON_KEYWORD

        for p in '__', '_':
            if entry['name'].startswith(p):
                self._results[p].append(entry)
                return
        self._results[''].append(entry)
