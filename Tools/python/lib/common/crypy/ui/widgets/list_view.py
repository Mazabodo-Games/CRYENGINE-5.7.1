"""
Easy to use list widgets based on Qt views and models.

Copyright 2001-2020 Crytek GmbH / Crytek Group. All rights reserved.
"""
from CrySide import QtCore, QtWidgets, QtGui

import crypy.util.str
from crypy.ui.widgets.search_field import SearchField


class ListView(QtWidgets.QListView):
    """An easy to use QStringListModel based list view."""
    selection_changed = QtCore.Signal(list)
    double_clicked = QtCore.Signal(str)
    changed = QtCore.Signal()
    right_button_clicked = QtCore.Signal(QtCore.QPoint)

    def __init__(self, parent=None, item_list=None):
        super(ListView, self).__init__(parent)
        self._model = None
        self._sel_model = None

        self.setEditTriggers(QtWidgets.QAbstractItemView.NoEditTriggers)

        if item_list is not None:
            self._get_model().setStringList(crypy.util.str.get_string_list(item_list))

        self.doubleClicked.connect(self._on_double_clicked)

        self._allow_changes = True

        self.setContextMenuPolicy(QtCore.Qt.CustomContextMenu)
        self.customContextMenuRequested.connect(self._on_right_button_click)

    @property
    def _model_class(self):
        return ListModel

    def _get_model(self):
        """
        Returns the views model.
        Other than .model(): Creates one if needed!

        :rtype: ListModel
        """
        if self._model is None:
            self._model = self._model_class(self)
            self.setModel(self._model)
            self._model.changed.connect(self.changed.emit)

            self._sel_model = self.selectionModel()
            self._sel_model.selectionChanged.connect(self._sel_changed)

        return self._model

    def append(self, this):
        """
        Convenience function. Appends a single string OR list of strings to
        the list and its model.

        :param (str, list) this: Sting or list of strings to add.
        """
        if isinstance(this, crypy.util.str.STRING_TYPES):
            self._get_model().append_item(this)
        elif isinstance(this, (list, tuple, set)):
            self._get_model().append_items(this)
        else:
            raise TypeError('Cannot append from type "%s"' % type(this))

    def append_item(self, this):
        """
        Appends a single string to the list and its model.

        :param str this: Sting to add.
        """
        self._get_model().append_item(this)

    def append_items(self, these):
        """
        Appends list of strings to the list and its model.

        :param list this: List of strings to add.
        """
        self._get_model().append_items(these)

    def remove(self, this):
        """
        Convenience function. Removes a single string OR list of strings
        from the list and its model.

        :param (str, list) this: Sting or list of strings to remove.
        """
        these = crypy.util.str.get_string_list(this)
        new_selection = [i for i in self.get_selected() if i not in these]
        self._get_model().remove_items(these)
        self.select_items(new_selection)

    def remove_selected(self):
        """Removes currently selected items from the list and its model."""
        indices = self.get_selected_indices()
        if not indices:
            return
        elif len(indices) == 1:
            self._get_model().remove_index(indices[0])
        else:
            self._get_model().remove_indices(indices)

    def clear(self):
        """Removes ALL items from the list and its model."""
        self._get_model().clear()

    @property
    def items(self):
        """
        Returns the list of items in the list
        :rtype: list
        """
        return self.get_items()

    def get_items(self):
        """
        Returns the list of items in the list
        :rtype: list
        """
        return self._get_model().stringList()

    def set_items(self, these):
        """Push a whole list of strings to display, discarding all that was in there before."""
        self._set_items(crypy.util.str.get_string_list(these))

    def _set_items(self, these):
        """
        Selection preserving item setter
        """
        new_selection = [i for i in self.get_selected() if i in these]
        self._get_model().set_items(these)
        self.select_items(new_selection)

    def get_selected_indices(self):
        """
        Returns a list of integers of the selected list items.

        :rtype: list
        """
        return [i.row() for i in self.selectedIndexes()]

    def get_selected(self):
        """
        Returns a list of strings of the selected list items.

        :rtype: list
        """
        return [i.data() for i in self.selectedIndexes()]

    def select_index(self, index):
        """
        Selects the list item with the given number.

        :param int index: Number of list item to select.
        """
        try:
            self._sel_model.setCurrentIndex(self._get_model().index(index),
                                            self._sel_model.ClearAndSelect)
        except TypeError:
            raise TypeError('select_index needs an integer value!')

    def select_item(self, item_name):
        """
        Selects the list item containing the given string.

        :param str index: String of list item to select.
        """
        model_index = self._get_model().get_model_index(item_name)
        if model_index is None:
            self._sel_model.setCurrentIndex(
                self._sel_model.currentIndex(), self._sel_model.Clear)
        else:
            self.setCurrentIndex(model_index)
            self._sel_model.setCurrentIndex(
                model_index, self._sel_model.ClearAndSelect)
            self.scrollTo(model_index, QtWidgets.QAbstractItemView.PositionAtCenter)

    def select_indices(self, indices):
        """
        Selects the list items with the given numbers.

        :param list indices: List of indices to select.
        """
        if indices:
            self._sel_model.setCurrentIndex(self._get_model().index(indices[0]),
                                            self._sel_model.ClearAndSelect)
            for i in indices[1:]:
                self._sel_model.setCurrentIndex(self._get_model().index(i),
                                                self._sel_model.Select)

    def select_items(self, these):
        """
        Selects the list items with the given strings.

        :param list these: List of strings to select.
        """
        if not these:
            self.clearSelection()
        else:
            self.select_indices(self._get_model().get_indices(these))

    def clear_selection(self):
        """Empties the selection"""
        self.clearSelection()

    def _sel_changed(self):
        # we don't use the the (selected, unselected) tuple passed by
        # selectionChanged singnal because it does not send lists only single items
        # although multiple were selected
        self.selection_changed.emit(self.get_selected())

    def keyPressEvent(self, event):
        """
        Capture delete key to remove entries
        """
        if event.key() == QtCore.Qt.Key_Delete and self._allow_changes:
            self.remove_selected()
        return super(ListView, self).keyPressEvent(event)

    def _on_double_clicked(self, model_index):
        self.double_clicked.emit(model_index.data())

    def set_allow_changes(self, value):
        """Turn the 'allow changes' flag to allow user changes."""
        self._allow_changes = value

    def set_single_selection(self):
        """Shortcut to make the list have only ONE selected item."""
        self.setSelectionMode(QtWidgets.QAbstractItemView.SingleSelection)

    def set_multi_selection(self):
        """Shortcut to make the list have arbitrary numbers of selected items."""
        self.setSelectionMode(QtWidgets.QAbstractItemView.ExtendedSelection)

    def _on_right_button_click(self):
        """
        Already gets global cursor position for you.

        No hassling with mapToGlobal in embedded widgets ...
        """
        self.right_button_clicked.emit(QtGui.QCursor.pos())

    """
    .. docgen-meta::
        :ignore-members: keyPressEvent
    """


class ListModel(QtCore.QStringListModel):
    """Fitting model for our fancy ListView."""
    changed = QtCore.Signal()

    def __init__(self, parent):
        super(ListModel, self).__init__(parent)
        self.rowsInserted.connect(self._changed)
        self.rowsRemoved.connect(self._changed)

    def _changed(self):
        self.changed.emit()

    def append_item(self, item_name):
        """
        Adds a single string to a new row returning the index.

        :param str item_name:
        :rtype: int
        """
        self.blockSignals(True)
        row = self.rowCount()
        parent = self.index(row - 1)
        model_index = self.createIndex(row, 0)
        self.beginInsertRows(parent, row, row)
        self.insertRow(row)
        self.setData(model_index, item_name)
        self.endInsertRows()
        self.blockSignals(False)
        self.rowsInserted.emit(parent, row, row)
        return row

    def append_items(self, item_names):
        """
        Adds a list of strings to a new rows returning the indices.
        Emits rowsInserted signal.

        :param list item_names:
        :rtype: list
        """
        self.blockSignals(True)
        new_index = self.rowCount()
        last_index = new_index - 1
        num_items = len(item_names)
        new_last = last_index + num_items
        parent = self.index(-1)

        self.beginInsertRows(parent, new_index, new_last)
        self.insertRows(new_index, num_items)
        indices = []
        for i, name in enumerate(item_names):
            i = new_index + i
            indices.append(i)
            model_index = self.createIndex(i, 0)
            self.setData(model_index, name)
        self.endInsertRows()
        self.blockSignals(False)
        self.rowsInserted.emit(parent, new_index, new_last)
        return indices

    def set_items(self, these):
        """
        Replaces ALL items in the model with the given list of strings.
        Emits changed signal.

        :param list item_names:
        """
        self.setStringList(these)
        self.changed.emit()

    def remove_index(self, index):
        """
        Removes the item at a given row index from the model.
        Emits rowsRemoved signal.

        :param int index:
        """
        self.removeRow(index)

    def remove_indices(self, indices):
        """
        Removes items at the given row indices from the model.
        Emits rowsRemoved signal.

        :param list indices: List of integer row indices.
        """
        if not indices:
            return

        num_indices = len(indices)
        if num_indices == 1:
            self.removeRow(indices[0])
        else:
            sequences = _int_list_to_counts(indices)
            first = sequences[0][0]
            last = sequences[-1][0] + sequences[-1][1]

            parent = self.index(-1)
            self.blockSignals(True)
            self.beginRemoveRows(parent, first, last)
            for row, count in sequences:
                self.removeRows(row, count, parent)
            self.endRemoveRows()
            self.blockSignals(False)
            self.rowsRemoved.emit(parent, first, last)
            try:
                self.dataChanged.emit(parent, self.index(last))
            except TypeError:
                self.dataChanged.emit(parent, self.index(last), list())

    def remove_items(self, these):
        """
        Removes rows containing the given string data.

        :param list these: List of stings to search in the model rows to delete.
        """
        indices = self.get_indices(these)
        if indices:
            self.remove_indices(indices)
        else:
            raise ValueError('Cannot remove! Items not found in list!')

    def clear(self):
        """
        Removes all rows from the model.
        """
        self.removeRows(0, self.rowCount())

    def get_index(self, item_name):
        """
        Searches through the models rows for data matching the given string.

        :param str item_name: String to look for.
        :return: Row index of found string. Returns -1 if not found.
        :rtype: int
        """
        for i in range(self.rowCount()):
            if self.index(i).data() == item_name:
                return i
        return -1

    def get_indices(self, item_names):
        """
        Searches through the models rows for data matching the given strings.

        :param list item_names: List of string to look for.
        :return: List of row indices of found strings. Returns [] if nothing found.
        :rtype: list
        """
        indices = []
        for i in range(self.rowCount()):
            if self.index(i).data() in item_names:
                indices.append(i)
        return indices

    def get_data_from_index(self, index):
        """
        Returns the string data at a given row index.

        :param int index: Integer row index.
        :rtype: str
        """
        return self.index(index).data()

    def get_data_from_indices(self, indices):
        """
        Returns the string data at given row indices.

        :param list index: List of indeger row indices.
        :return: List of strings.
        :rtype: list
        """
        return [self.index(i).data() for i in indices]

    def get_model_index(self, item_name):
        """From item string name find the models index object."""
        for i in range(self.rowCount()):
            model_index = self.index(i)
            if model_index.data() == item_name:
                return model_index
        return None


class CheckableListView(ListView):
    """Nice and easy like ListView but checkable."""
    checked = QtCore.Signal()

    def __init__(self, parent=None, item_list=None):
        super(CheckableListView, self).__init__(parent, item_list)
        self._get_model().checked.connect(self.checked.emit)

    def get_checked(self):
        """
        Returns the list of currently checked item names.

        :rtype: list
        """
        return self._get_model().get_checked_items()

    @property
    def _model_class(self):
        return CheckableListModel

    def keyPressEvent(self, event):
        """
        Captures space key to toggle check marks on selected.
        """
        if event.key() == QtCore.Qt.Key_Space:
            self.toggle(self.get_selected())
            return event
        return super(CheckableListView, self).keyPressEvent(event)

    def check_all(self):
        """Put checkmarks on all entries."""
        return self._get_model().set_checked_items(self.get_items())

    def set_checked(self, names):
        """Sets all given names checked"""
        return self._get_model().set_checked_items(names)

    def check(self, item_names):
        """Put a checkmark on the given entries."""
        string_list = crypy.util.str.get_string_list(item_names)
        checked = self.get_checked()
        for name in string_list:
            if name not in checked:
                checked.append(name)
        self._get_model().set_checked_items(checked)

    def uncheck(self, item_names):
        """Remove a checkmark from the given entries."""
        string_list = crypy.util.str.get_string_list(item_names)
        checked = self.get_checked()
        for name in string_list:
            if name in checked:
                checked.remove(name)
        self._get_model().set_checked_items(checked)

    def toggle(self, item_names):
        """Inverse the checked state of given entries."""
        string_list = crypy.util.str.get_string_list(item_names)
        checked = self.get_checked()
        for name in string_list:
            if name in checked:
                checked.remove(name)
            else:
                checked.append(name)
        self._get_model().set_checked_items(checked)


class CheckableListModel(ListModel):
    """Fitting model for checkable list view storing checked state of entries."""
    checked = QtCore.Signal()

    def __init__(self, parent):
        super(CheckableListModel, self).__init__(parent)
        self._checked_items = set()
        self._checked_needs_check = False
        # making sure there are no inexisting items among the checked ones
        self.rowsRemoved.connect(self._check_checked)

    def get_checked_items(self):
        """
        Returns the list of currently checked item names.

        :rtype: list
        """
        if self._checked_needs_check:
            self._checked_items = self._checked_items.intersection(self.stringList())
            self._checked_needs_check = False
        return list(self._checked_items)

    def set_checked_items(self, item_names):
        """Make given items have a checkmark and all the others unchecked."""
        string_list = crypy.util.str.get_string_list(item_names)
        # check against the actual list of items
        self._checked_items = set(string_list).intersection(self.stringList())
        int_indices = sorted(self.get_indices(self._checked_items))

        # apparently we actually don't need to set anything ourselves :O
        # self.blockSignals(True)
        # for i in int_indices:
        #    self.setData(self.index(i), QtCore.Qt.Checked, QtCore.Qt.CheckStateRole)
        # self.blockSignals(False)

        if int_indices:
            top_left, bottom_right = self.index(int_indices[0]), self.index(int_indices[-1])
        else:
            top_left, bottom_right = self.index(0), self.index(self.rowCount())

        try:
            self.dataChanged.emit(top_left, bottom_right)
        except TypeError:
            self.dataChanged.emit(top_left, bottom_right, None)
        self.checked.emit()

    def flags(self, index):
        return super(CheckableListModel, self).flags(index) | QtCore.Qt.ItemIsUserCheckable

    def data(self, index, role=QtCore.Qt.DisplayRole):
        if role == QtCore.Qt.CheckStateRole:
            item_name = super(CheckableListModel, self).data(index, QtCore.Qt.DisplayRole)
            if item_name in self._checked_items:
                return QtCore.Qt.Checked
            else:
                return QtCore.Qt.Unchecked
        return super(CheckableListModel, self).data(index, role)

    def setData(self, index, value, role=QtCore.Qt.EditRole):
        if role == QtCore.Qt.CheckStateRole:
            if value == QtCore.Qt.Checked:
                # self._checked_items.add(
                #    super(CheckableListModel, self).data(index, QtCore.Qt.DisplayRole))
                self._checked_items.add(self.data(index, QtCore.Qt.DisplayRole))
            else:
                self._checked_items.remove(self.data(index, QtCore.Qt.DisplayRole))
            self.dataChanged.emit(index, index)
            self.checked.emit()
        return super(CheckableListModel, self).setData(index, value, role)

    def _check_checked(self):
        self._checked_items = self._checked_items.intersection(self.stringList())
        self._checked_needs_check = False

    def removeRows(self, row, count, parent):
        # reimplementation to ensure consistency with the _checked set
        self._checked_items -= set(self.get_data_from_indices(range(row, row + count)))
        return ListModel.removeRows(self, row, count, parent)


class _SearchListProxyModel(QtCore.QSortFilterProxyModel):
    def __init__(self, parent):
        super(_SearchListProxyModel, self).__init__(parent)
        self._filter_string = ''
        self._filter_strings = []

    def set_filter_string(self, string):
        """Handle search string for our filter function."""
        if string != self._filter_string:
            self._filter_string = string.lower()
            if ' ' in self._filter_string:
                self._filter_strings = self._filter_string.split()
            else:
                self._filter_strings = [self._filter_string]
            self.setFilterFixedString(self._filter_string)

    def filterAcceptsRow(self, source_row, source_parent):
        index = self.sourceModel().index(source_row, self.filterKeyColumn(), source_parent)
        this_data = index.data().lower()
        return all(w in this_data for w in self._filter_strings)

        # self._filter_string
        # return super(_SearchListProxyModel, self).filterAcceptsRow(
        #     source_row, source_parent)


class _SearchListView(ListView):
    def __init__(self, parent, item_list=None):
        super(_SearchListView, self).__init__(parent, item_list)

        self._model = ListModel(self)

        self.proxy = _SearchListProxyModel(self)
        self.proxy.setSourceModel(self._model)
        self.proxy.setDynamicSortFilter(True)
        self.proxy.setFilterCaseSensitivity(QtCore.Qt.CaseInsensitive)

        self.setModel(self.proxy)

        self._model.changed.connect(self.changed.emit)
        self._sel_model = self.selectionModel()
        self._sel_model.selectionChanged.connect(self._sel_changed)


class SearchableListView(QtWidgets.QWidget):
    """Combo widget hosting a list view and a search field."""
    selection_changed = QtCore.Signal(list)
    double_clicked = QtCore.Signal(str)
    changed = QtCore.Signal()
    right_button_clicked = QtCore.Signal(QtCore.QPoint)

    _view_widget_class = _SearchListView

    def __init__(self, parent=None, item_list=None):
        super(SearchableListView, self).__init__(parent)

        self._layout = QtWidgets.QVBoxLayout(self)
        self._layout.setContentsMargins(0, 0, 0, 0)
        self._search_field = SearchField(parent)
        self._search_field.changed.connect(self._on_search_changed)
        self._layout.addWidget(self._search_field)

        self._list_view = self._view_widget_class(parent, item_list)
        self._list_view.selection_changed.connect(self._on_selection_change)
        self._list_view.double_clicked.connect(self.double_clicked.emit)
        self._list_view.changed.connect(self.changed.emit)
        self._list_view.right_button_clicked.connect(self.right_button_clicked.emit)

        self._list_view.set_allow_changes(False)
        self._layout.addWidget(self._list_view)

    def _on_selection_change(self):
        selection_list = []
        for i in self._list_view.selectionModel().selectedIndexes():
            selection_list.append(self._list_view.proxy.data(i))
        self.selection_changed.emit(selection_list)

    def _on_search_changed(self, text):
        self._list_view.proxy.set_filter_string(text)

    def add_menu_button(self, build_menu_func=None, always_rebuild=True):
        """Forward menu button adding to searchfield subwidget."""
        self._search_field.add_menu_button(build_menu_func, always_rebuild)

    def __getattr__(self, name):
        """
        Forwards any missing member calls to the _list_view.
        And breaks there with an according AttributeError!
        """
        return getattr(self._list_view, name)

    def select_item(self, item_name):
        """
        Selects the list item containing the given string.

        :param str index: String of list item to select.
        """
        model_index = self._get_model().get_model_index(item_name)
        if model_index is None:
            self._sel_model.setCurrentIndex(
                self._sel_model.currentIndex(), self._sel_model.Clear)
        else:
            # Bend the model_index from the proxy model.
            # fixes warning thrown and current selection index being off
            model_index = self.proxy.index(model_index.row(), 0)
            self._sel_model.setCurrentIndex(
                model_index, self._sel_model.ClearAndSelect)
            self.scrollTo(model_index, QtWidgets.QAbstractItemView.PositionAtCenter)

    _designer_scratchpad_class = QtWidgets.QListView


class _CheckSearchListProxyModel(_SearchListProxyModel):
    def __init__(self, parent):
        super(_CheckSearchListProxyModel, self).__init__(parent)

    def filterAcceptsRow(self, source_row, source_parent):
        index = self.sourceModel().index(source_row, self.filterKeyColumn(), source_parent)
        if self.sourceModel().data(index, QtCore.Qt.CheckStateRole) is QtCore.Qt.Checked:
            return True

        this_data = index.data().lower()
        return all(w in this_data for w in self._filter_strings)

    def setData(self, index, value, role=QtCore.Qt.EditRole):
        if role == QtCore.Qt.CheckStateRole:
            if value == QtCore.Qt.Checked:
                # self._checked_items.add(
                #     super(CheckableListModel, self).data(index, QtCore.Qt.DisplayRole))
                self._checked_items.add(self.data(index, QtCore.Qt.DisplayRole))
            else:
                self._checked_items.remove(self.data(index, QtCore.Qt.DisplayRole))
            self.dataChanged.emit(index, index)
            self.checked.emit()
        return super(_CheckSearchListProxyModel, self).setData(index, value, role)


class _CheckSearchListView(CheckableListView):
    def __init__(self, parent, item_list=None):
        super(_CheckSearchListView, self).__init__(parent, item_list)

        self._model = CheckableListModel(self)

        self.proxy = _CheckSearchListProxyModel(self)
        self.proxy.setSourceModel(self._model)
        self.proxy.setDynamicSortFilter(True)
        self.proxy.setFilterCaseSensitivity(QtCore.Qt.CaseInsensitive)

        self.setModel(self.proxy)

        self._model.changed.connect(self.changed.emit)
        self._sel_model = self.selectionModel()
        self._sel_model.selectionChanged.connect(self._sel_changed)


class CheckableSearchListView(SearchableListView):
    """All cool things together in one searchable AND checkable list."""
    _view_widget_class = _CheckSearchListView

    def __init__(self, parent):
        super(CheckableSearchListView, self).__init__(parent)
        self._get_model().checked.connect(self.checked.emit)


def _int_list_to_counts(intlist):
    """
    To make minimum calls to removeRows this tries to compact
    integer lists e.g. from::

        [4, 5, 4, 6, 7]
        [3, 4, 7, 8, 9, 10]

    to::

        [(4, 4)]
        [(3, 2), (7, 4)]

    So it returns a list of (start, count) tuples for each repeating found sequence.
    :rtype: list
    """
    # uniquify and sort
    intlist = sorted(set(intlist))
    sequences = []

    this_seq = [intlist[0]]
    last = intlist[0]
    for i in intlist[1:]:
        if i == last + 1:
            this_seq.append(i)
        else:
            sequences.append((this_seq[0], len(this_seq)))
            this_seq = [i]
        last = i
    sequences.append((this_seq[0], len(this_seq)))
    return sequences


if __name__ == '__main__':
    import crypy.paths
    crypy.paths.add_to_sys_path(crypy.paths.get_python_apps('Examples', 'widgets'))
    # lazy import for testing only
    # pylint: disable=import-error
    import list_view_example
    list_view_example.ListViewExample.run_standalone()
