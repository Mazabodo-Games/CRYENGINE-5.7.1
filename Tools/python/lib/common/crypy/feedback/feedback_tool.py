"""
A small interface for the user to submit feedback and add optional comment
for a tool or functionality.

The feedback tool can be called from crypy.feedback directly. In your ui-code do::

    crypy.feedback.show('good', self.name, parent=self)

Copyright 2001-2016 Crytek GmbH / Crytek Group. All rights reserved.
"""
import sys

from CrySide import QtCore, QtWidgets, QtGui

import crypy.config
import crypy.ui.util
from crypy import feedback
from crypy.ui.widgets import expandable_frame


def show(typ=None, feature=None, title='', ver=None, parent=None):
    """
    to show the feedback_tool - needs at least a "typ" and "feature" given!

    :param str typ: "good"/"bad" or anything else for neutral feedback
    :param str feature: the name of the tool, function action.
    :param str ver: optional to indicate a version Number in the report and title
    :param str title: optional to override the title being built from "Feature" + "version"
    :param QWidget parent: to parent the dialog under
    """
    if typ is None or feature is None:
        raise RuntimeError(show.__doc__)

    environment = {'parent': parent, 'app': None, 'is_standalone': False}
    _check_environment(environment)

    win = FeedbackWindow(typ, feature=feature, ver=ver, parent=environment['parent'])

    # move the window to the center of the current screen
    crypy.ui.util.center_window(win)
    win.show()
    win.activateWindow()

    _check_app(environment)
    return win


def _check_environment(environment):
    """to be re-implemented on non-standalone platforms"""
    app = QtWidgets.QApplication.instance()
    if app is None:
        environment['is_standalone'] = True
        environment['app'] = QtWidgets.QApplication(sys.argv)


def _check_app(environment):
    """to be re-implemented on non-standalone platforms"""
    if environment['is_standalone']:
        from crypy.ui import StyleManager
        app = environment['app']
        app.setStyleSheet(StyleManager().active_style.stylesheet)
        app.lastWindowClosed.connect(app.quit)
        app.exec_()


class FeedbackWindow(QtWidgets.QDialog):
    """
    A small interface for the user to submit feedback and
    add optional comment for a tool or functionality.
    """

    def __init__(self, typ='', title='', feature='', ver=None, parent=None):
        """
        feedback_tool - needs at least a "typ" and "feature" given!

        :param str typ: "good"/"bad" or anything else for neutral feedback
        :param str title: to override the dialog title, otherwise it's built from feature + ver
        :param str feature: the name of the tool, function action.
        :param str ver: optional to indicate a version Number in the report and title
        :param QWidget parent: to parent the dialog under
        """
        super(FeedbackWindow, self).__init__(parent=parent)
        self.setWindowModality(QtCore.Qt.WindowModal)

        self.ftype = typ.lower()
        self.fname = feature
        self.fver = ver
        self.setup_ui()

        if title:
            self.setWindowTitle(title)
        else:
            titleVersion = '' if ver is None else str(' - v%s' % ver)
            self.setWindowTitle('cryFeedback: "%s"%s'
                                % (self.fname, titleVersion))

        crypy_cfg = crypy.config.Config()
        if self.ftype in ('happy', 'good', 'positive'):
            self.type = 1
            self.ui.labelSmiley.setText(':)')
            self.ui.labelText.setText(self._fix_message(crypy_cfg.feedback_msg_good))

        elif self.ftype in ('sad', 'bad', 'negative'):
            self.type = -1
            self.ui.labelSmiley.setText(':(')
            self.ui.labelText.setText(self._fix_message(crypy_cfg.feedback_msg_bad))

        else:
            self.type = 0
            self.ui.labelSmiley.setText('?')
            self.ui.labelText.setText(self._fix_message(crypy_cfg.feedback_msg))
            self.ui.text_frame.open = True
            self.ui.comment_box.setFocus()

    def setup_ui(self):
        """Creates the ui object and connects stuff to methods"""
        self.ui = FeedbackWindowUI(self)
        self.ui.buttonCancel.clicked.connect(self.close)
        self.ui.buttonOk.clicked.connect(self.submit)

        self.ui.text_frame.toggled.connect(self.resize_height)
        self.ui.text_frame.opened.connect(self.ui.comment_box.setFocus)

        # do not try any of the "Window"-type hints. They will cause the app to
        # run after you close the last window. !first flag MUST be QtCore.Qt.Window!
        self.setWindowFlags(QtCore.Qt.Window | QtCore.Qt.WindowTitleHint | QtCore.Qt.MSWindowsFixedSizeDialogHint)
        self.resize(600, 210)
        self._resize()

    def keyPressEvent(self, event):
        """
        Cares for some standard Hotkeys so they can be pressed:
        * Enter, Return: sends the message
        * Escape: cancels the dialog
        """
        if event.key() == QtCore.Qt.Key_Escape:
            self.close()
        elif event.key() == QtCore.Qt.Key_Enter:
            self.submit()
        elif event.key() == QtCore.Qt.Key_Return:
            self.submit()

    def submit(self):
        """Sends off the feedback ping and comment mailing if any. Both are threadded."""
        if self.type == 1:
            feedback.positive(self.fname)
        elif self.type == -1:
            feedback.negative(self.fname)
        comment = self.ui.comment_box.toPlainText()
        if comment:
            import crypy.mail
            crypy.mail.send('feedback - %s - %s' % (self.ftype, self.fname), msg=comment)
        self.close()

    def resize_height(self):
        """To resize the window vertically. Delayed so the call won't get swallowed."""
        QtCore.QTimer(self).singleShot(15, self._resize)

    def _resize(self):
        self.resize(self.width(), self.minimumSizeHint().height())

    def _fix_message(self, msg):
        msg = msg % ('<b>' + self.fname + '</b>')
        msg = msg.replace('\\n', '<br>')
        return msg

    """
    .. docgen-meta::
        :ignore-members: keyPressEvent
    """


class FeedbackWindowUI(object):

    def __init__(self, parent):
        """
        To have the ui design under it's own class

        :param QWidget parent: to parent the ui design under.
        """
        main_margin = 5

        self.main_font = QtGui.QFont()
        self.main_font.setFamily("Segoe UI")
        self.main_font.setPointSize(11)
        self.button_font = QtGui.QFont()
        self.button_font.setFamily("Segoe UI")
        self.button_font.setPointSize(13)
        parent.setFont(self.main_font)
        self.main_layout = QtWidgets.QVBoxLayout(parent)
        self.main_layout.setSpacing(5)
        self.main_layout.setContentsMargins(main_margin, main_margin, main_margin, main_margin)
        self.topLayout = QtWidgets.QHBoxLayout()
        self.topLayout.setSpacing(15)
        self.topLayout.setContentsMargins(0, 0, 0, 20)
        self.labelSmiley = QtWidgets.QLabel(":)", parent)
        self.labelSmiley.setMinimumSize(QtCore.QSize(64, 84))
        font = QtGui.QFont()
        font.setPointSize(42)
        font.setWeight(75)
        font.setBold(True)
        self.labelSmiley.setFont(font)
        self.labelSmiley.setAlignment(QtCore.Qt.AlignCenter)
        self.topLayout.addWidget(self.labelSmiley)
        self.labelText = QtWidgets.QLabel(parent)
        self.labelText.setFont(self.main_font)
        self.labelText.setMinimumSize(QtCore.QSize(0, 84))
        self.labelText.setText("Lorem ipsum dolor sit amet, consectetur adipiscing elit, sed do eiusmod tempor incididunt ut labore et dolore magna aliqua. Ut enim ad minim veniam, quis nostrud ex")
        self.labelText.setWordWrap(True)
        self.topLayout.addWidget(self.labelText)
        self.topLayout.setStretch(1, 1)
        self.main_layout.addLayout(self.topLayout)

        # add a collapsible frame with comment box
        self.text_frame = expandable_frame.ExpandableFrame(label='add a comment...')
        self.text_frame.head_label.setFont(self.main_font)
        self.main_layout.addWidget(self.text_frame)
        self.comment_box = QtWidgets.QTextEdit(self.text_frame.content_widget)
        self.comment_box.setFont(self.main_font)
        self.text_frame.add_item(self.comment_box)

        self.buttonLayout = QtWidgets.QHBoxLayout()
        self.buttonLayout.setSpacing(10)
        self.buttonLayout.setContentsMargins(0, 0, 0, 0)
        self.buttonOk = QtWidgets.QPushButton("Submit", parent)
        self.buttonOk.setMinimumSize(QtCore.QSize(0, 30))
        self.buttonOk.setFont(self.button_font)
        self.buttonLayout.addWidget(self.buttonOk)
        self.buttonCancel = QtWidgets.QPushButton("Cancel", parent)
        self.buttonCancel.setMinimumSize(QtCore.QSize(0, 30))
        self.buttonCancel.setFlat(True)
        self.buttonCancel.setFont(self.button_font)
        self.buttonLayout.addWidget(self.buttonCancel)
        self.buttonLayout.setStretch(0, 1)
        self.main_layout.addLayout(self.buttonLayout)


"""
.. docgen-meta::
    :ignore-members: FeedbackWindowUI
"""


if __name__ == '__main__':
    """to test the tool standalone"""
    show('bad', 'FeedbackWindow')
