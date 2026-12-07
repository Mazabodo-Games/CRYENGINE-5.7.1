"""
Module holding all extra decorators

Copyright 2001-2016 Crytek GmbH / Crytek Group. All rights reserved.
"""
import sys
import warnings
import crypy.util.str

# need to enable DeprecationWarnings
warnings.simplefilter("default", DeprecationWarning)


class deprecated(object):
    """
    This is a decorator which can be used to mark functions
    as deprecated. It will result in a warning being emitted
    when the function is used.

    Example::

     @deprecated("Please use SomeClass.new_func() instead!")
     def oldFunc(self, value):
         self.new_func(value)

    .. important:: You have to call() this decorator! Otherwise it won't work!
    """

    def __init__(self, message=""):
        """
        Initialize the decorator

        :param str message: Optional message to display together with default warning
        """
        self._message = message

    def __call__(self, f):
        def wrapped_f(*args, **kwargs):
            caller_frame = sys._getframe(1)
            file_link = crypy.util.str.make_editor_file_link(
                caller_frame.f_code.co_filename, caller_frame.f_lineno)
            msg = ('%s: Call to deprecated function "%s()"!\n  %s\n  %s\n'
                   % (DeprecationWarning.__name__, f.__name__, file_link, self._message))
            sys.stderr.write(msg)
            return f(*args, **kwargs)

        wrapped_f.__name__ = f.__name__
        wrapped_f.__doc__ = f.__doc__
        wrapped_f.__dict__.update(f.__dict__)
        return wrapped_f


def classproperty(func):
    """
    Class level property descriptor, for class static properties.

    ::

        from crypy.common.decorators import classproperty

        class SomeClass(object):
            __instance = None

            @classproperty
            def instance(self):
                if Loader.__instance is None:
                    Loader.__instance = Loader()
                return Loader.__instance

            def __init__(self):
                self.some_value = 42

        >>> SomeClass.instance.some_value
        42
    """
    if not isinstance(func, (classmethod, staticmethod)):
        func = classmethod(func)

    return _ClassPropertyDescriptor(func)


class _ClassPropertyDescriptor(object):

    def __init__(self, fget, fset=None):
        self.fget = fget
        self.fset = fset

    def __get__(self, obj, klass=None):
        if klass is None:
            klass = type(obj)
        return self.fget.__get__(obj, klass)()

    def __set__(self, obj, value):
        if not self.fset:
            raise AttributeError("can't set attribute")
        type_ = type(obj)
        return self.fset.__get__(obj, type_)(value)

    def setter(self, func):
        if not isinstance(func, (classmethod, staticmethod)):
            func = classmethod(func)
        self.fset = func
        return self
