"""
An Excel-xml-table raw data interface.
Built on expat to have maximum performance plus maximum input flexibility.
Means we don't care about the most stuff thats coming in and only look for
certain things to collect.
You know Excel tables come with a lot of styling possibilities and we ignore
ALL of it. The actual data we DO care about is the following::

    ...
    <Worksheet name-attribute>
     <Table column-count-attribute row-count-attribute>
      <Row *index-attribute>
       <Cell *index-attribute><Data>BLA</Data></Cell>
      </Row>
     </Table>
    </Worksheet>
    ...

Where the *-attributes are optional. Anything else before or inbetween
these tags is collected within the respective parent Elements.
This way we can change a certain thing in the table and have a super lightweight
diff of the resulting files. Contrary to ANY other method. (Including editing
the file manually directly in Excel)

Copyright 2001-2019 Crytek GmbH / Crytek Group. All rights reserved.
"""
import os
import time
import traceback

from xml.parsers import expat
from crypy import log
from crypy.util import five


ENCODING = 'UTF-8'
LINEBREAK = '\n'
DEFAULT_TAG_OPEN = '<%s>%s%s'
DEFAULT_TAG_CLOSE = '</%s>' + LINEBREAK + '%s'
PROBLEMS_LOG_DIR = r'AppData\Local\Microsoft\Windows\INetCache\Content.MSO'
ESCAPINGS = (('&', '&amp;'), ('<', '&lt;'), ('>', '&gt;'), ('\"', '&quot;'),
             ('\n', '&#10;'), ('\xc2\xa0', '&#160;'))


class TAG(object):
    WORKSHEET = 'Worksheet'
    TABLE = 'Table'
    ROW = 'Row'
    CELL = 'Cell'
    DATA = 'Data'
    ssDATA = 'ss:Data'


class ATTR(object):
    NAME = 'ss:Name'
    COL_COUNT = 'ss:ExpandedColumnCount'
    ROW_COUNT = 'ss:ExpandedRowCount'
    INDEX = 'ss:Index'
    TYPE_STRING = 'ss:Type="String"'
    SPAN = 'ss:Span'


class EPXml(object):
    def __init__(self, path=None, data=None):
        self.path = path
        self.encoding = ENCODING
        self.parser = self._init_parser()

        self._root_element = None
        self._this_element = None
        self._tail_element = None
        self._last_byte_index = 0
        self._data = ''
        self._in_data_element = False

        self._parse(path, data)

        self.sheets = self._root_element._children
        self.current_sheet = self.sheets[0]

    def _init_parser(self):
        parser = expat.ParserCreate(encoding=self.encoding)
        parser.StartElementHandler = self._start_lmt
        parser.EndElementHandler = self._end_lmt
        parser.ordered_attributes = True
        parser.CharacterDataHandler = self._char_data
        return parser

    def _parse(self, path=None, data=None):
        self._stats = {'_lms_created': 0,
                       '_lms_exited': 0,
                       'parsing_time': 0.0}

        t0 = time.time()
        if path is not None and os.path.isfile(path):
            with open(self.path, 'rb') as fobj:
                self._data = fobj.read()
        elif data is not None and data != '':
            self._data = data
        else:
            raise TableParseError('Need a valid file path or xml data string!')

        try:
            self.parser.Parse(self._data)
        except Exception as error:
            print('Error parsing the data!')
            print(traceback.format_exc().strip())
            print('  CurrentLineNumber: %s' % self.parser.CurrentLineNumber)
            raise error

        self._root_element._add_data(self._cut_slice())
        self._stats['parsing_time'] = time.time() - t0
        self._data = ''

    def _start_lmt(self, name, attributes):
        """
        Called on any tag start like::
         v
         <TagName attr="sdfgsdf"> ...
        """
        if name == TAG.WORKSHEET:
            if self._root_element is None:
                self._root_element = _Element(self, tag_name='root')
                self._this_element = self._root_element

        if self._this_element is None:
            return

        self._collect_previous_data()

        element_class = tag_type_map.get(name)
        if element_class is None:
            return

        parent = self._this_element
        self._this_element = element_class(parent, attributes, name)
        self._this_element._line_nr = self.parser.CurrentLineNumber
        parent._add_child(self._this_element)
        self._stats['_lms_created'] += 1

        self._in_data_element = name in (TAG.DATA, TAG.ssDATA)

    def _end_lmt(self, name):
        """
        Called on beginings of any tag end like::
         v
         </TagName>

        Or at inline Tags at their ends::
                    v
         <InlineTag/>
        """
        if self._this_element is None:
            return

        if name in tag_type_map:
            self._in_data_element = name in (TAG.DATA, TAG.ssDATA)
            if self._in_data_element:
                # ending data element, finish off content
                self._this_element.add_to_body(self._cut_slice())
                # no need to gather more data
                self._in_data_element = False

            if self._tail_element is not None:
                if isinstance(self._tail_element, DataElement):
                    self._tail_element.set_footer(self._cut_slice())
                else:
                    self._tail_element._add_data(self._cut_slice())

            self._tail_element = self._this_element
            self._this_element = self._this_element.parent

            self._stats['_lms_exited'] += 1

    def _collect_previous_data(self):
        """
        Called on the start of a new element directs the chunk
        from the last collected byte to the current to either the
        last parent or sibling element if any.
        """
        data = self._cut_slice()
        if self._tail_element:
            if isinstance(self._tail_element, DataElement):
                self._tail_element.set_footer(data)
            else:
                self._tail_element._add_data(data)
        else:
            self._this_element._add_data(data)
        self._tail_element = None

    def _cut_slice(self):
        data = self._data[self._last_byte_index:self.parser.CurrentByteIndex]
        self._last_byte_index = self.parser.CurrentByteIndex
        return data

    def _char_data(self, data):
        if self._in_data_element:
            if not isinstance(self._this_element, DataElement):
                log.debug('Trying to push data into NON-DataElement!')
                return

            # properly add the tag data to the DataElement
            if not self._this_element._tag_data:
                self._this_element.set_tag_data(self._cut_slice())

            # tags within <data> are ignored by this callback!
            # but actually we wouldn't want those anyway! Alternatively
            # we could cut a slice when exiting Data again but that would
            # be UN-escaped raw code which would need extra handling.
            self._this_element.push_data(data)

    def get_data(self):
        """Returns the raw string data of the whole thing with all its children"""
        return self._root_element.get_data()

    def write(self, path=None):
        """Writes the binary data to disk"""
        if path is None:
            path = self.path

        result = self.get_data()

        with open(path, 'wb') as fobj:
            fobj.write(result)

    @property
    def num_worksheets(self):
        return len(self.sheets)

    def __repr__(self):
        return ('<%s %s at %s>\n  %i worksheets' %
                (self.__class__.__name__, os.path.basename(self.path or '#from Data#'),
                 hex(id(self)), len(self.sheets)))


class _Element(object):
    _indent = ''

    def __init__(self, parent, attributes=None, tag_name=None):
        self.parent = parent
        self.tag_name = str(tag_name)
        self.attributes = attributes or []

        self._line_nr = 0
        self._tag_data = ''
        self._body = ''
        self._children = []
        self._footer = ''

    def _add_child(self, item):
        self._children.append(item)

    def count(self):
        """Returns the number of child elements."""
        return len(self._children)

    def get_data(self):
        """Returns the raw data of the element and all of its children."""
        result = self._tag_data + self._body
        for child in self._children:
            result += child.get_data()
        return result + self._footer

    def get_attr(self, name):
        """Returns the value of a named attribute."""
        index = self._get_attr_index(name)
        if index is not None:
            return self.attributes[index + 1]

    def _get_attr_index(self, name):
        for i in range(0, len(self.attributes), 2):
            if self.attributes[i] == name:
                return i

    def set_attr(self, name, value):
        current_value = self.get_attr(name)
        if current_value is None:
            self._set_new_attr(name, value)
        else:
            self._set_existing_attr(name, value, current_value)

    def _set_new_attr(self, name, value):
        if not self._tag_data:
            raise AttributeError('Could not set attribute! No raw data to deal with!')
        if (not self._tag_data.strip().startswith('<' + self.tag_name) or not
                self._tag_data.rstrip().endswith('>')):
            raise AttributeError('Could not set attribute! Raw data seems invalid!')

        new_chunk = ''
        pos0 = self._tag_data.rfind('>')
        # add a space if needed
        if self._tag_data[pos0 - 1] != ' ':
            new_chunk += ' '

        # assemble the raw string
        raw_value = escape_string(str(value))
        new_chunk += str(name) + '="' + raw_value + '"'
        self._tag_data = self._tag_data[:pos0] + new_chunk + self._tag_data[pos0:]
        self.attributes.extend([name, value])

    def _set_existing_attr(self, name, new_value, current_value):
        # making sure to not mixup attr names
        _attr_marker = name + '="'
        pos0 = self._tag_data.find(_attr_marker)
        if pos0 == -1:
            raise AttributeError('Could not find attribute name in raw data!')

        pos0 += len(_attr_marker)
        chunk0 = self._tag_data[:pos0]
        pos1 = pos0 + len(escape_string(str(current_value)))
        chunk1 = self._tag_data[pos1:]

        # set the raw data
        raw_value = escape_string(str(new_value))
        self._tag_data = chunk0 + raw_value + chunk1

        # set the value in the attributes list
        index = self._get_attr_index(name)
        if isinstance(new_value, five.STRING_TYPES):
            self.attributes[index + 1] = new_value.decode(ENCODING)
        else:
            self.attributes[index + 1] = new_value

    def del_attr(self, name):
        index = self._get_attr_index(name)
        if index is None:
            raise KeyError('No attribute "%s" to delete!' % name)

        current_value = self.attributes[index + 1]
        _attr_marker = name + '="'
        pos0 = self._tag_data.find(_attr_marker)
        pos1 = pos0 + len(_attr_marker) + len(escape_string(str(current_value))) + 1
        # if we delete from end: make closing arrow catch up to tag name
        if self._tag_data[pos1] == '>' and self._tag_data[pos0 - 1] == ' ':
            pos0 -= 1
        self._tag_data = self._tag_data[:pos0] + self._tag_data[pos1:]
        del self.attributes[index:index + 2]

    def _add_data(self, data):
        if self._children:
            self._footer += data
        elif self._tag_data:
            self._body += data
        else:
            self._tag_data = data

    def _get_index(self, index):
        """
        Gets an Element from a 1-based integer index. Or None
        if there is no Element at the spot due to index-skipping.

        :rtype: _Element
        """
        index = int(index)

        if not self._children:
            return

        shifted = 0
        for _i, item in enumerate(self._children):
            if item.index is None:
                i = _i + 1 + shifted
            else:
                if item.index == index:
                    return item
                i = item.index
                shifted = i - (_i + 1)
            if i == index:
                return item

    def _show_line(self):
        import subprocess
        import crypy.user_apps.choice
        file_path = self._get_root().path
        if file_path is None:
            raise Exception('File path not set! Parsed from data?')

        app = crypy.user_apps.choice.get('text')
        subprocess.Popen([app, file_path, '-n' + str(self._line_nr)])

    def _get_root(self):
        """traverses down the parent elements to find the XML object"""
        parent = self.parent
        tries = 0
        max_tries = 10
        while not isinstance(parent, EPXml):
            tries += 1
            if tries > max_tries:
                raise RuntimeError('Could not get root!')
            parent = parent.parent
        return parent

    def get_last_index(self):
        """
        Loops over all the children elements, jumps accordingly on
        cells with an index set (leftout cells) and span attributes.
        :return: 1-based element count. Like used in Excel.
        :rtype: int
        """
        i = 0
        for child in self._children:
            if child.index is None:
                i += 1
            else:
                if child.index < i:
                    raise AttributeError(
                        'Wrong Index! (%i) Child count already passed!')
                i = child.index

        # add span to last index if set
        spandex = child._get_attr_index(ATTR.SPAN)
        if spandex is not None:
            i += int(child.attributes[spandex + 1])
        return i

    def __repr__(self):
        return '<%s Element at %s">' % (self.tag_name, hex(id(self)))


class WorksheetElement(_Element):
    def __init__(self, *args):
        super(WorksheetElement, self).__init__(*args)

        name = self.get_attr(ATTR.NAME)
        if name is None:
            raise KeyError('Could not get "%s" from Worksheet element (attributes: %s' %
                           (ATTR.NAME, self.attributes))
        self._table_index = 0

    @property
    def name(self):
        return self.get_attr(ATTR.NAME)

    @name.setter
    def name(self, new_name):
        self.set_attr(ATTR.NAME, new_name)

    @property
    def table(self):
        """
        :rtype: TableElement
        """
        return self._children[self._table_index]

    def has_one_table(self):
        return self.count() == 1

    @property
    def tables(self):
        return self._children

    def __repr__(self):
        tag = super(WorksheetElement, self).__repr__()
        return tag + '\n  "%s"' % self.name


class TableElement(_Element):
    def __init__(self, *args):
        super(TableElement, self).__init__(*args)
        self._num_columns = int(self.get_attr(ATTR.COL_COUNT))

    @property
    def rows(self):
        """
        Returns the list of rows without their proper indices. Just in the order they
        appear in the table including skipped indices.
        Use TableElement.get_index() to get a row of a certain 1-based index.

        :rtype: list
        """
        return self._children

    @property
    def num_columns(self):
        return self._num_columns

    @property
    def num_rows(self):
        return int(self.get_attr(ATTR.ROW_COUNT))

    def get_row(self, index):
        """
        Returns a certain indexed row element or None if there is no such row.
        If an index is unfilled the next filled index will have an index attribute.

        :rtype: RowElement
        """
        return self._get_index(index)

    def iter_rows_with_cells(self, minumum=1):
        for row in self._children:
            if row.count() >= minumum:
                yield row

    def add_row(self):
        """Adds an empty row element and returns it"""
        element = _new_blank_element(self, TAG.ROW)
        # get last index first
        li = self.get_last_index()

        # set index attribute if row before is empty
        row_b4 = self._get_index(li)
        if row_b4 is None:
            element.set_attr(ATTR.INDEX, li + 1)

        self._add_child(element)
        self.set_attr(ATTR.ROW_COUNT, li + 1)
        return element

    def add_row_cells(self, cell_data, index=None):
        """
        Adds a row element and feeds it with the given data

        :param list cell_data: List of strings to put into the cells.
        :param int index: Optional start index for the given data. 1-based.
        :rtype: RowElement
        """
        if not isinstance(cell_data, list):
            TypeError('add_row_cells needs a list of strings to put into cells')

        row = self.add_row()
        _last_index = len(cell_data) - 1
        indent = CellElement._indent
        for i, data in enumerate(cell_data):
            if i == _last_index:
                indent = RowElement._indent
            cell = _new_inline_element(self, TAG.CELL, None, indent)
            cell.write(data)
            row._add_child(cell)

        if index is not None:
            row._children[0].set_attr(ATTR.INDEX, index)

        return row

    def del_row(self, row):
        """
        Deletes a given row object or index from the list of rows.

        TODO: This currently does NOT correct any indexing! For example:
        Imagine there is a skipped row index 3 so that the next row has an index
        given as row 4 and a following row 5 without the index stated.
        If the row 4 is now deleted row 5 will become row 3!

        if row:
        * is last and index set
            * delete
            * set row count to last index
            return
        * else
            * has index set and next row has no index set
                * apply index to next row
            * decrease ALL following indices by 1
        * decrease row count by 1
        * delete
        """
        try:
            # row is last row and index is set
            if row is self._children[-1] and row.index is not None:
                self._children.remove(row)
                self.set_attr(ATTR.ROW_COUNT, self.get_last_index())
                return

            # row is inbetween
            else:
                list_index_next = self._children.index(row) + 1
                # has index set
                if row.index is not None:
                    next_row = self._children[list_index_next]
                    if next_row.index is None:
                        next_row.set_attr(ATTR.INDEX, row.index)
                        list_index_next += 1
                # decrease ALL following indices by 1
                for i in xrange(list_index_next, len(self._children)):
                    this_row = self._children[i]
                    if this_row.index is not None:
                        this_row.set_attr(ATTR.INDEX, this_row.index - 1)

            self.set_attr(ATTR.ROW_COUNT, self.num_rows - 1)
            self._children.remove(row)

        except ValueError:
            # try to find row from integer index
            if isinstance(row, int):
                row_index = row
                row = self.get_row(row_index)
                if row is None:
                    raise RowDeleteError(
                        'Cannot delete! Unable to find row (%i)' % row_index)
                self.del_row(row)

            elif not isinstance(row, RowElement):
                raise RowDeleteError(
                    'Cannot delete! Need RowElement type or valid row index!')
            else:
                raise RowDeleteError('Cannot delete! Already deleted?')

    def __repr__(self):
        tag = super(TableElement, self).__repr__()
        return tag + '\n  %i rows, %i columns' % (self.num_rows, self.num_columns)


class _IndexElement(_Element):
    def __init__(self, *args):
        super(_IndexElement, self).__init__(*args)

    @property
    def index(self):
        _i = self.get_attr(ATTR.INDEX)
        if _i is not None:
            return int(_i)


class RowElement(_IndexElement):
    _indent = '   '

    def __init__(self, *args):
        super(RowElement, self).__init__(*args)
        self._cell_map = None

    def __repr__(self):
        return ('<Row with %i* cells at %s">' % (self.count(), hex(id(self))))

    def iter_cells(self):
        """
        Iterates over the correctly indexed cells of this row.
        Yielding the 1-based cell index and the Cell object
         or None if there is no cell.
        """
        # : keep index as a cell count to check against
        i = 0
        max_columns = self.parent.num_columns
        shifted = 0

        for _i, cell in enumerate(self._children):
            if cell.index is None:
                i = shifted + _i + 1
                yield i, cell
            else:
                # adjust 1-based index to 0-based
                _ci = cell.index - 1
                # correct with previously shifted
                _shifted = _ci - _i - shifted

                # fill with the amount of skipped items
                for k in xrange(_shifted):
                    i = _i + k + shifted + 1
                    if i > max_columns:
                        break
                    yield i, None
                shifted = _shifted
                i = _ci + 1
                if i > max_columns:
                    break
                yield i, cell

        len_diff = max_columns - i
        if len_diff > 0:
            for _i in xrange(len_diff):
                yield (i + _i + 1), None

    def get_cells(self):
        """
        Gets the correctly indexed cells of this row.

        :return: List of cells in this row according to the parent table num_columns.
            Empty cells will be "None" in the list!
        :rtype: list
        """
        cell_list = [cell for _i, cell in self.iter_cells()]
        return cell_list

    def get_data_list(self):
        """
        Collects data from all available cells while adhering to the index attributes.
        So there is "None" for skipped cells.

        :rtype: list
        """
        data = []
        for _i, cell in self.iter_cells():
            if cell is None:
                data.append(None)
            else:
                data.append(cell.read())
        return data

    def get_cell(self, index):
        """
        Returns a certain 1-based indexed cell element or None if there is no such cell.

        If an index is unfilled the next filled index will have an index attribute.
        index = 3, [] > None
        index = 1, [data1] > data1
        index = 2, [data1] > None
        index = 1, [data1:i2] > None
        index = 2, [data1:i2] > data1
        index = 3, [data1:i2, data2] > data2

        :param int index: 1-based cell index.
        :rtype: CellElement
        """
        return self._get_index(index)

    def get_cell_data(self, index):
        """
        Fetches data from a specific 1-based cell index
        while adhering to the index attributes that the cells may have.

        :param int index: 1-based cell index.
        :rtype: str
        """
        cell = self._get_index(index)
        if cell is not None:
            return cell.read()

    def set_cell_data(self, data, index=1):
        """
        Setting an existing cell is easy
        ... Creating a new one not so. First of all this needs to be aware of
        the indexing of previous and next cells. If there is no cell in front we
        need to set the given index! If there is a following cell it needs to have
        the index removed! And even if these are handled: We can't just ADD the
        new cell to the children we need to properly insert it to the child list!
        """
        _i = 0
        previous_index, next_index = index - 1, index + 1
        previous_cell, cell, next_cell = None, None, None
        for i, this_cell in self.iter_cells():
            if i == previous_index:
                previous_cell = this_cell
            elif i == index:
                cell = this_cell
            elif i == next_index:
                next_cell = this_cell
                break
            if this_cell is not None:
                _i += 1

        # write into empty cell - creating a new one
        if cell is None:
            # ffing tailing whitespace. needs to be adjusted to surrounding elements
            if _i == 0 and len(self._children) == 0:
                if self._tag_data.strip() in ['<Row/>', '<Row />']:
                    self._tag_data = DEFAULT_TAG_OPEN % (self.tag_name, LINEBREAK, CellElement._indent)
                    self._footer = DEFAULT_TAG_CLOSE % (self.tag_name, RowElement._indent)
                indent_end = RowElement._indent
            elif _i == len(self._children):
                indent_end = RowElement._indent
                if _i == 0:
                    prev_cell = None
                else:
                    prev_cell = self._children[_i - 1]
                lb_pos = prev_cell._footer.rfind('\n') + 1
                if prev_cell._footer[lb_pos:] != CellElement._indent:
                    prev_cell._footer = prev_cell._footer[:lb_pos] + CellElement._indent
            else:
                indent_end = CellElement._indent

            cell = _new_inline_element(self, TAG.CELL, None, indent_end)
            self._children.insert(_i, cell)

            # remove indexing from next cell if any
            if next_cell is not None:
                next_cell.del_attr(ATTR.INDEX)
            # add indexing to new cell if needed
            if index != 1 and previous_cell is None:
                cell.set_attr(ATTR.INDEX, index)

        cell.write(data)
        return cell


class CellElement(_IndexElement):
    _indent = '    '

    def __init__(self, *args):
        super(CellElement, self).__init__(*args)
        self._data_element = None

    def read(self):
        """Reads the string content of its Data Element if any"""
        if self._data_element is None:
            return ''
        return self._data_element.get()

    def write(self, data):
        """
        Writes data into the cell.
        Basically passes it to its Data Element or creates one.
        """
        if self._data_element is None:
            self._add_child(DataElement(self, [u'ss:Type', u'String'], TAG.DATA))
        self._data_element.set_data(data)

    def _add_child(self, item):
        if self._data_element is None:
            self._data_element = item
            self._children.append(item)
            self._check_brackets()
        else:
            raise AlreadySetError('The Cell already has a Data Element set! %s' % self)

    def _check_brackets(self):
        if self._tag_data.rstrip().endswith('/>'):
            self._tag_data = self._tag_data.rstrip()[:-2] + '>'
            self._footer = DEFAULT_TAG_CLOSE % (self.tag_name, CellElement._indent)


class DataElement(_Element):
    _default_open = '<Data %s>' % ATTR.TYPE_STRING
    _default_close = '</Data>'

    def __init__(self, *args):
        super(DataElement, self).__init__(*args)
        self._data = u''

    def get_data(self):
        """DataElement does not need to loop children"""
        self._set_default_tags()
        return self._tag_data + self.get_raw() + self._footer

    def set_tag_data(self, data):
        self._tag_data = data

    def set_footer(self, data):
        self._footer = data

    def push_data(self, data):
        if not isinstance(data, five.STRING_TYPES):
            raise TypeError('Not a string!')

        self._data += data

    def add_to_body(self, data):
        if not self._tag_data:
            self._tag_data += data
        else:
            self._body += data

    def get(self):
        if not self._data and self._body:
            self._data = unescape_string(self._body)
        return self._data

    def get_raw(self):
        if not self._body and self._data:
            self._body = escape_string(self._data)
        return self._body

    def set_data(self, data):
        self._data = data
        self._body = escape_string(data)
        self._set_default_tags()

    def _set_default_tags(self):
        if not self._tag_data:
            self._tag_data = self._default_open
        if not self._footer:
            self._footer = self._default_close


class AlreadySetError(Exception):
    pass


class TableParseError(Exception):
    pass


class RowDeleteError(Exception):
    pass


class NoSuchElementError(Exception):
    pass


def escape_string(text):
    """
    To not confuse the xml parsers one needs to transform special xml characters
    to these ampersand-ed things...

    (code from ElementTree)
    """
    text = text.encode(ENCODING)
    for old, new in ESCAPINGS:
        if old in text:
            text = text.replace(old, new)
    return text


def unescape_string(text):
    """
    To not confuse the xml parsers one needs to transform special xml characters
    to these ampersand-ed things...

    (code from ElementTree)
    """
    for old, new in ESCAPINGS:
        if new in text:
            text = text.replace(new, old)
    text = text.decode('utf8')
    return text


def _new_blank_element(parent, tag_name, attributes=None):
    try:
        element_class = tag_type_map[tag_name]
        element = element_class(parent, attributes, tag_name)
        element._add_data(DEFAULT_TAG_OPEN % (tag_name, LINEBREAK, element._indent))
        element._footer = DEFAULT_TAG_CLOSE % (tag_name, element._indent)
        return element
    except KeyError:
        raise NoSuchElementError('No such Element Class (%s)' % tag_name)


def _new_inline_element(parent, tag_name, attributes=None, ind_end=''):
    try:
        element_class = tag_type_map[tag_name]
        element = element_class(parent, attributes, tag_name)
        element._add_data(DEFAULT_TAG_OPEN % (tag_name, '', ''))
        element._footer = DEFAULT_TAG_CLOSE % (tag_name, '') + ind_end
        return element
    except KeyError:
        raise NoSuchElementError('No such Element Class (%s)' % tag_name)


def parse(path=None, data=None):
    """
    Shortcut to get an EPXml object parsed from a path or data directly.

    :param str path: Path to a file to parse. (Overrides data arg)
    :param str data: String data to parse directly.
    :return: Instance of EPXml object.
    :rtype: EPXml
    """
    return EPXml(path, data)


tag_type_map = {
    TAG.WORKSHEET: WorksheetElement,
    TAG.TABLE: TableElement,
    TAG.ROW: RowElement,
    TAG.CELL: CellElement,
    TAG.DATA: DataElement,
    TAG.ssDATA: DataElement}


if __name__ == '__main__':
#     import unittest
#     import test.test_excel_table
#     unittest.main(test.test_excel_table, verbosity=2)
    p = r'C:\techart\build\hunt\dev\game_hunt\localization\french_xml\text_ui_book_of_monsters.xml'
    t = EPXml(p)
