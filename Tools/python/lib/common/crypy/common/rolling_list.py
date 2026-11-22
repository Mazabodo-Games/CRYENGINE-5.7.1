"""
Copyright 2001-2017 Crytek GmbH / Crytek Group. All rights reserved.
"""
from crypy.util.five import STRING_TYPES


class RollingList(list):
    """
    Limited, unique, ordered list object for things like "Recent Files Lists".
    Adding an item will look up the existing entries and sort it first if it's already listed.
    """
    def __init__(self, items=None, max_items=10):
        super(RollingList, self).__init__()
        self._max_items = max_items
        self.set_items(items)

    def __add__(self, items):
        items = self._ensure_list(items)
        this_list = list(self) + items
        this_list = self._uniquify(this_list)
        return RollingList(this_list, self._max_items)

    def __iadd__(self, items):
        items = self._ensure_list(items)
        this_list = list(self) + items
        this_list = self._uniquify(this_list)
        self.set_items(this_list)
        return self

    def __setslice__(self, i1, i2, items):
        items = self._ensure_list(items)
        this_list = list(self)
        this_list.__setslice__(i1, i2, items)
        self.set_items(this_list)

    def append(self, item):
        """
        Adds one or more items to the list,
        moving them up in the list if already listed

        :param str item: Item to be added.
        """
        items = self._ensure_list(item)

        # no shuffling needed if we put as many items as max_items
        if len(items) >= self._max_items:
            self.set_items(items)
            return

        this_list = list(self)
        for item in reversed(items):
            if this_list and this_list[0] == item:
                continue
            if item in this_list:
                this_list.remove(item)
            this_list.insert(0, item)
        self.set_items(this_list)

    def insert(self, index, item):
        items = self._ensure_list(item)
        this_list = list(self)
        this_list[index:0] = items
        self.set_items(this_list)

    def extend(self, items):
        self.__iadd__(items)

    def set_items(self, items):
        """
        Sets the listed items according to the max_items

        :param list items: Items to replace the current items with.
        """
        items = self._ensure_list(items)
        self.truncate(len(items))
        super(RollingList, self).__setslice__(0, self._max_items, items)

    def truncate(self, to_index):
        """
        Pops/deletes the list and keeps the indices up to the given number.

        :param int to_index: Number of index to cut the list down to.
        """
        # To prevent loops we avoid using setslice like: self[:] = self[:to_index]
        for i in reversed(range(to_index, len(self))):
            self.pop(i)

    def clear(self):
        """
        Empties the list
        """
        # To prevent loops we avoid using setslice like self[:] = []
        self.truncate(0)

    def _ensure_list(self, items):
        """
        Tries to make a max_items-truncated list of what you put into it.

        :rtype: list
        """
        if isinstance(items, list):
            items = self._uniquify(items)
            return items[:self._max_items]
        elif items is None:
            return []
        elif isinstance(items, STRING_TYPES):
            return [items]
        elif isinstance(items, (tuple, set)):
            items = self._uniquify(items)
            return list(items)[:self._max_items]
        else:
            raise TypeError('invalid item type fed: %s %s' % (str(items, type(items))))

    def _uniquify(self, items):
        result = []
        seen = set()
        for item in items:
            if item in seen:
                continue
            seen.add(item)
            result.append(item)
        return result

    @property
    def max_items(self):
        """
        Gets maximum number of items the list holds

        :rtype: int
        """
        return self._max_items

    @max_items.setter
    def max_items(self, num_items):
        """
        Sets maximum number of items the list holds. Minimum 1.

        :param int num_items:
        """
        if not isinstance(num_items, int):
            raise TypeError('RollingList needs integer for max_items! (not "%s")' % type(num_items))
        if num_items < 1:
            raise ValueError('RollingList has at least 1 max_items')

        self.truncate(num_items)
        self._max_items = num_items


if __name__ == '__main__':
    import unittest
    import crypy.test.test_rolling_list
    unittest.main(crypy.test.test_rolling_list, verbosity=2)
