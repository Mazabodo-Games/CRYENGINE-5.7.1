"""
crypy.tasks.ini

Copyright 2001-2016 Crytek GmbH / Crytek Group. All rights reserved.
"""
import os
import codecs
import configparser

from tasks_common import _Task, Reasons
from cryinstall import registry
import crypy.file
from crypy.util import five


class IniWriteTask(_Task):

    def __init__(self, package_name, ini_path, data, description=''):
        """
        Task to write values to value names in sections of ini files.
        The data must be provided as dictionary::

            data = {'section_name': {'value_name': 'value'}}

        :param str package_name: short name of the package to install the file for
        :param str ini_path: path to the ini file.
        :param dict data: dictionary with the data to write
        :param str description: short text about the task
        """
        if not isinstance(data, dict):
            raise RuntimeError('IniWriteTask needs dict data!')
        for v in data.itervalues():
            if not isinstance(v, dict):
                raise RuntimeError('IniWriteTask values need to be in dict form as well!')
        super(IniWriteTask, self).__init__(package_name, description)

        self.ini_path = ini_path.strip().replace('\\', '/').lower()
        self.data = data
        self._done = self.done

    @property
    def done(self):
        if os.path.isfile(self.ini_path):
            ini_obj, _ = _get_ini_obj(self.ini_path)
            # collect items to not mark "partially done" as done
            done_items = []
            for section, values in five.iteritems(self.data):
                if section in ini_obj.sections():
                    for v_name, value in five.iteritems(values):
                        if v_name in ini_obj.options(section):
                            is_same = ini_obj.get(section, v_name) == value
                            if not is_same:
                                self.reason = Reasons.ini_needs_changes
                            done_items.append(is_same)
                        else:
                            done_items.append(False)
                            self.reason = Reasons.ini_needs_changes
                else:
                    done_items.append(False)
                    self.reason = Reasons.ini_needs_changes
            return all(done_items)
        else:
            self.reason = Reasons.ini_inexistent
        return False

    def do(self):
        ini_obj, encoding = _get_ini_obj(self.ini_path)

        undo_dict = registry.get_undo_data(self.package_name, 'ini')

        ini_undo = undo_dict.get(self.ini_path, {})
        if not os.path.isfile(self.ini_path) and self.ini_path not in undo_dict:
            ini_undo['created'] = True

        section_undo = ini_undo.get('sections', {})
        for section, values in five.iteritems(self.data):
            section_dict = section_undo.get(section, {})

            if section not in ini_obj.sections():
                ini_obj.add_section(section)
                section_dict['created'] = True

            value_undo = section_dict.get('values', {})
            for v_name, value in five.iteritems(values):
                # get/create value undo dict
                value_dict = value_undo.get(v_name, {})
                set_value = False
                if v_name not in ini_obj.options(section):
                    set_value = True
                else:
                    old = ini_obj.get(section, v_name)
                    if old != value:
                        set_value = True
                    # save old value only if we visit the 1st time
                    if 'old' not in value_dict and 'new' not in value_dict:
                        value_dict['old'] = old

                if set_value:
                    ini_obj.set(section, v_name, value)
                    value_dict['new'] = value

                if value_dict:
                    value_undo[v_name] = value_dict

            if value_undo:
                section_dict['values'] = value_undo

            if section_dict:
                section_undo[section] = section_dict

        if section_undo:
            ini_undo['sections'] = section_undo

        if ini_undo:
            undo_dict[self.ini_path] = ini_undo

        if encoding:
            with codecs.open(self.ini_path, 'wb', encoding=encoding) as file_obj:
                ini_obj.write(file_obj)
        else:
            with open(self.ini_path, 'w') as file_obj:
                ini_obj.write(file_obj)

        registry.set_undo_data(self.package_name, 'ini', undo_dict)


class IniRevertTask(_Task):

    def __init__(self, package_name, ini_path, description='', force_revert=False):
        """
        Task to revert changes to ini files. No data given here.
        This just uses the saved un-install information.

        :param str package_name: short name of the package to install the file for
        :param str ini_path: path to the ini file.
        :param str description: short text about the task
        :param bool force_revert: To revert values to original no matter if changed meanwhile
        """
        super(IniRevertTask, self).__init__(package_name, description)
        self.ini_path = ini_path.strip().replace('\\', '/').lower()
        self._done = self.done
        self.force_revert = force_revert

    def do(self):
        undo_dict = registry.get_undo_data(self.package_name, 'ini')

        # if the ini was deleted but it's key is still in our undo info
        # delete the key and rewrite the undo to reg
        if not os.path.isfile(self.ini_path) and self.ini_path in undo_dict:
            del undo_dict[self.ini_path]
            registry.set_undo_data(self.package_name, 'ini', undo_dict)
            return

        ini_obj, encoding = _get_ini_obj(self.ini_path)

        ini_undo = undo_dict.get(self.ini_path, {})
        section_undo = ini_undo.get('sections', {})
        delete_sections = []
        for section, section_dict in five.iteritems(section_undo):
            if section not in ini_obj.sections():
                # the section was already deleted: just cleanup the undo dict
                delete_sections.append(section)
                continue

            value_undo = section_dict.get('values', {})
            delete_values = []
            for value_name, value_dict in five.iteritems(value_undo):
                # value not existing in ini anymore
                if value_name not in ini_obj.options(section):
                    delete_values.append(value_name)
                    continue

                current = ini_obj.get(section, value_name)
                if not self.force_revert and current != value_dict.get('new'):
                    # value was tempered with: back off!
                    delete_values.append(value_name)
                    continue

                # old is not set: delete to restore
                if 'old' in value_dict:
                    ini_obj.set(section, value_name, value_dict.get('old', ''))
                else:
                    ini_obj.remove_option(section, value_name)
                delete_values.append(value_name)

            for name in delete_values:
                del value_undo[name]

            if not value_undo and 'values' in section_dict:
                del section_dict['values']

            if section_dict.get('created', False) and not ini_obj.options(section):
                ini_obj.remove_section(section)
                del section_dict['created']

            if not section_dict:
                delete_sections.append(section)

        for name in delete_sections:
            del section_undo[name]

        if not section_undo and 'sections' in ini_undo:
            del ini_undo['sections']

        if ini_undo.get('created', False) and not ini_obj.sections():
            crypy.file.delete(self.ini_path)
            del ini_undo['created']
        else:
            if encoding:
                with codecs.open(self.ini_path, 'wb', encoding=encoding) as file_obj:
                    ini_obj.write(file_obj)
            else:
                with open(self.ini_path, 'w') as file_obj:
                    ini_obj.write(file_obj)

        if not ini_undo:
            del undo_dict[self.ini_path]

        registry.set_undo_data(self.package_name, 'ini', undo_dict)

    @property
    def done(self):
        undo_dict = registry.get_undo_data(self.package_name, 'ini')
        return self.ini_path not in undo_dict


class CaseSensitive_ConfigParser(configparser.ConfigParser, object):

    def __init__(self):
        super(CaseSensitive_ConfigParser, self).__init__()

    def optionxform(self, optionstr):
        """just the optionxform without lowering"""
        return optionstr


def _get_ini_obj(path):
    """
    Reads ini data from a given path via python builtin configparser
    and handles utf-16 encodings if needed.

    :param str path: An .ini file path.
    :rtype: tuple (configparser.ConfigParser, str)
    """
    ini_obj = CaseSensitive_ConfigParser()
    encoding = ''

    if os.path.isfile(path):
        try:
            with open(path) as file_obj:
                ini_obj.readfp(file_obj)
        except configparser.MissingSectionHeaderError:
            encoding = 'utf-16'
            try:
                with codecs.open(path, encoding=encoding) as file_obj:
                    ini_obj.readfp(file_obj)
            except Exception as error:
                raise RuntimeError('Could not load ini file "%s"!\n  %s' % (path, error))

    return ini_obj, encoding


if __name__ == '__main__':
    pass
