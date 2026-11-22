# -*- coding: utf-8 -*-

# Form implementation generated from reading ui file 'D:\TechArt\Tools\dev\python\apps\chunkExplorer\res\chunkexplorer.ui'
#
# Created: Tue Apr 12 14:45:16 2016
#      by: pyside-uic 0.2.15 running on PySide 1.2.4
#
# WARNING! All changes made in this file will be lost!

from CrySide import QtCore, QtGui, QtWidgets

class Ui_ChunkExplorerForm(object):
    def setupUi(self, ChunkExplorerForm):
        ChunkExplorerForm.setObjectName("ChunkExplorerForm")
        ChunkExplorerForm.resize(640, 542)
        self.verticalLayout = QtWidgets.QVBoxLayout(ChunkExplorerForm)
        self.verticalLayout.setSpacing(5)
        self.verticalLayout.setContentsMargins(0, 0, 0, 0)
        self.verticalLayout.setObjectName("verticalLayout")
        self.splitter = QtWidgets.QSplitter(ChunkExplorerForm)
        self.splitter.setOrientation(QtCore.Qt.Horizontal)
        self.splitter.setChildrenCollapsible(False)
        self.splitter.setObjectName("splitter")
        self.treeWidget = QtWidgets.QTreeWidget(self.splitter)
        self.treeWidget.setMinimumSize(QtCore.QSize(200, 0))
        self.treeWidget.setObjectName("treeWidget")
        self.treeWidget.headerItem().setText(0, "1")
        self.treeWidget.header().setVisible(False)
        self.textEdit = QtWidgets.QTextEdit(self.splitter)
        font = QtGui.QFont()
        font.setPointSize(11)
        self.textEdit.setFont(font)
        self.textEdit.setTextInteractionFlags(QtCore.Qt.TextSelectableByKeyboard|QtCore.Qt.TextSelectableByMouse)
        self.textEdit.setObjectName("textEdit")
        self.verticalLayout.addWidget(self.splitter)

        self.retranslateUi(ChunkExplorerForm)
        QtCore.QMetaObject.connectSlotsByName(ChunkExplorerForm)

    def retranslateUi(self, ChunkExplorerForm):
        ChunkExplorerForm.setWindowTitle("Form")

