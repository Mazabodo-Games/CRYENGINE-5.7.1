r"""
AppFinder for Substance Designer/Painter

..Note: Substance painter doesn't seem to write it's install directory
    to the registry, so we don't currently have a reliable way of locating it.
    meanwhile we expect the user to have it installed in default PROGRAMFILES.

Other means of getting the location could involve searching for installed
icons here:
Substance Painter 2.exe
HKEY_CLASSES_ROOT\SubstancePainter2Project\DefaultIcon
HKEY_CLASSES_ROOT\SubstancePainter2Project\shell\open\command
HKEY_LOCAL_MACHINE\SOFTWARE\Classes\SubstancePainter2Project\DefaultIcon
HKEY_LOCAL_MACHINE\SOFTWARE\Classes\SubstancePainter2Project\shell\open\command

Substance Designer.exe
HKEY_CLASSES_ROOT\SubstanceArchive\shell\edit\command
HKEY_CLASSES_ROOT\SubstanceDesignerDocument\shell\edit\command
HKEY_LOCAL_MACHINE\SOFTWARE\Classes\SubstanceArchive\shell\edit\command
HKEY_LOCAL_MACHINE\SOFTWARE\Classes\SubstanceDesignerDocument\shell\edit\command

Copyright 2001-2016 Crytek GmbH / Crytek Group. All rights reserved.
"""
import os.path

import crypy.file
from crypy.user_apps import UserApp, AppVersion, AppFinder


_COMPANY = 'Allegorithmic'
_APPNAME = 'substance'
_FLAVOURS = ['designer', 'painter']


class SubstanceFinder(AppFinder):

    @classmethod
    def find_app(cls):
        app = UserApp(_APPNAME.title())
        app.tags.append('2d')
        app.tags.append('texture')

        company_dir = os.path.join(os.environ['PROGRAMFILES'], _COMPANY)
        if os.path.exists(company_dir):
            for appdir in crypy.file.get_folders(company_dir, fullpath=True):
                for exename in crypy.file.get(appdir, ext='exe', strip_ext=True):
                    parts = exename.split()
                    if parts[0].lower() == _APPNAME and parts[1].lower() in _FLAVOURS:
                        exe_path = os.path.join(appdir, exename + '.exe')

                        try:
                            full_version = crypy.file.get_version(exe_path)
                            ver = ' '.join([parts[1].title(), full_version.split('.', 1)[0]])
                        except Exception:
                            full_version = '0'
                            ver = parts[1].title()

                        app.versions.append(AppVersion(ver, full_version, exe_path))
        return app


if __name__ == '__main__':
    app = SubstanceFinder.find_app()

    print('app: %s' % app)
    print('app.name: %s' % app.name)
    print('app.tags: %s' % app.tags)
    for version in app.versions:
        print('version: %s' % version)
        print('  version.name: %s' % version.name)
        print('  version.number: %s' % version.number)
        print('  version.path: %s' % version.path)

    print('app.newest_version: %s' % app.newest_version.name)
    print('  version.number: %s' % app.newest_version.number)
