"""
Copyright 2001-2016 Crytek GmbH / Crytek Group. All rights reserved.
"""
from crypy.user_apps.finders import (
    ps_finder, max_finder, maya_finder, substance_finder)
from crypy.util import five


__all__ = ['ps_finder', 'max_finder', 'maya_finder', 'substance_finder']

if __name__ == '__main__':
    import crypy.user_apps.user_app
    import jsonpickle
    import json
    from pprint import pprint

    for name, app in five.iteritems(
            crypy.user_apps.user_app.UserAppManager()._user_apps):
        serialized = jsonpickle.encode(app)
        pprint(json.loads(serialized))
