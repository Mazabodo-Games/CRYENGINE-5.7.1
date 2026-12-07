"""
Copyright 2001-2020 Crytek GmbH / Crytek Group. All rights reserved.
"""
import re
import itertools
from crypy.util.five import STRING_TYPES

IDX_a, IDX_z, IDX_A, IDX_Z = 97, 122, 65, 90
BYTES_UNITS = ('bytes', 'KB', 'MB', 'GB', 'TB', 'PB', 'EB', 'ZB')
ABC_LOWER = ''.join(chr(i) for i in range(IDX_a, IDX_z + 1))
ABC_UPPER = ''.join(chr(i) for i in range(IDX_A, IDX_Z + 1))


def remove_prefix(string, prefix):
    """
    Removes passed prefix from a given string.

    :param str string: String to remove the prefix on
    :param str prefix: The prefix to remove
    :return: The string with the prefix removed.
    :rtype: str
    """
    if string.startswith(prefix):
        return string[len(prefix):]
    return string


def ensure_prefix(string, prefix):
    """
    Adds a given prefix if it's not already there

    :param str string: The input string
    :param str prefix: The prefix to check for.
    :rtype: str
    """
    if not string.startswith(prefix):
        string = prefix + string
    return string


def get_human_time_string(value, decimals=0):
    """
    Human readable time values. Given a float/int of seconds creates a string like:
    1 minute
    3 weeks
    5 seconds
    :param float value: input value in seconds
    :param int decimals: number of digits after a comma, default is 0: no comma, no digits
    :rtype: str
    """
    for item_name, item_value in _get_time_map():
        frac = value / item_value
        if frac >= 1:
            break

    rounded = round(frac, decimals)
    if decimals:
        string_temp = '%.{}f %ss'.format(decimals)
    else:
        item_name = add_plural_s(item_name, rounded)
        string_temp = '%i %s'

    return string_temp % (rounded, item_name)


human_time = get_human_time_string


def get_human_size_string(size, decimals=2):
    """
    From a number of bytes creates a human readable size description like:
      44 bytes, 42.3 MB, or 353.23 KB

    :param int size: Number of bytes.
    :param int decimals: digits after the comma if any
    :rtype: str
    """
    for name in BYTES_UNITS:
        if size < 1024.0:
            break
        size /= 1024.0
    size = round(size, decimals)
    if not size % 1:
        size = int(size)
    return '%s %s' % (size, name)


human_size = get_human_size_string


def to_bool(string, strict=False):
    """
    Tries to decode a string to a boolean value.
    Raises a ValueError if strict is specified and unsuccessful otherwise returns false.

    :param string: String to decode
    :type string: str
    :return: Decoded value
    :rtype: bool
    """
    if not isinstance(string, STRING_TYPES):
        raise TypeError

    try:
        i = int(string)
        return i != 0
    except ValueError:
        pass

    try:
        f = float(string)
        return f != 0
    except ValueError:
        pass

    if string.lower() in ('true', 'yes', 'on'):
        return True
    if not strict or string.lower() in ('false', 'no', 'off'):
        return False

    raise ValueError("Could not decode \"" + string + "\" to boolean value")


def to_typed_value(string, strict=False):
    """
    Tries to decode a string to a typed value. Supported types: int, float, bool
    Raises a ValueError if unsuccessful.

    :param string: String to decode
    :type string: str
    :return: Decoded value
    :rtype: int, float, bool
    """
    if not isinstance(string, STRING_TYPES):
        raise TypeError('Incoming value not a string! (%s) %s' %
                        (str(string), type(string)))

    try:
        if '.' in string or string.endswith('f'):
            return float(string.rstrip('f'))
        else:
            return int(string)
    except ValueError:
        try:
            return to_bool(string, True)
        except ValueError:
            if strict:
                raise ValueError("Could not decode \"" + string + "\" to int, float, or boolean value")
            else:
                return string


def make_pretty_name(string):
    """
    Inserts spaces and adjusts casing of camelCased input.

    lowercased > Lowercased
    camelCased > Camel Cased
    under_scored > Under Scored
    ThePrettyNAME > The Pretty NAME

    :param str string: String to convert.
    :return: converted string
    :rtype: str
    """
    # separate camelCase
    string = re.sub(r'((?<=[a-z])[A-Z]|(?<!\A)[A-Z](?=[a-z]))', r' \1', string)
    # convert underscore to space:
    string = string.replace('_', ' ')
    # Make sure first letter is uppercase
    string = ' '.join([w[0].upper() + w[1:] for w in string.split()])
    return string


def add_plural_s(string, data):
    """
    According to some data this returns a given string with an s at the end or not.
    The actual code here is "'s'[:count != 1]" that's it. Because I always forget how it was:
    here's a function!

    add_plural_s('banana', 0) > 'bananas'
    add_plural_s('banana', 1) > 'banana'
    add_plural_s('banana', 23) > 'bananas'

    :param str string: Text to add an "s" to.
    :param int data: Some data that we can get a count from.
    :rtype: str
    """
    if isinstance(data, (tuple, list, set, dict)):
        count = len(data)
    else:
        try:
            count = int(data)
        except ValueError:
            raise ValueError('Unable to find the count of "%s"' % str(data))
    return string + 's'[:count != 1]


def make_editor_file_link(file_path, line_nr, function_name=None):
    """
    Given at least a file path and a line number: create a string that code editors
    turn into a clickable link bringing you directly to the file at the given line.

    :param str file_path: Path to the file to mention.
    :param int line_nr: Line number to link to.
    :param str function_name: Optional ', in ...' part appended to the string.
    :rtype: str
    """
    if not function_name:
        function_name = ''
    else:
        function_name = ', in %s' % function_name
    return 'File "%s", line %s%s' % (file_path, line_nr, function_name)


def remove_suffix(string, suffix):
    """
    Removes passed suffix from a given string.

    :param str string: String to remove the suffix on.
    :param str suffix: The suffix to remove.
    :return: The string with the suffix removed.
    :rtype: str
    """
    if string.endswith(suffix):
        return string[:-len(suffix)]
    return string


def ensure_suffix(string, suffix):
    """
    Adds a given suffix if it's not already there

    :param str string: The input string.
    :param str suffix: The suffix to check for.
    :rtype: str
    """
    if not string.endswith(suffix):
        string += suffix
    return string


def get_copyright():
    import datetime
    return ('Copyright 2001-%i Crytek GmbH / Crytek Group. All rights reserved.'
            % datetime.date.today().year)


def get_trailing_digits(string):
    """
    Extracts any integer number at the end of a given string.

    :param str string: Input string to check for ending number.
    :return: String with digits if any. '' if none.
    :rtype: str
    """
    try:
        return re.search('\d+$', string).group()
    except AttributeError:
        return ''


def get_free_name(name, search_list, separator=''):
    """
    Takes a name and a list of names. If name is present in list this finds an
    open spot by adding a number or incrementing a found number at the end of the string.
    Otherwise it just returns the name string.

    .. note:: Name occurences with higher numbers as the first found free one
     will simply be ignored! Use get_unique_name to find a new last name at end of the list.

    :param str name: Name to search for.
    :param list search_list: List of current entries to look the name up.
    :param str separator: String to put between a blank name and number.
    :return: Found free name.
    :rtype: str
    """
    if name not in search_list:
        return name

    trailing_digits = get_trailing_digits(name)
    if trailing_digits:
        # TODO: make use of incoming leading zeros on the trailing number?
        # try:
        #     leading_zeros = re.search('^0+', trailing_digits).group()
        # except AttributeError:
        #     leading_zeros = ''

        base_name = name[:-len(trailing_digits)]
        number = int(trailing_digits) + 1
    else:
        base_name = name + separator
        number = 2

    try_name = base_name + str(number)
    while try_name in search_list:
        number += 1
        try_name = base_name + str(number)

    return try_name


def get_unique_name(name, search_list, separator=''):
    """
    Similar to get_free_name() this tries to mimic the behaviour of
    the Maya renaming method by fining the last occurence of a given
    base name. It will skip gaps in the list of names + numbers Like::

     # note the missing "test2"!
     result = get_unique_name('test1', ['test1', 'test3'])
     result => 'test4'

    :param str name: Name to search for.
    :param list search_list: List of current entries to look the name up.
    :param str separator: String to put between a blank name and number.
    :return: Found free name.
    :rtype: str
    """
    if name not in search_list:
        return name

    trailing_digits = get_trailing_digits(name)
    if trailing_digits:
        base_name = name[:-len(trailing_digits)]
        number = int(trailing_digits) + 1
    else:
        base_name = name + separator
        number = 2

    others_with_basename = [n for n in search_list if n.startswith(base_name)]
    others_with_basename.sort()
    others_last = others_with_basename[-1]
    others_last_number = get_trailing_digits(others_last)

    if others_last_number:
        try_name = base_name + str(int(others_last_number) + 1)
    else:
        try_name = base_name + str(number)
        while try_name in search_list:
            number += 1
            try_name = base_name + str(number)

    return try_name


def get_string_list(list_or_string):
    """
    Makes sure you get an iterable list of strings from the input.

    :param (str, list, tuple, set) list_or_string: Input value as string or iterable with strings.
    :rtype: list
    """
    if isinstance(list_or_string, STRING_TYPES):
        return [list_or_string]

    if isinstance(list_or_string, (tuple, set)):
        string_list = list(list_or_string)
    elif not isinstance(list_or_string, list):
        raise TypeError('Cannot make string list from type "%s"' % type(list_or_string))
    else:
        string_list = list_or_string

    for item in string_list:
        if not isinstance(item, STRING_TYPES):
            raise TypeError('Cannot make string list! Found wrong type "%s"' % type(item))

    return string_list


_TIME_MAP = None


def _get_time_map():
    """
    Builds and returns a best estimated time map containing tuples of
    time_range_name and amounts_of_seconds in each range::

        [('year', 31536000.0), ('month', 2628000.0),
         ('week', 604800.0), ('day', 86400.0), ('hour', 3600.0),
         ('minute', 60.0), ('second', 1.0)]

    :rtype: list
    """
    global _TIME_MAP
    if _TIME_MAP is None:
        names = ['second', 'minute', 'hour', 'day', 'week', 'month', 'year']
        _TIME_MAP = []
        this_val = 1
        # until weeks, the amounts of seconds is definite
        for i, factor in enumerate([1, 60, 60, 24, 7]):
            this_val = this_val * factor
            _TIME_MAP.insert(0, (names[i], float(this_val)))
        # but for years its around 365 days
        _TIME_MAP.insert(0, (names[-1], _TIME_MAP[1][1] * 365))
        # and simply around 12 months a year
        _TIME_MAP.insert(1, (names[-2], _TIME_MAP[0][1] / 12))
    return _TIME_MAP


def get_diff_sequences(a, b):
    """
    From 2 strings of changed texts returns 2 lists with equal/changed info.

    For each chunk of text there's a tuple with bool flag + according string::

        s1, s2 = get_diff_sequences('A banana', 'Banana!')
        >>> s1
        [(1, 'A b'), (0, 'anana')]
        >>> s2
        [(1, 'B'), (0, 'anana'), (1, '!')]

    so you can loop through the sequences like::

        for is_changed, chunk in s1:
            if is_changed:
                highlight(chunk)
            else:
                treat_normal(chunk)


    :param str a: First string.
    :param str b: Second string to compare to a.
    :return: Tuple of 2 lists of tuples with a "changed" bool and a string chunk
    :rtype: tuple[list[tuple[bool, str]]]
    """
    import difflib
    s_a, s_b = [], []
    i = j = 0
    s = difflib.SequenceMatcher(None, a, b)
    for ai, bj, size in s.get_matching_blocks():
        if i < ai and j < bj:  # replace
            s_a.append((1, a[i:ai]))
            s_b.append((1, b[j:bj]))
        elif i < ai:  # delete
            s_a.append((1, a[i:ai]))
        elif j < bj:  # insert
            s_b.append((1, b[j:bj]))

        i, j = ai + size, bj + size
        if size:  # equal
            s_a.append((0, a[ai:i]))
            s_b.append((0, b[bj:j]))
    return s_a, s_b


def get_random(length=32):
    """Constructs random upper & lower case letters string of given length"""
    letters = ABC_LOWER + ABC_UPPER
    return ''.join(generate_random_from(length, letters))


def get_random_lower(length=32):
    """Constructs random lower case letters string of given length"""
    return ''.join(generate_random_from(length, ABC_LOWER))


def get_random_upper(length=32):
    """Constructs random upper case letters string of given length"""
    return ''.join(generate_random_from(length, ABC_UPPER))


def generate_random_from(length, letters):
    """Generates random string of given length from given letters"""
    import random
    return (random.choice(letters) for _ in itertools.repeat(None, length))


def get_proper_case(name, names_list):
    """
    Parse list of available names to find correctly cased name.

    :param str name: Arbitrary cased string name to look for.
    :param list names_list: List of available string names.
    :return: String name with the case found among given names.
    :rtype: str
    """
    _name = name.lower()
    for item in names_list:
        if item.lower() == _name:
            return item
    return name


if __name__ == '__main__':
    import crypy.test.test_util_string
    import unittest
    unittest.main(crypy.test.test_util_string, verbosity=2)
