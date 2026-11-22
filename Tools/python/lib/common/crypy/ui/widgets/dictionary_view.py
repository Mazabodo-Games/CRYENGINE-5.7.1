"""
Copyright 2001-2018 Crytek GmbH / Crytek Group. All rights reserved.
"""
import crypy.util.str
from crypy import log
from crypy.util import five
from CrySide import QtCore, QtWidgets, QtGui


class DictionaryModel(QtCore.QAbstractTableModel):
    """
    Holds a dictionary of dictionaries like::

        {'name1': {
            'attribute1': 'value1',
            'attribute2': 'value2'}
         'another name': {
            'another_attr': 'more values'
            ...
             }
        ...
        }

    So in the 1st column will always be the keys of the root dictionary
    and the keys of the sub-dictionaries will be the other columns.
    """
    def __init__(self, parent=None, data=None, attributes=None):
        super(DictionaryModel, self).__init__(parent)
        self._data = {}
        self._keys = []
        self._attributes = []
        self.sort_keys = True
        self.set_data(data, attributes)

    def set_data(self, data, attributes=None):
        """
        Fill model with some data and set set attributes to display.
        """
        self.beginResetModel()
        if data is None:
            self._data = {}
            self._keys = []
            self._attributes = []
            return

        self._data = data

        if self.sort_keys:
            try:
                self._keys = sorted(self._data.keys(), key=str.lower)
            except TypeError:
                self._keys = sorted(self._data.keys(), key=unicode.lower)
        else:
            self._keys = self._data.keys()

        self._attributes = []

        if attributes is None:
            if all(isinstance(value, dict) for value in self._data.values()):
                _attributes = set()
                for sub_dict in self._data.values():
                    try:
                        for attr in sub_dict:
                            _attributes.add(attr)
                    except AttributeError:
                        pass
                self._attributes = sorted(_attributes)
            else:
                self._attributes.append('Value')

            if self._data and not self._attributes:
                log.error('No attributes fetched from given data! Check the format!')

        else:
            if isinstance(attributes, list):
                self._attributes = attributes

            if not isinstance(attributes, (list, tuple, set)):
                raise RuntimeError('"attributes" needs to be an iterable!')
            self._attributes = list(attributes)
        self.endResetModel()

    def rowCount(self, index=QtCore.QModelIndex()):
        """Return number of rows the model holds."""
        return len(self._keys)

    def columnCount(self, index=QtCore.QModelIndex()):
        """Return number of columns the model holds."""
        return len(self._attributes) + 1

    def data(self, index, role=QtCore.Qt.DisplayRole):
        if not index.isValid():
            return

        # WAT?!
        if not 0 <= index.row() < self.rowCount():
            return

        if role == QtCore.Qt.DisplayRole:
            if index.column() == 0:
                return self._keys[index.row()]
            else:
                this_data = self._data[self._keys[index.row()]]
                if isinstance(this_data, dict):
                    this_value = this_data.get(self._attributes[index.column() - 1])
                    if this_value is None:
                        return this_value

                    if isinstance(this_value, (five.STRING_TYPES, int)):
                        return this_value
                    return str(this_value)

                elif isinstance(this_data, five.STRING_TYPES):
                    return this_data
                else:
                    return str(this_data)

    def headerData(self, section, orientation, role=QtCore.Qt.DisplayRole):
        """ Set the headers to be displayed. """
        if role != QtCore.Qt.DisplayRole:
            return None

        if orientation == QtCore.Qt.Horizontal:
            if section == 0:
                return "Name"
            elif self._attributes:
                return self._attributes[section - 1].title()

        return None

    def get_data_from_indices(self, model_indices):
        """
        Returns the string data at given row index objects.

        :param list index: List of indeger row indices.
        :return: List of strings.
        :rtype: list
        """
        return [self.index(i.row(), i.column()).data() for i in model_indices]

    def get_row_name(self, row_index):
        return self._keys[row_index]

    def get_row_data(self, row_index):
        return self._data[self._keys[row_index]]

    def get_data(self, name, default=None):
        return self._data.get(name, default)

    def get_cell_data(self, row, column):
        data = self._data.get(self._keys[row],)
        if isinstance(data, dict):
            return data.get(self._attributes[column - 1])
        else:
            return data

    def get_index(self, name):
        """
        Searches through the models rows for a name key.

        :param str name: String to look for.
        :return: Row index of found string. Returns -1 if not found.
        :rtype: int
        """
        for i in xrange(self.rowCount()):
            if self.index(i, 0).data() == name:
                return i
        return -1


class DictionaryView(QtWidgets.QTableView):
    """
    Table to view a DictionaryModel.
    """
    data_selected = QtCore.Signal(dict)
    row_data_selected = QtCore.Signal(list)
    names_selected = QtCore.Signal(list)
    cell_selected = QtCore.Signal(list)
    index_double_clicked = QtCore.Signal(QtCore.QModelIndex)
    name_double_clicked = QtCore.Signal(str)
    right_button_clicked = QtCore.Signal(QtCore.QPoint)

    model_class = DictionaryModel

    def __init__(self, parent, data=None, attributes=None):
        super(DictionaryView, self).__init__(parent)
        self._model = None
        self.sort_keys = True
        self._sel_model = None
        self._resize_columns = True
        self.trigger_selection_on_focus_in = False

        if data is None:
            data = {}
        self.set_data(data, attributes)

        self.doubleClicked.connect(self._on_double_clicked)

        self.horizontalHeader().sectionResized.connect(
            self._on_user_sections_resized)
        self._sections_user_resized = False

        self.setContextMenuPolicy(QtCore.Qt.CustomContextMenu)
        self.customContextMenuRequested.connect(self._on_right_button_click)

    def _on_double_clicked(self, model_index):
        self.index_double_clicked.emit(model_index)
        name = self._get_model().index(model_index.row(), 0).data()
        self.name_double_clicked.emit(name)

    def set_data(self, data, attributes=None):
        """
        Set given data to the views model.

        :param dict data: The data dictionary to set.
        :param list attributes: Optional list of attributes to show.
            Default None shows all found attributes.
        """
        self._get_model().set_data(data, attributes)

        self.resizeColumnToContents(0)
        self._sections_user_resized = False
        self._resize_table_view_headers()

    def update_data(self, data, attributes=None):
        """
        Update the models data without losing selection.

        :param dict data: The data dictionary to set.
        """
        indices = self.get_selected_rows()
        self._get_model().set_data(data, attributes)
        if not self._sections_user_resized:
            self.resizeColumnToContents(0)
            self._sections_user_resized = False
        self.select_rows(indices)

    def set_single_row_selection(self):
        """Turn the selection mode to one row at a time."""
        self.setSelectionBehavior(QtWidgets.QAbstractItemView.SelectRows)
        self.setSelectionMode(QtWidgets.QAbstractItemView.SingleSelection)

    def set_multi_row_selection(self):
        """Turn the selection mode to "extended" aka multi-selection."""
        self.setSelectionBehavior(QtWidgets.QAbstractItemView.SelectRows)
        self.setSelectionMode(QtWidgets.QAbstractItemView.ExtendedSelection)

    def select_row_names(self, names):
        """
        Selects all columns of the rows with the given names.
        """
        model = self._get_model()
        self._sel_model.clear()
        for name in crypy.util.str.get_string_list(names):
            row_index = model.get_index(name)
            for column_index in xrange(0, model.columnCount()):
                self._sel_model.setCurrentIndex(
                    model.index(row_index, column_index),
                    self._sel_model.Select)

    def select_rows(self, indices):
        """
        Selects rows with the given integer index.
        """
        model = self._get_model()
        self._sel_model.clear()
        for i in indices:
            for column_index in xrange(0, model.columnCount()):
                self._sel_model.setCurrentIndex(
                    model.index(i, column_index),
                    self._sel_model.Select)

    def get_selected_rows(self):
        """
        Return a list of integers of the selected list items.

        :rtype: list[int]
        """
        return list(set(i.row() for i in self.selectedIndexes()))

    def focusInEvent(self, event):
        if self.trigger_selection_on_focus_in:
            self._sel_changed()
        return super(DictionaryView, self).focusInEvent(event)

    def _sel_changed(self):
        names = set()
        cell_data = []

        model = self._get_model()
        for index in self.selectedIndexes():
            name = model.get_row_name(index.row())
            names.add(name)
            cell_data.append(model.get_cell_data(index.row(), index.column()))

        data_dicts = dict([(n, model.get_data(n)) for n in names])
        row_data_dicts = [model.get_data(n) for n in names]

        self.names_selected.emit(list(names))
        self.row_data_selected.emit(row_data_dicts)
        self.cell_selected.emit(cell_data)
        self.data_selected.emit(data_dicts)

    def _get_model(self):
        """
        Returns the views model.
        Other than .model(): Creates one if needed!

        :rtype: ListModel
        """
        if self._model is None:
            self._model = self.model_class(self)
            self.setModel(self._model)
            self._model.sort_keys = self.sort_keys
            # self._model.changed.connect(self.changed.emit)

            self._sel_model = self.selectionModel()
            self._sel_model.selectionChanged.connect(self._sel_changed)

        return self._model

    def _resize_table_view_headers(self):
        if self._resize_columns and not self._sections_user_resized:
            head = self.horizontalHeader()
            head.blockSignals(True)
            width = self.width() - head.sectionSize(0) - 30
            headcount = head.count() - 1
            for i in range(1, head.count()):
                head.resizeSection(i, width / headcount)
            head.blockSignals(False)

    def resizeEvent(self, event):
        self._resize_table_view_headers()
        return super(DictionaryView, self).resizeEvent(event)

    def _on_user_sections_resized(self):
        self._sections_user_resized = True

    def set_resize_columns(self, value=True):
        """
        Turns On/Off automatic column resizing on widget resize.
        """
        self._sections_user_resized = False
        self._resize_columns = value
        self._resize_table_view_headers()

    def showEvent(self, event):
        self._sections_user_resized = False
        return super(DictionaryView, self).showEvent(event)

    def _on_right_button_click(self):
        """
        Already gets global cursor position for you.

        No hassling with mapToGlobal in embedded widgets ...
        """
        self.right_button_clicked.emit(QtGui.QCursor.pos())


class DictionaryDialog(QtWidgets.QDialog):
    """
    Dialog to choose a key name of a given dictionary.
    """
    def __init__(self, parent=None, data=None, attributes=None,
                 title=None, preselect=None, message=None, sort_keys=True):
        super(DictionaryDialog, self).__init__(parent)
        self.chosen_name = ''
        self.chosen_names = []
        self.set_title(title or 'DictionaryDialog')

        layout = QtWidgets.QVBoxLayout(self)

        self.message_label = QtWidgets.QLabel(self)
        layout.addWidget(self.message_label)
        self.set_message(message)

        self.dict_view = DictionaryView(self)
        self.dict_view.sort_keys = sort_keys
        self.dict_view.set_data(data, attributes)

        height = self.dict_view.model().rowCount() * self.dict_view.rowHeight(0)
        self.dict_view.setMinimumHeight(min(height, 400) + 35)

        self.dict_view.set_single_row_selection()
        layout.addWidget(self.dict_view)
        self.dict_view.names_selected.connect(self._get_chosen_one)
        self.dict_view.index_double_clicked.connect(self.accept)
        if preselect:
            self.dict_view.select_row_names(preselect)

        buttons_layout = QtWidgets.QHBoxLayout()
        layout.addLayout(buttons_layout)
        self._ok_button = QtWidgets.QPushButton("OK", self)
        self._ok_button.setMinimumSize(100, 25)
        self._ok_button.clicked.connect(self.accept)
        self._cancel_button = QtWidgets.QPushButton("Cancel", self)
        self._cancel_button.clicked.connect(self.reject)
        self._cancel_button.setMinimumSize(100, 25)
        buttons_layout.addWidget(self._ok_button)
        buttons_layout.addWidget(self._cancel_button)
        buttons_layout.setAlignment(QtCore.Qt.AlignRight)

        self.place_under_cursor = True

    def _get_chosen_one(self, name_list):
        if name_list:
            self.chosen_name = name_list[0]
            self.chosen_names = name_list

    def set_title(self, title):
        """Set the dialog/window title."""
        self.setWindowTitle(title)

    def was_accepted(self):
        """
        To get rid of some crude syntax you can call the dialog
        and get if it was successful with this one::

            dialog = DictionaryDialog(self, data)
            if dialog.was_accepted():
                do_something_with(dialog.chosen_name)
        """
        self.exec_()
        return self.result() == QtWidgets.QDialog.Accepted

    def showEvent(self, event):
        width = sum([self.dict_view.columnWidth(i) for i in
                     range(self.dict_view.model().columnCount())])
        self.dict_view.setMinimumWidth(width + 35)

        if self.place_under_cursor:
            cursor_pos = QtGui.QCursor.pos()
            cursor_pos.setX(cursor_pos.x() - self.width() / 2)
            cursor_pos.setY(cursor_pos.y() - self.height() / 2)
            self.move(cursor_pos)
        return QtWidgets.QDialog.showEvent(self, event)

    def set_message(self, message_text):
        """
        Set the text of the top label widget in the dialog.
        Setting it to None or '' makes it disappear.
        """
        if message_text:
            self.message_label.setVisible(True)
            self.message_label.setText(message_text)
        else:
            self.message_label.setVisible(False)


class DictionaryButton(QtWidgets.QPushButton):
    """
    Similar to ComboBox this displays a selection but a table popup to select.
    """
    name_changed = QtCore.Signal(str)
    names_changed = QtCore.Signal(list)

    def __init__(self, parent=None, data=None, preselect=None, attributes=None,
                 dialog_title=None):
        super(DictionaryButton, self).__init__(parent)
        self._selection = preselect
        self._set_button_text(preselect)
        self._data = data
        self._attributes = attributes
        self._dialog_title = dialog_title
        self.resize_columns = False
        self._multi_selection = False
        self.clicked.connect(self._on_dialog_call)

        self.message = None
        self.sort_keys = True

    def set_multi_selection(self, state=True):
        """
        Set the Multi/Single selection behavior in the popup dialog.
        """
        self._multi_selection = state

    def set_data(self, data, attributes=None):
        """
        Set the data for the dictionary view in the popup dialog.
        """
        self._data = data
        self._attributes = attributes

    def _on_dialog_call(self):
        if self._data is None:
            raise ValueError('No data set to show a dialog!')

        dialog = DictionaryDialog(
            self, self._data, self._attributes, self._dialog_title,
            self._selection, self.message, self.sort_keys)

        if self.resize_columns:
            dialog.dict_view.resizeColumnsToContents()

        if self._multi_selection:
            dialog.dict_view.set_multi_row_selection()
        else:
            dialog.dict_view.set_single_row_selection()

        if dialog.was_accepted():
            self.set_selection(dialog.chosen_names)

    @property
    def selection(self):
        """
        Provide the currently selected name or names.
        """
        return self._selection

    def _set_button_text(self, names):
        if names is None:
            self.setText('')
        else:
            name_list = crypy.util.str.get_string_list(names)
            self.setText(', '.join(name_list))
            self.setToolTip('%i item selected:\n%s' %
                            (len(name_list), '\n'.join(name_list)))

    def set_selection(self, names):
        """
        Set the currently selected name or names.
        """
        name_list = crypy.util.str.get_string_list(names)
        if name_list == self._selection:
            return

        if name_list:
            self.name_changed.emit(name_list[0])
        else:
            self.name_changed.emit('')
        self._selection = name_list
        self.names_changed.emit(name_list)
        self._set_button_text(self._selection)


if __name__ == '__main__':
    # pylint: disable=ungrouped-imports
    from crypy.ui.widgets import _example_runner
    _example_runner.run_widgets()
