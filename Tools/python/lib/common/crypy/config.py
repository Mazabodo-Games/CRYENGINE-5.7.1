"""
Copyright 2001-2016 Crytek GmbH / Crytek Group. All rights reserved.
"""
import sys

import os.path

from crypy import log
from crypy import paths
from crypy import settings
from crypy.common import Singleton
from crypy.util import cfg_parser, five


class _ConfigSettings(settings.SettingsClass):
    default_log_level = -1
    default_log_level_ = settings.IntSetting(scope=settings.EScope.HostType)
    user_app_choices = {}
    user_app_choices_ = settings.DictSetting(save_if_default=True)


class Config(Singleton):
    """
    Gets the projects settings from the config file and
    amends it with user preferences. Like editor path and changed debug level and ...
    """

    def __init__(self):
        super(Config, self).__init__()
        self._callbacks = {}
        self._default_doc_url = 'http://docs.cryengine.com'
        self._default_reg_domain = ''
        self._default_log_level = None
        self._feedback = True
        self._error_tracking = True
        self._db_host = ''
        self._default_mailto = ''
        self._default_mail_ext = ''
        self._feedback_msg_bad = ''
        self._feedback_msg_good = ''
        self._feedback_msg = ''
        self._user_app_choices = ''
        self._smtpsrv = ''

        # amend variables with the ones in crypy.cfg file
        cfg_path = os.path.join(paths.get_lib(), 'crypy', 'crypy.cfg')
        if not os.path.exists(cfg_path):
            log.error('Cannot access crypy.cfg! file missing! %s' % cfg_path)
        else:
            cfg = cfg_parser.parse(cfg_path)
            # write all the things in the dict to the obj
            for attribute, value in five.iteritems(cfg):
                setattr(self, "_%s" % attribute, value)

    def __call_callbacks(self, old_value, new_value):
        # To make our life easier, here we determine caller name from python stack,
        # so we know exactly what property has been changed and we don't need
        # to pass it along or create separate callback calls for every property.
        caller_name = sys._getframe(1).f_code.co_name
        for cb in self._callbacks.get(caller_name, []):
            cb(old_value, new_value)

    def register_callback(self, func, target):
        """
        Register callbacks to get notified if some if the config values got changed.

        :param func: callback function to call on change. It should consume two parameters (old_value, new_value)
        :param target: target property to hook the callback into
        """
        if not hasattr(self.__class__, target) or not isinstance(getattr(self.__class__, target), property):
            return

        cb = self._callbacks.setdefault(target, [])
        if func not in cb:
            cb.append(func)

    def unregister_callback(self, func, target):
        """
        Unregister callbacks from notifications

        :param func: callback function to remove from callback list
        :param target: specify for what target property this has to be deleted.
        """
        cbs = self._callbacks.get(target, [])
        if func in cbs:
            cbs.remove(func)

    @property
    def default_doc_url(self):
        return self._default_doc_url

    @property
    def default_reg_domain(self):
        return self._default_reg_domain

    @property
    def default_log_level(self):
        if _ConfigSettings.default_log_level is not -1:
            return _ConfigSettings.default_log_level

        return self._default_log_level

    @default_log_level.setter
    def default_log_level(self, value):
        backup = _ConfigSettings.default_log_level
        if backup is -1:
            backup = self._default_log_level
        _ConfigSettings.default_log_level = value
        if value is -1:
            value = self._default_log_level
        self.__call_callbacks(backup, value)

    @property
    def feedback(self):
        return self._feedback

    @property
    def error_tracking(self):
        return self._error_tracking

    @property
    def db_host(self):
        return self._db_host

    @property
    def default_mailto(self):
        return self._default_mailto

    @property
    def default_mail_ext(self):
        return self._default_mail_ext

    @property
    def feedback_msg_bad(self):
        return self._feedback_msg_bad

    @property
    def feedback_msg_good(self):
        return self._feedback_msg_good

    @property
    def feedback_msg(self):
        return self._feedback_msg

    @property
    def user_app_choices(self):
        return _ConfigSettings.user_app_choices

    @user_app_choices.setter
    def user_app_choices(self, new_dict):
        _ConfigSettings.user_app_choices = new_dict
        _ConfigSettings.save(force=True)

    @property
    def smtpsrv(self):
        return self._smtpsrv


if __name__ == '__main__':
    import inspect
    from pprint import pprint
    values = {}
    for member in dir(Config()):
        if not member.startswith('_'):
            v = getattr(Config(), member)
            if not inspect.ismethod(v):
                values[member] = v
    pprint(values)
