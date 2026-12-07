"""
A little QTabWidget spinoff to have better control over:
* locking tabs
* setting icons
* catching double/middle clicks

Copyright 2001-2018 Crytek GmbH / Crytek Group. All rights reserved.
"""
from CrySide import QtWidgets, QtCore


class TabControl(QtWidgets.QTabWidget):
    tab_removed = QtCore.Signal(QtWidgets.QWidget)
    tab_close_requested = QtCore.Signal(QtWidgets.QWidget)

    def __init__(self, parent):
        super(TabControl, self).__init__(parent)
        self._tab_bar = _TabBar(self)
        self.setTabBar(self._tab_bar)
        self._locked_widgets = []

        self.tabCloseRequested.connect(self._on_request_tab_close)
        self._tab_bar.middle_button_clicked.connect(self._on_request_tab_close)
        self._standard_close = True

    def disable_standard_close(self):
        self._standard_close = False

    def enable_standard_close(self):
        self._standard_close = True

    def _on_request_tab_close(self, tab_index):
        widget = self.widget(tab_index)
        self.tab_close_requested.emit(widget)
        if self._standard_close:
            self.close_tab(tab_index)

    def lock_widget(self, widget):
        """
        Makes the tab of given index un-closable also removing the x-button.
        """
        self._tab_bar
        index = self.indexOf(widget)
        self.lock_index(index)

    def lock_index(self, index):
        """
        Makes the tab of given widget un-closable also removing the x-button.
        """
        widget = self.widget(index)
        if widget in self._locked_widgets:
            return

        self._locked_widgets.append(widget)
        self._tab_bar.hide_x(index)

    def unlock_widget(self, widget):
        if widget in self._locked_widgets:
            self._locked_widgets.remove(widget)
            index = self.indexOf(widget)
            self._tab_bar.show_x(index)

    def set_widget_icon(self, widget, icon):
        """
        Makes it possible to set an icon after the tab has been created already.
        Simple: You dont do it on the tab widget but on the tab BAR! m(

        :param QWidget widget:
        :param QIcon icon:
        """
        index = self.indexOf(widget)
        self._tab_bar.setTabIcon(index, icon)

    def set_index_icon(self, index, icon):
        """
        Makes it possible to set an icon after the tab has been created already.
        Simple: You dont do it on the tab widget but on the tab BAR! m(

        :param QWidget widget:
        :param QIcon icon:
        """
        self._tab_bar.setTabIcon(index, icon)

    def close_tab(self, which_tab=None):
        """
        Proper close tab handling.

        Preventing closing locked tabs and re-setting current tab.
        """
        if which_tab is None:
            tab_index = self.currentIndex()
            widget = self.widget(tab_index)
        elif isinstance(which_tab, int):
            tab_index = which_tab
            widget = self.widget(which_tab)
        elif isinstance(which_tab, QtWidgets.QWidget):
            tab_index = self.indexOf(which_tab)
            widget = which_tab
        else:
            raise TypeError('What is "%s"?! close_tab needs an int or '
                            'widget!' % which_tab)

        if widget in self._locked_widgets:
            return

        self.removeTab(tab_index)
        self.tab_removed.emit(widget)
        self.setCurrentIndex(tab_index - 1)

    def get_label(self, widget):
        """
        Convenience label getter that works with widget instead of index.

        :param QWidget widget: Child widget to get the tab label from.
        :rtype: str
        """
        index = self.indexOf(widget)
        return self.tabText(index)

    def set_label(self, widget, text):
        """
        Convenience label setter that works with widget instead of index.

        :param QWidget widget: Child widget to get the tab label from.
        :param str text: Text to set the widgets tab label to.
        """
        index = self.indexOf(widget)
        self.setTabText(index, text)

    def add_locked(self, widget, text):
        index = self.addTab(widget, text)
        self.lock_index(index)
        return index


class _TabBar(QtWidgets.QTabBar):
    middle_button_clicked = QtCore.Signal(int)
    double_clicked = QtCore.Signal(int)

    def __init__(self, parent):
        super(_TabBar, self).__init__(parent)
        self.setTabsClosable(True)

    def mousePressEvent(self, event):
        if event.button() == QtCore.Qt.MiddleButton:
            tab_index = self.tabAt(event.pos())
            self.middle_button_clicked.emit(tab_index)

        return super(_TabBar, self).mousePressEvent(event)

    def mouseDoubleClickEvent(self, event):
        if event.button() == QtCore.Qt.LeftButton:
            tab_index = self.tabAt(event.pos())
            self.double_clicked.emit(tab_index)

    def hide_x(self, index):
        """Hides the close Button on the tab with the given index."""
        self.setTabButton(index, QtWidgets.QTabBar.ButtonPosition.RightSide, None)


if __name__ == '__main__':
    import crypy.paths
    crypy.paths.add_to_sys_path(crypy.paths.get_python_apps('Examples', 'widgets'))
    import tab_control_example
    tab_control_example.Example.run_standalone()
