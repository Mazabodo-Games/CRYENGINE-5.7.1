"""
Copyright 2001-2020 Crytek GmbH / Crytek Group. All rights reserved.
"""
import datetime

import crypy.util.str
from crypy.ui.dialog import Dialog
from CrySide import QtWidgets, QtCore


class AboutToolDialog(Dialog):

    def __init__(self, tool):
        super(AboutToolDialog, self).__init__(tool)
        self.setLayout(QtWidgets.QVBoxLayout(self))
        self.setWindowTitle('About ' + tool.tool_name)

        info_string = ('Crytek %s\nCopyright(c) %s Crytek GmbH\n\n'
                       % (tool.tool_name, datetime.date.today().year))

        if tool.version_major or tool.version_minor or tool.version_patch:
            info_string += "Version " + tool.get_version_string() + "\n"

        self.setWindowModality(QtCore.Qt.WindowModal)
        self.tool_info = QtWidgets.QLabel(self)
        self.tool_info.setText(info_string)
        self.layout().addWidget(self.tool_info)

        self.image = QtWidgets.QLabel(self)
        self.image.setPixmap(tool.get_tool_window_icon().pixmap(128, 128))
        self.image.setAlignment(QtCore.Qt.AlignCenter)
        self.layout().addWidget(self.image)

        if tool.authors:
            author_string = (
                crypy.util.str.add_plural_s('Author', tool.authors) + ': ' +
                ', '.join(tool.authors))
            self.author_info = QtWidgets.QLabel(author_string, self)
            self.layout().addWidget(self.author_info)

    def sizeHint(self):
        return QtCore.QSize(400, 300)
