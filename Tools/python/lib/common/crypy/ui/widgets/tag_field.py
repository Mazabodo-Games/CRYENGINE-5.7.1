"""
Widgets to display and edit list of tags.

The TagEditor is the whole thing: A Frame with and "add tag" button and
the field where you see tags and remove them. You can also create these elements on your own
if you don't want to have it in this kind of arrangement. See TagEditor on how to connect the two.

Copyright 2001-2016 Crytek GmbH / Crytek Group. All rights reserved.
"""
from functools import partial

from CrySide import QtCore, QtWidgets, QtGui

from crypy import log
from crypy.util import five
from crypy.common import Singleton
from crypy.ui.cryicon import CryIcon
from crypy.ui.widgets.flow_layout import FlowLayout
from crypy.ui.widgets.menu_button import MenuToolButton


CREATE_TAG_LABEL = 'Create New Tag...'


class TagEditor(QtWidgets.QFrame):
    changed = QtCore.Signal(list)

    def __init__(self, parent=None, add_tag_list=None, create_tag_option=True, *args, **kwargs):
        """
        The TagEditor is the whole thing: A Frame with an "add tag" button and the field.

        :param QObject parent: Parent widget if any.
        :param list add_tag_list: List to display on the add-button menu.
        :param bool create_tag_option: To have a "Create New Tag..." option in the add-button menu.
        """
        super(TagEditor, self).__init__(parent, *args, **kwargs)
        self.main_layout = QtWidgets.QHBoxLayout()
        margin = 4
        self.main_layout.setContentsMargins(margin, margin, margin, margin)
        self.main_layout.setSpacing(margin / 2)
        self.setLayout(self.main_layout)
        self.create_field_widget(margin)
        self.create_button_widget()
        self.tag_add_button.add_tag_list = add_tag_list
        self.tag_add_button.create_tag_option = create_tag_option
        self.tag_field.changed.connect(self.changed.emit)
        self.main_layout.addWidget(self.tag_add_button)
        self.main_layout.addWidget(self.tag_field)

    def set_tag_item_name(self, name):
        self.tag_field.tag_item_name = name

    def create_field_widget(self, margin=4):
        self.tag_field = TagField(self, margin=0, spacing=margin)

    def create_button_widget(self):
        """
        Creates the TagAddButton widget.

        Can be overridden to have a different TagAddButton.
        """
        self.tag_add_button = TagAddButton(self, tag_field=self.tag_field)

    @property
    def add_tag_list(self):
        """
        Returns list of tags that can be added via tags_add_button.

        :rtype: list
        """
        return self.tag_add_button.add_tag_list

    @add_tag_list.setter
    def add_tag_list(self, these):
        """
        To make the add-button menu show another or updated list.

        :param list these: List to display on the add-button menu.
        """
        self.tag_add_button.add_tag_list = these

    @property
    def tags(self):
        """
        List of tags that the tag field holds.

        :rtype: list
        """
        return self.tag_field.tags

    @tags.setter
    def tags(self, these):
        """
        :param list these: To set list of tags that the tag field holds.
        """
        self.tag_field.tags = these

    def add(self, name):
        """
        Add a tag with the given name.
        """
        self.tag_field.add_tag(name)


class TagAddButton(MenuToolButton):

    def __init__(self, parent=None, add_tag_list=None, tag_field=None,
                 create_tag_option=True, *args, **kwargs):
        """
        A button buddy for the TagField to add tags to it via menu. This is automatically
        created with the TagEditor! But it's separate here so you arrange it differently.

        :param QObject parent: Parent widget if any
        :param list add_tag_list: List of tags to display on the add-button menu.
        :param TagField tag_field: QWidget to set the chosen tags on.
        :param bool create_tag_option: To have a "Create New Tag..." option in the
            add-button menu or to prevent users from adding own tags.
        """
        super(TagAddButton, self).__init__(parent, *args, **kwargs)
        self._add_tag_list = []
        self.add_tag_list = add_tag_list or []
        self.tag_field = tag_field
        self.create_tag_option = create_tag_option
        self.setIcon(_Icons().add_tag)
        self.setIconSize(QtCore.QSize(16, 16))
        self.menu_requested.connect(self._build_tag_add_menu)
        self.tag_add_text = CREATE_TAG_LABEL

    def _build_tag_add_menu(self, menu):
        tags_to_add = self.get_tags_to_add()
        self._add_create_tag_action(menu)

        if not tags_to_add:
            action = menu.addAction('Nothing left to add')
            action.setEnabled(False)
        else:
            for tag in sorted(tags_to_add):
                menu.addAction(_Icons().tag, tag, self._on_add_tag_action)

    def _on_add_tag_action(self):
        tag = self.sender().text()
        self.tag_field.add_tag(tag)

    def _add_create_tag_action(self, menu):
        if self.create_tag_option:
            menu.addAction(_Icons().add_tag, self.tag_add_text, self.create_tag)
            menu.addSeparator()

    def get_tags_to_add(self):
        """
        Fetches the remaining tags like all_tags - tags_in_use

        :rtype: list
        """
        tags_in_use = [] if self.tag_field is None else self.tag_field.tags
        tags_to_add = [tag for tag in self._add_tag_list if tag not in tags_in_use]
        return tags_to_add

    @property
    def add_tag_list(self):
        """
        Returns list of tags that can be added via tags_add_button

        :rtype: list
        """
        return self._add_tag_list

    @add_tag_list.setter
    def add_tag_list(self, these):
        """
        To make the add-button menu show another or updated list.
        Ensures that it's a uniquified list.

        :param list these: list to display on the add-button menu
        """
        if these is None:
            self._add_tag_list = []
        # making sure it's a list one can .append() tp
        elif isinstance(these, (set, tuple)):
            self._add_tag_list = list(these)
        # enabling strings to be cast to 1 element lists
        elif isinstance(these, five.STRING_TYPES):
            self._add_tag_list = [these]
        # uniquify incoming lists
        else:
            self._add_tag_list = list(set(these))

    def create_tag(self):
        """
        To open up a QInputDialog to add a tag element to the add_tag_list
        """
        text, ok = QtWidgets.QInputDialog.getText(
            self, self.tag_add_text, "name:", QtWidgets.QLineEdit.Normal, '')
        if ok and text != '' and text not in self._add_tag_list:
            self._add_tag_list.append(text)
            self.tag_field.add_tag(text)


class TagField(QtWidgets.QFrame):
    changed = QtCore.Signal(list)

    def __init__(self, parent=None, values=None, margin=5, spacing=5, *args, **kwargs):
        """
        Here self.tags returns a list of strings. The actual button controls
        are listed in a dictionary self._tags where each string from self.tags is a key
        with the according button widget value.

        :param QObject parent: parent widget if any
        :param list values: list of string elements to show in the the widget as tags
        :param int margin: amount of pixels around the whole tags arrangement
        :param int spacing: amount of pixels between the tag widgets
        """
        super(TagField, self).__init__(parent, *args, **kwargs)

        self.flowLayout = FlowLayout(self, margin=margin, spacing=spacing)
        self.setFrameShape(QtWidgets.QFrame.WinPanel)
        self.setFrameShadow(QtWidgets.QFrame.Sunken)
        self.tag_button_menu = QtWidgets.QMenu(self)

        self.tag_button_menu.aboutToHide.connect(self.update)

        # stores tag name and widget
        self._tags = {}
        self._backup = []
        if values:
            self._add_tag(values, _trigger_change=False)

        self.tag_item_name = 'Tag'

    def delete(self, name):
        """
        Remove a tag with the given name.
        """
        try:
            widget = self._tags.pop(name)
            widget.deleteLater()
        except Exception:
            pass
        self._check_and_emit()

    def _on_tag_delete(self):
        self.delete(self.sender().data())

    def _on_tag_clicked(self,):
        name = self.sender().name
        self._build_tag_menu(name)

    def _build_tag_menu(self, name):
        menu = self.tag_button_menu
        menu.clear()
        action = menu.addAction(
            _Icons().delete,
            'Remove %s "%s"' % (self.tag_item_name, name),
            self._on_tag_delete)
        action.setData(name)
        menu.popup(QtGui.QCursor.pos())

    @property
    def tags(self):
        """
        Returns tags as strings in a list

        :rtype list:
        """
        return self._tags.keys()

    @tags.setter
    def tags(self, this):
        """
        :param list this: the tag items to show
        """
        if not isinstance(this, (list, set, tuple, five.STRING_TYPES)):
            log.error('Tags control only accepts list of strings or single string!')
            return
        if isinstance(this, five.STRING_TYPES):
            this = [this]
        self.clear()
        if this:
            self.add_tag(this)
        self._check_and_emit()

    def add_tag(self, name):
        """
        To add a single or multiple tags to the widget.

        :param str name: tag string to add, can also be iterable of strings
        """
        self._add_tag(name, _trigger_change=True)

    def _add_tag(self, name, _trigger_change=True):
        if isinstance(name, (list, set, tuple)):
            if sorted(name) == self._backup:
                return

            for i in name:
                # when in loop: trigger change event only once it's done
                self._add_tag(i, _trigger_change=False)
            self._check_and_emit()
            return

        if not isinstance(name, five.STRING_TYPES):
            raise ValueError('TagField widget only accepts list of strings or single string!')

        if name in self._tags:
            return

        ctrl = _TagButton(self, name)
        ctrl.clicked.connect(self._on_tag_clicked)
        self.flowLayout.addWidget(ctrl)
        self._tags[name] = ctrl

        if _trigger_change:
            self._check_and_emit()

    def clear(self):
        """
        Removes all tags from the widget
        """
        for ctrl in self._tags.values():
            ctrl.deleteLater()
        self._tags = {}
        self._check_and_emit()

    def _check_and_emit(self):
        """checks for an actual change"""
        sorted_values = sorted(self._tags.keys())
        if sorted_values != self._backup:
            self.changed.emit(self.tags)
            self._backup = sorted_values


class _TagButton(QtWidgets.QPushButton):

    def __init__(self, parent, name):
        super(_TagButton, self).__init__(parent)
        self.name = name
        self.setText(name)
        self.setIcon(_Icons().handle)


class _Icons(Singleton):

    def __init__(self):
        # deferred import because crypy.ui.widgets
        from crypy.ui import ToolManager
        ToolManager()
        self.tag = CryIcon("icons:General/Folder.ico")
        self.add_tag = CryIcon("icons:General/Folder_Add.ico")
        self.delete = CryIcon("icons:General/Remove_Item.ico")
        self.handle = CryIcon('icons:Window\Handle_Round.ico')


class TagFrame(QtWidgets.QFrame):
    changed = QtCore.Signal(list)
    tag_clicked = QtCore.Signal(QtWidgets.QPushButton)

    def __init__(self, parent, margin=5, spacing=5):
        super(TagFrame, self).__init__(parent)
        self.flow_layout = FlowLayout(self, margin=margin, spacing=spacing)
        self._tags = {}

    def tag_names(self):
        return self._tags.keys()

    def clear(self):
        """
        Removes all tags from the widget
        """
        for ctrl in self._tags.values():
            ctrl.deleteLater()
        self._tags.clear()

    def add_tag(self, name, data=None):
        if name in self._tags:
            return

        tag_button = TagButton(self, data)
        tag_button.setText(name)
        tag_button.clicked.connect(self._on_tag_click)
        self.flow_layout.addWidget(tag_button)
        self._tags[name] = tag_button

    def remove_tag_name(self, name):
        tag_button = self._tags.get(name)
        if tag_button is None:
            return

        tag_button.deleteLater()
        del self._tags[tag_button]

    def _on_tag_click(self):
        tag_button = self.sender()
        self.tag_clicked.emit(tag_button)


class TagButton(QtWidgets.QPushButton):
    def __init__(self, parent, data=None):
        super(TagButton, self).__init__(parent)
        self._data = data
        self.setIcon(_Icons().handle)

    @property
    def data(self):
        return self._data


if __name__ == '__main__':
    # pylint: disable=ungrouped-imports
    from crypy.ui.widgets import _example_runner
    _example_runner.run_widgets('tag_widgets_example')
