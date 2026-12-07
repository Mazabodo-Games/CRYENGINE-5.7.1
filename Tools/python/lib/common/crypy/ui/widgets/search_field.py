"""
Copyright 2001-2017 Crytek GmbH / Crytek Group. All rights reserved.
"""
from CrySide import QtWidgets, QtCore
from crypy.ui import CryIcon
from crypy.ui.widgets.menu_button import MenuToolButton


class SearchField(QtWidgets.QWidget):
    changed = QtCore.Signal(unicode)
    resetted = QtCore.Signal()

    def __init__(self, parent):
        super(SearchField, self).__init__(parent)
        self._layout = QtWidgets.QHBoxLayout(self)
        self._layout.setSpacing(0)
        self._layout.setContentsMargins(0, 0, 0, 0)
        self._line_field = QtWidgets.QLineEdit(self)
        self._line_field.setPlaceholderText('Search')
        self._line_field.textChanged.connect(self._on_text_change)
        self._layout.addWidget(self._line_field)
        self._x_button = QtWidgets.QToolButton()
        self._x_button.setIcon(CryIcon("icons:Window/Window_Close.ico"))
        self._x_button.setIconSize(QtCore.QSize(16, 16))
        self._x_button.setVisible(False)
        self._x_button.clicked.connect(self.reset_search)
        self._layout.addWidget(self._x_button)
        self._menu_tool_button = None

    def setText(self, text):
        self._line_field.setText(text)

    def text(self):
        return self._line_field.text()

    def reset_search(self):
        self.resetted.emit()
        self._line_field.setText('')

    def _on_text_change(self, text=None):
        if text is None:
            text = self._line_field.text()
        self._x_button.setVisible(text != '')
        self.changed.emit(text)

    def add_menu_button(self, build_menu_func=None, always_rebuild=True):
        """
        Builds a MenuToolButton and adds it to the top layout.

        :param function build_menu_func: A function object called on button press.
            will be passed a menu object popping up under cursor eventually.
        :param bool always_rebuild: To always call the build_menu_func or just
            once and then just popup the already built menu.
        """
        if build_menu_func is None:
            raise RuntimeError('add_menu_button needs a build_menu_func passed!')

        mtb = MenuToolButton(self)
        mtb.always_rebuild = always_rebuild
        mtb.setIcon(CryIcon('icons:General/Pointer_Down.ico'))
        mtb.setIconSize(QtCore.QSize(16, 16))
        mtb.set_menu_build_func(build_menu_func)

        self._menu_tool_button = mtb
        self._layout.addWidget(self._menu_tool_button)

    def remove_menu_button(self):
        """
        Removes the MenuToolButton from the layout.
        """
        if self._menu_tool_button is None:
            return
        self._menu_tool_button.deleteLater()
        self._menu_tool_button = None

    def setPlaceholderText(self, text):
        self._line_field.setPlaceholderText(text)

    # to show a more useful widget in QDesigner
    _designer_scratchpad_class = QtWidgets.QLineEdit


if __name__ == '__main__':
    import crypy.paths
    crypy.paths.add_to_sys_path(crypy.paths.get_python_apps('Examples', 'widgets'))
    import search_field_example
    search_field_example.SearchFieldExample.run_standalone()
