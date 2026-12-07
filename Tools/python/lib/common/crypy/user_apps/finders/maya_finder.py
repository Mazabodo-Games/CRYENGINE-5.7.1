"""
Copyright 2001-2016 Crytek GmbH / Crytek Group. All rights reserved.
"""
import os
import crypy.reg
import crypy.path_iter
from crypy.user_apps import UserApp, AppVersion, AppFinder


ADSK_DEFAULT_PATH = os.path.join(os.environ['PROGRAMFILES'], 'Autodesk')
ADSK_REG_PATH = 'SOFTWARE\\Autodesk'
APPNAME = 'maya'
EXE_NAME = '%s.exe' % APPNAME


class MayaFinder(AppFinder):

    @classmethod
    def find_app(cls):
        app = UserApp(APPNAME.title())
        app.tags.append('3d')

        # browse maya versions via registry
        for version in crypy.reg.get(key=app.name, domain=ADSK_REG_PATH,
                                     hkey='hklm', subkey=True, silent=True):
            if version == 'Capabilities':
                continue

            key = '\\'.join([app.name, version, 'Setup', 'InstallPath'])
            install_loc = crypy.reg.get('MAYA_INSTALL_LOCATION', key, ADSK_REG_PATH,
                                        'hklm', silent=True) or ''
            if os.path.isdir(install_loc):
                app.versions.append(AppVersion(
                    name=str(version),
                    number=version,
                    path=os.path.join(install_loc, 'bin', EXE_NAME)))

        # browse maya versions default install dir
        reg_paths = [v.path for v in app.versions]
        for item in crypy.path_iter.dirs(ADSK_DEFAULT_PATH):
            if not item.name.lower().startswith(APPNAME):
                continue
            try_path = item.join('bin', EXE_NAME)
            if try_path in reg_paths:
                continue
            if not os.path.isfile(try_path):
                continue
            version = item.name[len(APPNAME):].strip()
            if version.isdigit():
                app.versions.append(AppVersion(
                    name=version,
                    number=int(version),
                    path=try_path))
        return app


def get_app():
    return MayaFinder.find_app()


if __name__ == '__main__':
    app = MayaFinder.find_app()

    print('app: %s' % app)
    print('app.name: %s' % app.name)
    print('app.tags: %s' % app.tags)
    for version in app.versions:
        print('version: %s' % version)
        print('  version.name: %s' % version.name)
        print('  version.number: %s' % version.number)
        print('  version.path: %s' % version.path)
