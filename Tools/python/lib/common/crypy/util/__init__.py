"""
Copyright 2001-2018 Crytek GmbH / Crytek Group. All rights reserved.
"""


def uniquify(doubles_list):
    """
    A fast order preserving list uniquification/removeDuplicates function.
    One can do list(set(myList)) but its NOT order preserving and not much faster.
    * via http://www.peterbe.com/plog/uniqifiers-benchmark

    :param list doubles_list: Input list with possible duplicates
    :return: List without double entries.
    :rtype: list
    """
    seen = {}
    result = []
    for item in doubles_list:
        if item in seen:
            continue
        seen[item] = 1
        result.append(item)
    return result


def uniquify_func(doubles_list, func):
    """
    A fast order preserving list uniquification/removeDuplicates function.
    One can do list(set(myList)) but its not order preserving and not much faster.
    * via http://www.peterbe.com/plog/uniqifiers-benchmark

    :param list doubles_list: Input list with possible duplicates
    :param function func: Function object to identify doubles.
    :return: List without double entries.
    :rtype: list
    """
    seen = {}
    result = []
    for item in doubles_list:
        marker = func(item)
        if marker in seen:
            continue
        seen[marker] = 1
        result.append(item)
    return result


if __name__ == '__main__':
    import unittest
    import test.test_uniquify
    unittest.main(test.test_uniquify, verbosity=2)
