"""
five is a stripped down six with the most commonly used Python2/3 wrappers.

Copyright 2001-2020 Crytek GmbH / Crytek Group. All rights reserved.
"""
import sys

PY3 = sys.version_info.major == 3
PY2 = sys.version_info.major == 2

INTEGER_TYPES = (int,) if PY3 else (int, long)
STRING_TYPES = (str,) if PY3 else (basestring,)
if PY3:
    def iteritems(dictionary, **kwargs):
        return iter(dictionary.items(**kwargs))
else:
    def iteritems(dictionary, **kwargs):
        return dictionary.iteritems(**kwargs)


if __name__ == '__main__':
    pass
