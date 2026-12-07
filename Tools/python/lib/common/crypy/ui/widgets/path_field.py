"""
Copyright 2001-2016 Crytek GmbH / Crytek Group. All rights reserved.
"""
import os

from CrySide import QtCore, QtWidgets

from crypy import log
from crypy.ui import util
from crypy.ui.cryicon import CryIcon
from crypy.ui.widgets.menu_button import MenuToolButton


_FILTER_MISMATCH_MSG = 'The given file does not match the selected filter!\n  %s <> %s'
_ICON_SIZE = 20


class AbstractPathWidget(QtWidgets.QWidget):
    """
    Base, abstract ui class for path-field widgets.
    """
    # : Signal emitted when the path changes.
    path_changed = QtCore.Signal(str)
    button_menu_called = QtCore.Signal(QtWidgets.QMenu)

    def __init__(self, parent=None, path='', label='', writable=True, changable=True):
        super(AbstractPathWidget, self).__init__(parent)
        self._label = label
        self._setup_ui()

        self._external_change = False
        self._changable_toggled_writeable = False
        self._writable = True
        self._changable = True
        self.writable = writable
        self.changable = changable

        self._path = ''

    """
    .. docgen-meta::
        :ignore-members: setReadOnly
                         setPlaceholderText
    """

    @property
    def path(self):
        """
        Get the fields's path. Returns relative path if root_path is set!
        To always get the full path use self.abspath.

        :rtype: str
        """
        return self._path

    def set_path(self, pth):
        """
        Simply sets the fields's text.

        :param str pth: The path.
        """
        if pth is None:
            pth = ''

        if pth != self._path:
            self._path = pth
            self.path_changed.emit(pth)

        # to prevent setting races
        if not self._external_change or self.line_edit.text() != self._path:
            self.set_silent(self._path)

    def set_silent(self, path):
        """Set the path without triggering signals."""
        cursor_pos = self.line_edit.cursorPosition()
        self.line_edit.blockSignals(True)
        self.line_edit.setText(path)
        self.line_edit.setCursorPosition(cursor_pos)
        self.line_edit.blockSignals(False)

    def _setup_ui(self):
        self.setSizePolicy(QtWidgets.QSizePolicy.Expanding, QtWidgets.QSizePolicy.Fixed)

        self.main_layout = QtWidgets.QHBoxLayout()
        self.main_layout.setContentsMargins(0, 0, 0, 0)
        self.setLayout(self.main_layout)

        # : QlineEdit that stores the path.
        self.line_edit = QtWidgets.QLineEdit(self)
        self.line_edit.textChanged[str].connect(self._on_line_edit_text_changed)
        self.layout().addWidget(self.line_edit)

        self.browse_button = QtWidgets.QPushButton()
        self.browse_button.setMaximumWidth(_ICON_SIZE)
        self.browse_button.setIcon(CryIcon("icons:General/Folder_Open_Classic.ico"))
        self.browse_button.clicked.connect(self._on_browse_clicked)
        self.browse_button.setFixedSize(_ICON_SIZE, _ICON_SIZE)
        self.layout().addWidget(self.browse_button)

        self.menu_button = MenuToolButton()
        self.menu_button.set_menu_build_func(self._build_menu_button_menu)
        self.menu_button.always_rebuild = False
        self.menu_button.setFixedSize(_ICON_SIZE, _ICON_SIZE)
        self.menu_button.setMinimumWidth(_ICON_SIZE * 1.25)
        self.menu_button.setIcon(CryIcon("icons:General/Pointer_Down.ico"))
        self.layout().addWidget(self.menu_button)

        self.label_widget = None
        self.label = self._label

    @property
    def label(self):
        return self._label

    @label.setter
    def label(self, text):
        """
        To get control any layout gaps this will create/delete an actual
        QLabel according to what's fed into it.

        :param str text:
        """
        self._label = text
        if text:
            if self.label_widget is None:
                self.label_widget = QtWidgets.QLabel()
                self.layout().insertWidget(0, self.label_widget)
            self.label_widget.setText(text)
        elif self.label_widget is not None:
                self.label_widget.deleteLater()
                self.label_widget = None

    @property
    def writable(self):
        return self._writable

    @writable.setter
    def writable(self, this):
        if self.changable:
            self._writable = this
            self.line_edit.setReadOnly(not this)
        else:
            log.error("Path field is set changable: False! So writing isn't available either!")

    @property
    def changable(self):
        return self._changable

    @changable.setter
    def changable(self, this):
        self.browse_button.setVisible(this)

        # writable has a check for changable. And it shoud!
        # We need to make the change in different orders
        if this:
            # the field can be changable but not writable
            self._changable = this
            if self._changable_toggled_writeable:
                self.writable = True
        else:
            # but not changable also means not writable!
            # for convenience: remember if changable toggled writing ability
            if self.writable:
                self._changable_toggled_writeable = True
                self.writable = False
            self._changable = False

    def _on_line_edit_text_changed(self, text):
        self._external_change = True
        self.set_path(text)
        self._external_change = False

    def _on_browse_clicked(self):
        raise NotImplementedError

    def _valid_path(self, path):
        raise NotImplementedError

    def _build_menu_button_menu(self, menu):
        menu.addAction(
            CryIcon("icons:Designer/Designer_Copy.ico"), 'Copy Path', self.copy_path)
        self.button_menu_called.emit(menu)

    def copy_path(self):
        QtWidgets.QApplication.clipboard().setText(self._path)

    def setReadOnly(self, state):
        self.changable = not state

    def setPlaceholderText(self, text):
        self.line_edit.setPlaceholderText(text)

    # to not show this as a placable widget in Qt Designer
    _designer_scratchpad_class = None


class _AbstractFileSystemPathField(AbstractPathWidget):
    """
    Base class for the local file system path widgets.
    with relative root path, drop-support and an explore menu function.
    """
    def __init__(self, parent=None, path='', label='', root_path='',
                 allow_above_root=True, writable=True, changable=True):
        """
        :param QWidget parent: Parent widget.
        :param str path: Initial path to start with.
        :param str label: Text to be displayed in the label before the path
            field. If nothing given the label will not be created.
        :param str root_path: Path that the displayed path is relative to
        :param bool allow_above_root: To disable the user to set paths higher than
            given root_path if any.
        :param bool writable: To make the field read only. Keeps user from setting
            arbitrary, maybe inexistent path.
        :param bool changable: False to make the widget a read-only display, but
            with explore & display functionality.
        """
        super(_AbstractFileSystemPathField, self).__init__(
            parent, path, label, writable, changable)

        self._root_path = root_path
        self.allow_above_root = allow_above_root
        self._abspath = ''
        self._start_path = ''

        self.setAcceptDrops(True)

        self.set_path(path)
        self.explore_option = True

    """
    .. docgen-meta::
        :ignore-members: dropEvent
                         dragEnterEvent
                         dragMoveEvent
    """

    def set_path(self, pth):
        """
        Set the fields's path. Returns bool to tell if successful.
        Can be absolute or relative

        :param str pth: The path.
        :rtype: bool
        """
        if pth is None:
            pth = ''

        if self._root_path:
            abs_path = os.path.abspath(os.path.join(self._root_path, pth))
            relative_path = self.get_relative_path(abs_path)
            if not relative_path:
                log.error('Path must be under root path! %s' % self._root_path)
                return False
            pth = relative_path
            self._abspath = abs_path
        else:
            self._abspath = pth

        if pth:
            # one needs to be able to write slashes
            ends_with_slash = pth[-1] in '/\\'
            pth = os.path.normpath(pth)
            if ends_with_slash:
                pth += '\\'

        self._start_path = self._abspath

        # the base class already emits the signal and sets the field if needed
        super(_AbstractFileSystemPathField, self).set_path(pth)
        return True

    @property
    def root_path(self):
        """
        Get the fields's root path if any.

        :rtype: str
        """
        return self._root_path

    def set_root_path(self, root):
        if root != self._root_path:
            abspath = self.abspath
            self._root_path = root
            self.set_path(abspath)

    def set_root_and_path(self, root, path):
        if root != self._root_path:
            self._root_path = root
            self.set_path(path)

    def get_relative_path(self, path):
        """
        To check if a given path violates the root_path setting,
        when it's either above or on enother drive this returns '' to indicate Failure,
        otherwise the relative path.

        :param str path: Path to check.
        :rtype: str
        """
        if not self._root_path:
            return path

        try:
            path = os.path.relpath(path, self._root_path)
        except ValueError:
            return ''

        if not self.allow_above_root and path.startswith('..'):
            return ''
        return path

    @property
    def abspath(self):
        """
        If there is a root path set this returns the absolute path of root_path joined to _path.
        """
        if self._root_path:
            self._abspath = os.path.abspath(os.path.join(self._root_path, self._path))
            return self._abspath
        else:
            return self._path

    def _accept_drag_drop_event(self, event):
        if self.changable and event.mimeData().hasUrls and len(event.mimeData().urls()) == 1:
            return self._valid_path(util.url_to_path(event.mimeData().urls()[0]))
        else:
            return False

    def dropEvent(self, event):
        if self._accept_drag_drop_event(event):
            event.accept()
            self.set_path(util.url_to_path(event.mimeData().urls()[0]))
        else:
            event.ignore()

    def dragEnterEvent(self, event):
        if self._accept_drag_drop_event(event):
            event.accept()
        else:
            event.ignore()

    def dragMoveEvent(self, event):
        if self._accept_drag_drop_event(event):
            event.accept()
        else:
            event.ignore()

    def popup_above_root_error(self, path):
        QtWidgets.QMessageBox.critical(None, 'Error: Not under root path!',
                                       'There is a root path set: "%s"\n'
                                       'So you can only set paths that are under there!'
                                       % self._root_path)

    def _build_menu_button_menu(self, menu):
        if self.explore_option:
            menu.addAction(
                CryIcon("icons:General/Folder.ico"), 'Explore To Path', self.explore)
        super(_AbstractFileSystemPathField, self)._build_menu_button_menu(menu)

    def explore(self):
        import crypy.file
        crypy.file.explore(self.abspath, try_folder=True)

    def copy_path(self):
        QtWidgets.QApplication.clipboard().setText(self.abspath)

    def set_start_path(self, path):
        """
        To start browsing if no path set before.
        Will be overruled as soon as a path was set.
        :param str path: Directory to start browsing from.
        """
        self._start_path = path


class DirectoryField(_AbstractFileSystemPathField):
    """
    Widget to hold, display and change a path to a directory/folder.
    See _AbstractPathField documentation for more details.
    """
    # to show a more useful widget in QDesigner
    _designer_scratchpad_class = QtWidgets.QLineEdit

    def __init__(self, parent=None, path='', label='', root_path='', allow_above_root=True,
                 writable=True, changable=True):
        """
        :param QWidget parent: Parent widget.
        :param str path: Initial path to start with.
        :param str label: Text to be displayed in the label before the path field.
            If nothing given a label will not be created.
        :param str root_path: Path that the displayed path is relative to.
        :param bool allow_above_root: To disable the user to set paths higher than given
            root_path if any.
        :param bool writable: To make the field read only. Keeps user from setting arbitrary,
            maybe inexistent path.
        :param bool changable: False to make the widget a read-only display, but with
            explore & display functionality.
        """
        super(DirectoryField, self).__init__(
            parent, path, label, root_path, allow_above_root, writable, changable)
        self.browser_title = 'Select Folder'

    def _on_browse_clicked(self):
        path = QtWidgets.QFileDialog.getExistingDirectory(
            self, caption=self.browser_title, dir=self._start_path)
        if path:
            if not self.set_path(path):
                self.popup_above_root_error(path)

    def _valid_path(self, directory_path):
        if not self.get_relative_path(directory_path):
            return False
        return os.path.isdir(directory_path)


class FileField(_AbstractFileSystemPathField):
    """
    Widget to hold, display and change a path to a file.
    See _AbstractPathField documentation for more details.

    The name_filter string can be as simple as "*.ext" to only allow files with
    the extension "ext" (non-case-sensitive!).
    This way you can also allow exact "name.ext" too! There can also be a short
    description: "Like This (*.ext)" with multiple extensions separated by a
    whitespace (or semicolon) within the parentheses or multiple filters
    separated by new line "\n".::

        name_filter = ('Image Files (*.png *.jpg *.gif)\n'
                       'Text Files (*.txt)\n'
                       'Any Files (*)')

    More:

        http://pyside.github.io/docs/pyside/PySide/QtGui/QFileDialog.html?highlight=qfiledialog#PySide.QtGui.PySide.QtGui.QFileDialog.setNameFilters
    """
    # to show a more useful widget in QDesigner
    _designer_scratchpad_class = QtWidgets.QLineEdit

    def __init__(self, parent=None, path='', label='', name_filter='', root_path='',
                 allow_above_root=True, writable=True, changable=True, formats=None):
        """
        :param QWidget parent: Parent widget.
        :param str path: Initial path to start with.
        :param str label: Text to be displayed in the label before the path field.
            If nothing given a label will not be created.
        :param str name_filter: To set file name filter(s). Simplest: "*.ext" but can also be
            "description (*.first *.second)". Separate by "\n" for multiple.
            If not specified, any file will be accepted (default).
        :param str root_path: Path that the displayed path is relative to.
        :param bool allow_above_root: To disable the user to set paths higher than given
            root_path if any.
        :param bool writable: To make the field read only. Keeps user from setting arbitrary,
            maybe inexistent path.
        :param bool changable: False to make the widget a read-only display, but with
            explore & display functionality.
        :param list formats: Deprecated! Use name_filter and read the docs how to use them!
            Will be ignored if name_filter given!
        """
        super(FileField, self).__init__(parent, path, label, root_path,
                                        allow_above_root, writable, changable)
        self.browser_title = 'Open File'
        self.save_mode = False

        self._formats = []
        self._name_filter = ''
        if not name_filter and formats is not None:
            if not isinstance(formats, (list, tuple, set)):
                formats = [formats]
            for i, v in enumerate(formats):
                if not v.startswith('.'):
                    formats[i] = '.' + v
            self._name_filter = '*' + ' *'.join(formats)
            self._formats = formats
        else:
            self.name_filter = name_filter

    @property
    def name_filter(self):
        return self._name_filter

    @name_filter.setter
    def name_filter(self, text):
        self._name_filter = text
        if text != '':
            if '(*)' in text or '*.*' in text:
                self._formats = None
            else:
                text = text.strip()
                items = text.split('*.')
                if not text.startswith('*.'):
                    del items[0]
                self._formats = ['.' + _get_startalphanum(item) for item in items]

    def _on_browse_clicked(self):
        if self.save_mode:
            browser_func = QtWidgets.QFileDialog.getSaveFileName
        else:
            browser_func = QtWidgets.QFileDialog.getOpenFileName

        browsed_file, filter_used = browser_func(
            self, self.browser_title, self._start_path, self.name_filter)

        if browsed_file:
            if self.save_mode:
                browsed_file = _fix_filterd_but_no_ext(browsed_file, filter_used)

            if not self.set_path(browsed_file):
                self.popup_above_root_error(browsed_file)

    def _valid_path(self, file_path):
        if not os.path.isfile(file_path):
            return False

        if not self.get_relative_path(file_path):
            return False

        if not self._name_filter:
            return True

        _, ext = os.path.splitext(file_path)
        if ext in self._formats:
            return True
        return False


def _fix_filterd_but_no_ext(browsed_file, filter_used, _break_on_ext_missmatch=False):
    """
    So there is a bug in Sandbox save_mode file browser: If you have a filter set
    and just type the basename the filter extension is not added to the file name
    effectively bypassing the filter! So we now check if there is an extension at
    the browsed file. If not: we check the taken filter and append the first extension
    If extension is **different** we don't care for now. The user must have deliberately
    selected a file that violates the filter.
    Having the extension added is what's expected though!
    """
    # extract the "*.ext" pieces from "filter desc (*.ext1 *.ext2)"
    filters_string = filter_used.strip()
    if '(' in filters_string and filters_string.endswith(')'):
        filters_string = filters_string[:-1].split('(')[1]
    filters_string = filters_string.replace(';', ' ')
    filters = filters_string.lower().split()

    # return if there was an "any file" filter set
    for f in filters:
        if f in ['*', '*.*']:
            return browsed_file

    basepath, ext = os.path.splitext(browsed_file)
    basename = os.path.basename(browsed_file)

    # return if the full basename is among the filters
    if basename.lower() in filters:
        return browsed_file

    if not ext:
        # get the filter extension without wildcard
        filter_ext = filters[0]
        if filter_ext.startswith('*'):
            filter_ext = filter_ext[1:]
        if not filter_ext.startswith('.'):
            filter_ext = '.' + filter_ext
        browsed_file = basepath + filter_ext
    else:
        from fnmatch import fnmatch
        if not any([fnmatch(basename, pat) for pat in filters]):
            if _break_on_ext_missmatch:
                raise Exception(_FILTER_MISMATCH_MSG % (basename, filter_used))
            else:
                log.error(_FILTER_MISMATCH_MSG % (basename, filter_used))
    return browsed_file


def _get_startalphanum(txt):
    """
    Returns characters from a string up to the first non-alphanum one.

    "Alphanum" is letters + numbers. Any punctuation ends it.
    there is probably some regex for this ... i know :| Examles::
        >>> _get_startalphanum('txt')
        'txt'
        >>> _get_startalphanum('txt asd')
        'txt'
        >>> _get_startalphanum('txt,asd')
        'txt'
        >>> _get_startalphanum(',txt')
        ''

    :rtype: str
    """
    result = ''
    for c in txt:
        if c.isalnum():
            result += c
        else:
            break
    return result


if __name__ == '__main__':
    import crypy.paths
    widgets_path = crypy.paths.get_python_apps('Examples', 'widgets')
    crypy.paths.add_to_sys_path(widgets_path)
    import path_fields_example
    path_fields_example.PathFieldsExample.run_standalone()
