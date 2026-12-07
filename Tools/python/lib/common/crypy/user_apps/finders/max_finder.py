"""
Copyright 2001-2016 Crytek GmbH / Crytek Group. All rights reserved.
"""
import os.path

import crypy.reg
from crypy.user_apps import UserApp, AppVersion, AppFinder
APPNAME = '3dsMax'
EXE_NAME = '%s.exe' % APPNAME.lower()


class MaxFinder(AppFinder):
    executable_name = EXE_NAME

    @classmethod
    def find_app(cls):
        app = UserApp(APPNAME)
        app.tags.append('3d')

        maxreg = 'SOFTWARE\\Autodesk'
        versions = []
        for key in crypy.reg.get(key=APPNAME, domain=maxreg, hkey='hklm',
                                 subkey=True, silent=True) or []:
            try:
                _fkey = float(key)
            except Exception:
                continue
            versions.append(key)

        # for the different possible spots in reg collect version and key
        lookup_tuples = []
        for ver in versions:
            thiskey = r'%s\%s' % (APPNAME, ver)
            # workaround for older Max versions language specific reg layout
            # with these 'MAX-1:' subkeys
            if float(ver) < 15.0:
                subkeys = crypy.reg.get(key=thiskey, domain=maxreg, hkey='hklm',
                                        subkey=True, silent=True) or []
                subkeys = [k for k in subkeys if k.startswith('MAX-1:')]
                for key in subkeys:
                    langkey = r'%s\%s\%s' % (APPNAME, ver, key)
                    lookup_tuples.append((ver, langkey))
            else:
                lookup_tuples.append((ver, thiskey))

        # and look them up in one go
        for version, key in lookup_tuples:
            value = crypy.reg.get('Installdir', key=key, domain=maxreg,
                                  hkey='hklm', silent=True)
            if value is None:
                continue
            exepath = os.path.join(value, cls.executable_name)
            if not os.path.exists(value):
                continue

            v_display = crypy.reg.get('ProductName', key=key, domain=maxreg,
                                      hkey='hklm', silent=True)
            v_display = v_display.rsplit(None, 1)[-1]

            app.versions.append(AppVersion(
                name=v_display,
                number=version,
                path=exepath))

        return app


def get_app():
    return MaxFinder.find_app()


if __name__ == '__main__':
    app = MaxFinder.find_app()

    print('app: %s' % app)
    print('app.name: %s' % app.name)
    print('app.tags: %s' % app.tags)
    for version in app.versions:
        print('version: %s' % version)
        print('  version.name: %s' % version.name)
        print('  version.number: %s' % version.number)
        print('  version.path: %s' % version.path)
