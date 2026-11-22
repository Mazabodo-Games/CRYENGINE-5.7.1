"""
Copyright 2001-2016 Crytek GmbH / Crytek Group. All rights reserved.
"""
import os
import sys
import traceback
from functools import partial
from cStringIO import StringIO

from CrySide import QtCore, QtGui, QtWidgets
from chunkfile import load_chunk_file, view_chunk

from crypy.ui import ToolWindow, CryIcon
import crypy.settings
from crypy import log
from crypy.common.decorators import classproperty


toolname = 'chunkExplorer'
crytypes = 'i_caf caf cga cgf skin chr anm'.split()
thispath = os.path.dirname(os.path.abspath(__file__))


class Settings(crypy.settings.SettingsClass):
    splitter_prefs = []
    last_path = ''


class ChunkExplorer(ToolWindow):

    def __init__(self):
        super(ChunkExplorer, self).__init__()
        self.setup_ui()
        self.loaderror = False
        self.file_path = Settings.last_path

        if len(sys.argv) > 1:
            input_path = sys.argv[1].strip()
            if input_path:
                # wait a moment. So a message would pop up in front of the tool directly and be styled already
                QtCore.QTimer(self).singleShot(250, partial(self.open_file, input_path))

    def setup_ui(self):
        self._ui = ChunkExplorer_UI(self.centralWidget())
        self.ui.treeWidget.itemSelectionChanged.connect(self.item_selected)

        self._action_open = QtWidgets.QAction(CryIcon("icons:General/Folder.ico"), '&Open File', self, shortcut='Ctrl+O', triggered=self.open_file)
        self.menuBar().file_menu.addAction(self._action_open)

        if Settings.splitter_prefs:
            self.ui.splitter.setSizes(Settings.splitter_prefs)

        self.setAcceptDrops(True)

    def open_file(self, file_path=None):
        if file_path is None:
            file_path = QtWidgets.QFileDialog.getOpenFileName(
                self, dir=self.file_path,
                filter='CryEngine Files (%s)' % ' '.join(['*.%s' % t for t in crytypes]))

            file_path = file_path[0]
            if not file_path:
                return

        self.file_path = file_path
        try:
            self.chunk_file = load_chunk_file(self.file_path)
        except Exception, error:
            QtWidgets.QMessageBox.critical(
                self, '%s - Loading Error' % self.tool_name,
                'Error loading file "%s":\nError:"%s"' % (self.file_path, error),
                QtWidgets.QMessageBox.Abort)
            return

        self.title = '%s - %s' % (toolname, self.file_path)
        self.file_base = os.path.basename(self.file_path)

        self.ui.treeWidget.clear()
        self.root = QtWidgets.QTreeWidgetItem(self.ui.treeWidget, [self.file_base])

        self.items = []
        try:
            for _id, _type, pos, name in self.chunk_file.iter_chunk_entries():
                pos, chunk = self.chunk_file.get_chunk(_id)
                if not len(name):
                    name = '<UNKNOWN_CHUNK>'
                item = QtWidgets.QTreeWidgetItem(self.root, ['(%d) %s' % (_id, name)])
                item.chunkData = (chunk, pos)
                self.items.append(item)
        except Exception as error:
            log.error(traceback.format_exc().strip())
            log.error(error)

        self.root.setExpanded(True)
        self.root.setSelected(True)

    def item_selected(self):
        item = self.ui.treeWidget.selectedItems()
        if len(item):
            if item[0] is self.root:
                text = self._get_chunk_text(self.chunk_file)
            else:
                text = self._get_chunk_text(item[0].chunkData)
            self.ui.textEdit.setText(text)

    def _get_chunk_text(self, data):
        outfile = StringIO()
        oldstdout = sys.stdout
        sys.stdout = outfile

        if isinstance(data, tuple):  # chunk, pos
            view_chunk(data[0], data[1])
        else:  # chunk_file
            for e in data.header_text:
                print e

        sys.stdout = oldstdout
        value = outfile.getvalue()
        outfile.close()
        return value

    def closeEvent(self, event):
        Settings.splitter_prefs = self.ui.splitter.sizes()
        super(ChunkExplorer, self).closeEvent(event)

    def dragEnterEvent(self, event):
        if event.mimeData().hasUrls:
            event.accept()
        else:
            event.ignore()

    def dragMoveEvent(self, event):
        if event.mimeData().hasUrls:
            event.accept()
        else:
            event.ignore()

    def dropEvent(self, event):
        if event.mimeData().hasUrls:
            event.accept()
            for url in event.mimeData().urls():
                self.open_file(url.toLocalFile())
                break
        else:
            event.ignore()

    @property
    def docs_url(self):
        return 'https://crywiki/display/TA/chunkExplorer'

    @classmethod
    def get_tool_window_icon(cls):
        app_icon = QtGui.QIcon()
        for px in [16, 24, 32, 48, 256]:
            app_icon.addFile(os.path.join(thispath, 'res', '%s%i.png' % (toolname, px)), QtCore.QSize(px, px))
        return app_icon

    @classproperty
    def settings_classes(cls):
        return [Settings]


class ChunkExplorer_UI(object):
    def __init__(self, parent):
        self.verticalLayout = QtWidgets.QVBoxLayout(parent)
        self.verticalLayout.setSpacing(5)
        self.verticalLayout.setContentsMargins(0, 0, 0, 0)
        self.splitter = QtWidgets.QSplitter(parent)
        self.splitter.setOrientation(QtCore.Qt.Horizontal)
        self.splitter.setChildrenCollapsible(False)
        self.treeWidget = QtWidgets.QTreeWidget(self.splitter)
        self.treeWidget.setMinimumSize(QtCore.QSize(200, 0))
        self.treeWidget.headerItem().setText(0, "1")
        self.treeWidget.header().setVisible(False)
        self.textEdit = QtWidgets.QTextEdit(self.splitter)
        font = QtGui.QFont()
        font.setPointSize(11)
        self.textEdit.setFont(font)
        self.textEdit.setTextInteractionFlags(QtCore.Qt.TextSelectableByKeyboard | QtCore.Qt.TextSelectableByMouse)
        self.verticalLayout.addWidget(self.splitter)


if __name__ == '__main__':
    ChunkExplorer.run_standalone()
