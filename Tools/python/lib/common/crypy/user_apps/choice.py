"""
For the user to choose an application for a type of task.

A problem is that we cannot rely on the reg file types set up. Those can also be broken.
The basic idea is:
* through some crypy tool/module
* the user wants to open/edit a file
* of a certain type (e.g. 'text', 'code', 'image', 'xml' ...)
* crypy.user_app looks if there is an app set
    if app is available:
    * crypy.user_app calls app with given file
    or:
    * crypy.user_app asks user what app to take
    * calls chosen app with given file

Copyright 2001-2016 Crytek GmbH / Crytek Group. All rights reserved.
"""
import os

import crypy.config
from crypy import log


MSG_SET_APP = ('There is no executable for a "%s" application set yet.\n'
               'I\'ll open up a file browser now so you can select one for future use.')


def call(path, typ='text', save=False):
    """
    Call application saved in crypy config for the given typ.
    If unknown, ask for an executable.

    :param str filepath: Path to be opened by the app.
    :param str typ: Short string to identify the type of task.
    :param bool save: If set the app can be called with an inexistent path.
    """
    # if "save": the path might not be there already
    # is not: The path must exist!
    if not save and not os.path.exists(path):
        raise IOError('Cannot open inexistent path "%s"' % path)

    editorpath = get(typ)

    if os.path.isfile(editorpath):
        import subprocess
        subprocess.Popen([editorpath, path])


def get(typ='text'):
    """
    Look up the crypy config for registered "typ" application.
    If nothing found or app inexistent, ask user to pick one.

    :return: Path to the application for the given typ
    :rtype: str
    """
    if not typ:
        raise TypeError('Need a type to look up! typ:"%s"' % typ)

    app_path = crypy.config.Config().user_app_choices.get(typ, '')

    if not os.path.isfile(app_path):
        app_path = set_user_choice(typ)

    return app_path


def set_user_choice(typ='text'):
    """
    Call file browser to set executable for given type.

    So you remember how to open a 'text_app' or 'image_app' or whatever.
    You are just asked once or again if the executable is uavailable.

    :param str typ: type in terms of 'code', 'text', 'xml'... whatever app.
    :rtype: str
    """
    from CrySide import QtWidgets
    if QtWidgets.QApplication.instance() is None:
        QtWidgets.QApplication([])

    QtWidgets.QMessageBox.information(None, 'Choose a "%s" app!' % typ, MSG_SET_APP % typ)

    app_path, _ = QtWidgets.QFileDialog.getOpenFileName(
        caption='Select a "%s" application executable...' % typ,
        dir='c:/',
        filter='Executable (*.exe)(*.exe)')

    if os.path.isfile(app_path):
        user_app_dict = crypy.config.Config().user_app_choices
        user_app_dict[typ] = app_path
        crypy.config.Config().user_app_choices = user_app_dict
        log.info('Set user app for "%s" to "%s"' % (typ, app_path))
    else:
        log.error('set_user_app: Nothing set for type "%s"!' % typ)

    return app_path


if __name__ == '__main__':
    path = get('image')
    print('path: %s' % path)
