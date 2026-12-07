"""
crypy.user_apps.finders.ps_finder

Copyright 2001-2016 Crytek GmbH / Crytek Group. All rights reserved.
"""
import crypy.reg
from os.path import exists, join
from crypy.user_apps import UserApp, AppVersion, AppFinder


class PSFinder(AppFinder):
    executable_name = 'Photoshop.exe'
    version_map = {
        8.0: 'CS',
        9.0: 'CS2',
        10.0: 'CS3',
        11.0: 'CS4',
        12.0: 'CS5',
        55.0: 'CS5.1',
        60.0: 'CS6',
        70.0: 'CC'}

    @classmethod
    def find_app(cls):
        app = UserApp("Photoshop")
        app.tags.append('2d')

        Wow6432Node = ''
        # do two loops for 32 and 64 reg version
        for _i in (0, 1):
            psreg = r'SOFTWARE%s\Adobe' % Wow6432Node

            for ver in crypy.reg.get(key='Photoshop', domain=psreg, hkey='hklm', subkey=True, silent=True):
                finalKeyName = r'%s\%s' % ('Photoshop', ver)
                path = crypy.reg.get('ApplicationPath', key=finalKeyName, domain=psreg, hkey='hklm',
                                     silent=True)
                if path and exists(path):
                    exe_path = join(path, cls.executable_name)

                    app.versions.append(AppVersion(cls._get_display_version(ver), ver, exe_path))

            Wow6432Node = r'\Wow6432Node'
        return app

    @classmethod
    def _get_display_version(cls, reg_version):
        """returns display version string from registry style entry.
        Anything below 8.0 ('CS') just returns a one digit string.

        https://forums.adobe.com/message/5425972#5425972
        """
        regFloat = float(reg_version)
        if regFloat in cls.version_map:
            return cls.version_map[regFloat]

        keys = sorted(cls.version_map.keys())
        if regFloat < float(keys[0]):
            v_display = str(int(regFloat))
        elif regFloat > keys[-1]:
            v_display = cls.version_map[keys[-1]]
        else:
            raise ValueError('Version "%s" unhandled yet!')

        return v_display


if __name__ == '__main__':
    app = PSFinder.find_app()

    print('app: %s' % app)
    print('app.name: %s' % app.name)
    print('app.tags: %s' % app.tags)
    for version in app.versions:
        print('version: %s' % version)
        print('  version.name: %s' % version.name)
        print('  version.number: %s' % version.number)
        print('  version.path: %s' % version.path)
