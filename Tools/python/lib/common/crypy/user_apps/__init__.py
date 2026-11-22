"""
Copyright 2001-2016 Crytek GmbH / Crytek Group. All rights reserved.
"""
import subprocess
import crypy.config
from crypy import log
from os.path import exists
from crypy.user_apps.user_app import UserApp, AppVersion, AppFinder, UserAppManager
from crypy.user_apps.finders import *


def get_apps_with_tag(tag):
    """
    Retreive a list of apps tagged with the specified string.

    :param tag: The string tag to search for.
    :type tag: str
    :return: A list of :class:`crypy.user_apps.user_app.UserApp` with the given tag.
    :rtype: list
    """
    return UserAppManager().get_apps_with_tag(tag)


def get_app(name):
    """
    Retreive an app by name.

    :param name: A string of the application name.
    :type name: str
    :return: An instance of the :class:`crypy.user_apps.user_app.UserApp`.
    :rtype: crypy.user_apps.user_app.UserApp
    """
    return UserAppManager().get_app(name)


def add_local_app(app_name, path, version=None, version_name=None):
    """

    :param app_name: Name of the application
    :param path: Path to executable file
    :param version: Number version to distinguish from other app versions [optional]
    :param version_name: Name of the version [optional]

    """
    UserAppManager().add_local_app(app_name, path, version, version_name)
