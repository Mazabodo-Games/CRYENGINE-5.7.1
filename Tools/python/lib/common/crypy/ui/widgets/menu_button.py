"""
Button widgets with a menu that's re-build on clicked.

You simply promote a QPushButton or QToolButton in Designer to MenuButton or MenuToolButton and
in your ui code connect menu_requested to some menu build function which may look like this:
Note that **menu** is passed into it!::

    def some_func(self, menu):
        menu.addAction(QtWidgets.QAction('browse ...', self, triggered=self.some_other_func))
        for x in some_list:
            menu.addAction(QtWidgets.QAction(x, self, triggered=partial(self.update_x, x)))

The menu is already created and it's cleared before your build function is called and after that
it's shown at the cursor position.
All so that the menu build function can be as small as possible.

Copyright 2001-2020 Crytek GmbH / Crytek Group. All rights reserved.
"""
from CrySide import QtWidgets, QtGui, QtCore


def add_note(menu, *args, **kwargs):
    """Add an action and make it disabled right away. Function style."""
    action = menu.addAction(*args, **kwargs)
    action.setEnabled(False)
    return action


class CryMenu(QtWidgets.QMenu):
    """A slightly tweaked QMenu."""
    def __init__(self, parent=None):
        super(CryMenu, self).__init__(parent)
        self._discarded = False

    def add_note(self, *args, **kwargs):
        """Add an action and make it disabled right away."""
        return add_note(self, *args, **kwargs)

    def discard(self):
        self._discarded = True

    def clear(self):
        self._discarded = False
        super(CryMenu, self).clear()


class MenuMixIn(object):
    """To be added to some clickable widgets."""
    def __init__(self):
        self.button_menu = CryMenu(self)
        self.clicked.connect(self._build_menu)

        # to safely remove the hover state from the button after press
        self.button_menu.aboutToHide.connect(self.update)
        self.always_rebuild = True
        self._was_built = False
        self._discarded = False

    def _build_menu(self):
        if self.always_rebuild or not self._was_built:
            self.button_menu.clear()
            self.menu_requested.emit(self.button_menu)
            if self.button_menu._discarded:
                return

        if self.button_menu.isEmpty():
            # Empty Menu is weird! Add a reminder in case:
            action = self.button_menu.add_note(
                'Empty Menu! Connect to menu_requested Signal!')
        else:
            self._was_built = True

        self.button_menu.popup(QtGui.QCursor.pos())

    def set_menu_build_func(self, this):
        """Connect a function to the menu_requested Signal.
        TODO: remove all set_menu_build_func calls, refactor all usages to connect to Signal directly.
        """
        self.menu_requested.connect(this)

    def discard(self):
        """
        Skip building the menu during menu build.
        """
        self._discarded = True


class MenuButton(QtWidgets.QPushButton, MenuMixIn):
    menu_requested = QtCore.Signal(QtWidgets.QMenu)

    def __init__(self, *args, **kwargs):
        super(MenuButton, self).__init__(*args, **kwargs)
        MenuMixIn.__init__(self)


class MenuToolButton(QtWidgets.QToolButton, MenuMixIn):
    menu_requested = QtCore.Signal(QtWidgets.QMenu)

    def __init__(self, *args, **kwargs):
        super(MenuToolButton, self).__init__(*args, **kwargs)
        MenuMixIn.__init__(self)

    def set_icon_pointer_down(self):
        from crypy.ui import CryIcon
        self.setIcon(CryIcon("icons:General/Pointer_Down.ico"))


if __name__ == '__main__':
    # pylint: disable=ungrouped-imports
    from crypy.ui.widgets import _example_runner
    _example_runner.run_widgets('menu_buttons_example')
