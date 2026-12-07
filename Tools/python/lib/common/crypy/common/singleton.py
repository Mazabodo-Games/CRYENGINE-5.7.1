"""
Singleton helper module.
The easies way to create a singleton is subclass from :class:`Signleton` class::

    class MySingleton(Singleton):

        def hello(self):
            print('Hello')

this will make sure only one instance of class MySingleton will be created

To access the singleton simply try to instantiate the class::

    obj = MySingleton()
    MySingleton().hello()

-------------------------------------

When you want to create singleton class, but also use metaclass, create is using this template::

    class SingletonMetaClass(type):

        def __call__(cls, *args, **kwargs):
            if not cls._instance:
                cls._instance = super(SingletonType, cls).__call__(*args, **kwargs)
            return cls._instance


    class MySingleton(object):
        __metaclass__ = SingletonMetaClass
        _instance = None

Copyright 2001-2016 Crytek GmbH / Crytek Group. All rights reserved.
"""

from .decorators import deprecated


__all__ = ["Singleton"]


class SingletonType(type):

    def __new__(cls, *args, **kwargs):
        result = super(SingletonType, cls).__new__(cls, *args, **kwargs)
        result._instance = None
        return result

    def __call__(cls, *args, **kwargs):
        if not cls._instance:
            super(SingletonType, cls).__call__(*args, **kwargs)
        return cls._instance


class Singleton(object):
    """
    Singleton base class. Using this class as a parent automatically makes sure only one instance of class is available.
    Also the instance is valid before calling :func:`__init__` so you can do something like this::

        class MySingleton(Singleton):

            def __init__(self):
                MySingleton().hello()

            def hello(self):
                print('hello!')

    """
    __metaclass__ = SingletonType

    @classmethod
    @deprecated("Please use 'ClassName()' instead.")
    def instance(cls):
        return cls()

    def __new__(cls, *args, **kwargs):
        cls._instance = super(Singleton, cls).__new__(cls, *args, **kwargs)
        return cls._instance


"""
.. docgen-meta::
    :ignore-members: SingletonType

"""
