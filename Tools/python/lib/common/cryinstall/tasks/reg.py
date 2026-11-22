"""
crypy.tasks.reg

Copyright 2001-2016 Crytek GmbH / Crytek Group. All rights reserved.
"""
import os

import crypy.reg
from cryinstall import registry
from tasks_common import _Task, Reasons
from crypy.util import five


class RegSetTask(_Task):

    def __init__(self, data, package_name='', description='', task_key='reg'):
        """
        Registry change task that puts the given data and documents every step it takes.
        Unless you don't provide a package_name. Then the change will not be reversible securely.

        A data dict might look like this::

            data = {'HKCR': {
                        'key_name\\something\\blaaa':{
                            'value_name1': 'value',
                            'value_name2': 'other_value'}}}

        So a very bottom key is the registry root key aka hkey. The key info is all in a dict tree.

        :param dict data: Stuff to put to the registry in dictionary form.
        :param str package_name: Name of the package to save the changes under.
        :param str description: Short text about the task.
        :param str task_key: Optional extra key to identify the task.
        """
        super(RegSetTask, self).__init__(package_name, description)
        self.task_key = task_key
        self.data = data

    @property
    def done(self):
        for hkey, key_data in five.iteritems(self.data):
            for key, value_dict in five.iteritems(key_data):
                key = os.path.normpath(key)
                if not crypy.reg.key_exists(key, hkey):
                    self.reason = Reasons.reg_key_inexistent
                    return False
                curr = crypy.reg.get(path=key, hkey=hkey)
                for name, value in five.iteritems(value_dict):
                    if name not in curr:
                        self.reason = Reasons.reg_value_inexistent
                        return False
                    if curr[name] != value:
                        self.reason = Reasons.reg_value_different
                        return False
        self.reason = ''
        return True

    def do(self):
        if self.package_name:
            undo_dict = registry.get_undo_data(self.package_name, self.task_key)
        else:
            undo_dict = {}

        data_set = False
        for hkey, key_data in five.iteritems(self.data):
            u_hkey_dict = undo_dict.get(hkey, {})

            for key_long, value_dict in five.iteritems(key_data):
                current_dict = u_hkey_dict
                current_key = ''
                u_key_list = None

                # loop single key parts, remove double backslashes
                for key in [k for k in key_long.split('\\') if k != '']:
                    current_key = os.path.join(current_key, key)
                    u_key_dict = current_dict.get(key)

                    u_key_list = None
                    # None means this thing is new in undo dict
                    if u_key_dict is None:
                        u_key_dict = {}
                        if not crypy.reg.key_exists(current_key, hkey):
                            u_key_list = [u_key_dict, {}, True]

                    # list means it was written already, was created or has value changes
                    elif isinstance(u_key_dict, list):
                        u_key_list = u_key_dict
                        u_key_dict = u_key_list[0]

                    if u_key_list is not None:
                        current_dict[key] = u_key_list
                    else:
                        current_dict[key] = u_key_dict
                    parent_dict = current_dict
                    current_dict = u_key_dict

                try:
                    u_val_dict = u_key_list[1]
                except Exception:
                    u_val_dict = {}

                current_values = crypy.reg.get(path=current_key, hkey=hkey, silent=True)
                set_value = False
                for v_name, value in five.iteritems(value_dict):
                    set_value = False
                    if v_name in current_values and v_name not in u_val_dict:
                        if value != current_values[v_name]:
                            # save [new_value, old_value] if different
                            u_val_dict[v_name] = [value, current_values[v_name]]
                            set_value = True
                            data_set = True
                    else:
                        u_val_dict[v_name] = value
                        set_value = True
                        data_set = True

                    if set_value:
                        crypy.reg.set(v_name, value, path=current_key, hkey=hkey, silent=True)

                if set_value:
                    if u_key_list is None:
                        parent_dict[key] = [current_dict, u_val_dict]
                    else:
                        u_key_list[1] = u_val_dict
                        parent_dict[key] = u_key_list

            undo_dict[hkey] = u_hkey_dict

        if self.package_name and data_set:
            registry.set_undo_data(self.package_name, self.task_key, undo_dict)
            return undo_dict
        else:
            return {}


class RegRevertTask(_Task):

    def __init__(self, package_name, description='', force_revert=False, task_key='reg'):
        """
        The reverse-data will look a little more complicated but hierarchially intact then.
        If a key has no value changes and is not created by us it can be just the
        sub dict with further info.
        Otherwise it's a list with {sub_dict, value_dict, created_bool}
        An exampe:

        {'HKCU': {
            'SOFTWARE': {'Microsoft': {'Windows': {'CurrentVersion': {'Uninstall': {
                'CrySetup': [
                    {}, # <----------- means no more subkeys
                    {'DisplayIcon': 'asfasdf.exe', # < -- values are strings only
                     'DisplayName': u'laaaa'}, # < ------ means no "old"-values, we'll remove them
                     True], # <------- means we created this key, try to remove it on revert
                'Some_OtherKey': [
                    {}, # <--- No subkey
                    {'value_name': ['new_value', 'old_value']} # <-- Value is list
                    ] # < --- No last element "True", we didn't create it, so keep it
        }}}}}}}

        :param str package_name: Name of the package to save the changes under.
        :param str description: Short text about the task.
        :param bool force_revert: To ignore if the value was tampered with since setting and always revert.
        :param str task_key: Optional extra key to identify the task.
        """
        super(RegRevertTask, self).__init__(package_name, description)
        self.task_key = task_key
        self.force_revert = force_revert

    def _handle_key_dict(self, reg_path, reg_data, hkey):
        value_dict = None
        created = False
        len_reg_data = len(reg_data)
        if isinstance(reg_data, list) and len_reg_data:
            child_dict = reg_data[0] or {}
            if len_reg_data >= 2:
                value_dict = reg_data[1] or {}
            if len_reg_data == 3:
                created = reg_data[2]
        elif isinstance(reg_data, dict):
            child_dict = reg_data
        else:
            raise RuntimeError('reg_data wrong type: "%s"' % str(reg_data))

        # go deeper first
        for key, key_data in five.iteritems(child_dict):
            sub_path = reg_path + '\\' + key
            self._handle_key_dict(sub_path, key_data, hkey)
        for key in child_dict.keys():
            del child_dict[key]

        # then handle data here
        current_values = crypy.reg.get(path=reg_path, hkey=hkey, silent=True)
        if value_dict is not None:
            del_values = []
            for val_name, value in five.iteritems(value_dict):
                if not isinstance(value, list):
                    value = [value, None]
                elif len(value) != 2:
                    del_values.append(val_name)

                current = current_values.get(val_name)
                if not self.force_revert and current != value[0]:
                    # value was tempered with: back off!
                    del_values.append(val_name)
                    continue

                if value[1] is not None:
                    crypy.reg.set(val_name, value[1], path=reg_path, hkey=hkey, silent=True)
                else:
                    crypy.reg.delete(val_name, key=reg_path, hkey=hkey, silent=True)
                    del current_values[val_name]
                del_values.append(val_name)

            for name in del_values:
                del value_dict[name]

        subkeys = crypy.reg.get(path=reg_path, hkey=hkey, subkey=True, silent=True)
        if created is True:
            if not current_values and not subkeys:
                crypy.reg.delete(key=reg_path, hkey=hkey, silent=True)

    def do(self):
        undo_dict = registry.get_undo_data(self.package_name, self.task_key)

        for hkey, key_data in five.iteritems(undo_dict):
            for key, key_dict in five.iteritems(key_data):
                self._handle_key_dict(key, key_dict, hkey)

            for key in key_data.keys():
                del key_data[key]

        for hkey in undo_dict.keys():
            del undo_dict[hkey]

        registry.set_undo_data(self.package_name, self.task_key, undo_dict)

    @property
    def done(self):
        undo_dict = registry.get_undo_data(self.package_name, self.task_key)
        return undo_dict == {}


class RegKeyDeleteTask(_Task):

    def __init__(self, key, hkey=None, description=''):
        """
        Simple key delete task that will check existence and delete if needed.

        :param str key: Registry path to the key in question.
        :param str hkey: Optional. Registry domain to look under. Default: CURRENT_USER
        :param str description: Short text about the task.
        """
        super(RegKeyDeleteTask, self).__init__('', description)
        if hkey is None:
            hkey = crypy.reg.HK.CURRENT_USER
        self.hkey = hkey
        self.key = key

    def do(self):
        crypy.reg.delete(key=self.key, hkey=self.hkey, silent=True)

    @property
    def done(self):
        return not crypy.reg.key_exists(self.key, hkey=self.hkey)


if __name__ == '__main__':
    import unittest
    import cryinstall.test.task_test
    unittest.main(cryinstall.test.task_test, verbosity=2)
