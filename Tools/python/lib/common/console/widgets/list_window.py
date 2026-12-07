"""
Window classes to show list of opened files/buffers

Copyright 2001-2016 Crytek GmbH / Crytek Group. All rights reserved.
"""
from CrySide import QtWidgets
from console.shared import BufferType


class ListWindowItem(QtWidgets.QListWidgetItem):

    def __init__(self, name, guid, *args, **kwargs):
        super(ListWindowItem, self).__init__(name, *args, **kwargs)
        self._guid = guid

    @property
    def guid(self):
        return self._guid


class ListWindow(QtWidgets.QListWidget):
    # co od te tridy potrebuju, vicemene dostat message o tom ze nejaky fajl, pribyl a nebo ubyl a podle toho ho pridat/ubrat ze seznamu
    # plus by to melo umet jeste on doubleclick aktivovat to okno v text editoru

    def __init__(self, text_editor, parent=None):
        super(ListWindow, self).__init__(parent)
        self.setSortingEnabled(True)
        self._textEditor = text_editor
        self._textEditor.tab_closed.connect(self._on_tab_closed)
        self._textEditor.editor_created.connect(self._on_editor_created)
        self._textEditor.tab_renamed.connect(self._on_editor_renamed)
        self.itemDoubleClicked.connect(self._on_item_doublecliked)

        # go trough existing tabs and create items for them
        for x in range(self._textEditor.count() - 1):
            w = self._textEditor.widget(x)
            self._on_editor_created(w)

    def _on_tab_closed(self, widget):
        for x in range(self.count()):
            widgetitem = self.item(x)
            if widget.guid == widgetitem.guid:
                self.removeItemWidget(widgetitem)
                self.takeItem(x)
                break

    def _on_editor_created(self, widget):
        if not self._isAllowed(widget):
            return

        new_item = ListWindowItem(
            widget.parent_tab_widget.tabText(widget.parent_tab_widget.indexOf(widget)),
            widget.guid)
        self.addItem(new_item)

    def _on_editor_renamed(self, widget, new_name):
        for x in range(self.count()):
            widgetitem = self.item(x)
            if widget.guid == widgetitem.guid:
                widgetitem.setText(new_name)
                break

    def _isAllowed(self, widget):
        raise NotImplementedError

    def _on_item_doublecliked(self, widgetitem):
        for x in range(self._textEditor.count() - 1):
            widget = self._textEditor.widget(x)
            if widget.guid == widgetitem.guid:
                self._textEditor.setCurrentIndex(x)
                break


class BufferList(ListWindow):

    def _isAllowed(self, widget):
        return widget.type == BufferType.Buffer


class FileList(ListWindow):

    def _isAllowed(self, widget):
        return widget.type == BufferType.File
