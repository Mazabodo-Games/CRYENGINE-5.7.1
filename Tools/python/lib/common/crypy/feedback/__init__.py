"""
User feedback collection stuff. Talks to the mongoDB and sends mails when there is specific input.

Copyright 2001-2016 Crytek GmbH / Crytek Group. All rights reserved.
"""
import os
import sys
import datetime
import threading
from functools import partial

import crypy.config
from crypy import log


def ping(name):
    """
    pings the db to increase 'count' on entry 'name'

    :param str name: Name of the count entry the db is pinged to increase.
    """
    threading.Thread(target=partial(_ping, name, 'count')).start()


def positive(name):
    """
    pings the db to increase 'pos' feedback count on entry 'name'

    :param str name: Name of the count entry the db is pinged to increase.
    """
    threading.Thread(target=partial(_ping, name, 'pos')).start()


def negative(name):
    """
    pings the db to increase 'neg' feedback count on entry 'name'

    :param str name: Name of the count entry the db is pinged to increase.
    """
    threading.Thread(target=partial(_ping, name, 'neg')).start()


def _ping(name, attr):
    """
    Connects to the mongodb and pings it to increase a named count value
    in todays ping list together with a sys/platform setting.

    :param str name: name of the tool/action/feature
    :param str attr: name of the attribute to increase
    """
    today = str(datetime.date.today())
    platform = os.path.basename(sys.executable).lower()
    platform = 'standalone' if platform in ['python.exe', 'pythonw.exe'] else platform
    try:
        import pymongo
        client = pymongo.MongoClient(crypy.config.Config().db_host)
        today_collection = client['feedback'][today]
        today_collection.update_one({'name': name, 'sys': platform}, {'$inc': {attr: 1}}, upsert=True)
        client.close()
    except Exception:
        # this should fail silently
        pass


def show(typ=None, feature=None, title='', ver=None, parent=None):
    """
    Opens up a dialog to OK posting feedback or
    actually write something to be sent to TA team.

    :param str typ: type of feedback in strings like 'positive' or 'negative'
    :param str feature: name of feature to give feedback to. Like 'myAwesomeTool'
    :param str ver: version nr of the feature. Currently only displayed in Feedback window.
    :param str title: optional to override the title being built from "Feature" + "version"
    :param QWidget parent: to have the dialog parented to a given Qt Object
    """
    import feedback_tool
    feedback_tool.show(typ, feature, title, ver, parent)


def _test():
    show('good', feature='Feedback Window', ver=0.1)


if __name__ == '__main__':
    _test()
