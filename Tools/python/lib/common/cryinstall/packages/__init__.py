"""
Copyright 2001-2016 Crytek GmbH / Crytek Group. All rights reserved.
"""
from pprint import pformat
from crypy import log
from enum import Enum
import crypy.file
import traceback
from crypy.config import Config


_PACKAGE_DIGEST_TMPL = (
    'Package Name: {name} - {shortname}\n'
    '   directive: {directive}\n'
    '         exe: {exe}\n'
    '         dcc: {dcc}\n'
    '   installed: {installed}\n'
    '    installs:\n{installs}\n'
    '     message: {message}\n'
    '   task_type: {task_type}\n'
    '       tasks:\n{tasks}\n'
    '     options: {options}\n'
    '     visible: {visible}\n'
    '    internal: {internal}\n'
    '        done: {done}\n\n')


class IfActiveDirective(Enum):
    none = 0
    warn = 1
    block = 2


class BasePackage(object):

    def __init__(self, name, shortname):
        """
        :param str name: Display name of the package.
        :param str shortname: short internal name of the package
        """
        self.name = name
        self.shortname = shortname
        # list of found installations
        self.installs = []
        # to not list packages that aren't installed as "done"
        self._installed = None
        # directive for how to proceed when an installs executable is running
        self.if_active = IfActiveDirective.none
        # executable filenames if any
        self.exe = ''
        # dcc display name if any
        self.dcc = ''
        # message to display the user ('type', 'msg')
        self.message = ''
        # type of data collection: install/uninstall/update
        self.task_type = ''
        # task objects to perform according to the task_type on
        self._tasks = []
        # options that can/have to be user changed
        self._options = []
        # show the package in the summary, or hide it when others are present
        self.visible = True
        # indicates an internal package that the user cannot change
        self.internal = False
        # state of the tasks
        self._done = True

    @property
    def done(self):
        for task in self.tasks:
            if not task.done:
                return False
        return True

    def process_tasks(self, _process_update_signal=None):
        """
        Works down a list of tasks to install, deinstall, delete, copy, call functions,
        external tools ... whatever is needed has a task type here.
        """
        error_count = 0
        error_list = []
        for task in self.tasks:

            if _process_update_signal is not None:
                _process_update_signal.emit(self.name)

            if task.done:
                log.info('%s: Task DONE already: %s' % (self.name, task.description))
            else:
                if task.error:
                    log.error('%s: Task has error: %s' % (self.name, task.error))
                else:
                    log.info('%s: Task: %s' % (self.name, task.description))
                    try:
                        task.do()
                    except Exception as error:
                        error_count += 1
                        trace = traceback.format_exc().strip()
                        error_msg = ('Exception thrown when performing %s "%s":\n  %s'
                                     % (task.type, task.description, trace))
                        log.error(error_msg)
                        error_list.append((task, error, trace))

        if error_count:
            summary = 'Crysetup ERROR!\n\n'
            summary += ('Package name: %s %s\n\n' %
                        (self.name.upper(), '-' * 33))
            for task, error, trace in error_list:
                summary += '%s\n' % task.get_summary_string()
                summary += 'Error:\n%s\n' % error
                summary += 'Traceback:\n%s\n' % trace
                summary += '\n'

            if crypy.environment.is_release():
                if Config().error_tracking:
                    log.info('Sending error report ...')
                    crypy.mail.send('Crysetup ERROR thrown!', msg=summary, send_to='eric')

        return error_list

    @property
    def tasks(self):
        """
        Returns task objects if any

        :rtype: list
        """
        return list(self._tasks)

    @property
    def installed(self):
        if self._installed is None:
            return len(self.installs) != 0
        else:
            return self._installed

    def set_installed(self, value):
        self._installed = value

    def add_task(self, task_object):
        """
        :param tasks._Task task_object: A task object to add to the list.
        """
        self._tasks.append(task_object)

    @property
    def options(self):
        """
        Returns option items if any

        :rtype: list
        """
        return list(self._options)

    def add_option(self, label, settings_object, setting_name):
        """
        :param str label: A text to display at the option item.
        :param crypy.settings.SettingsClass settings_object: The settings object to use.
        :param str setting_name: The name to use on the settings object.
        """
        self._options.append({'label': label,
                              'settings': settings_object,
                              'setting_name': setting_name})

    def all_done(self):
        """
        Returns False if any task is not done yet.

        :rtype: bool
        """
        for task in self._tasks:
            if not task.done:
                return False
        return True

    def has_errors(self):
        """
        Returns True if there is an error listed.

        :rtype: bool
        """
        for task in self._tasks:
            if task.error:
                return True
        return False

    def _get_digest(self):
        """
        Assemble the packages attributes and tasks info.
        """
        return _PACKAGE_DIGEST_TMPL.format(
            name=self.name, shortname=self.shortname,
            directive=self.if_active,
            exe=self.exe, dcc=self.dcc,
            installed=self.installed,
            installs='\n'.join(i.display_data() for i in self.installs),
            message=self.message,
            task_type=self.task_type,
            tasks='\n'.join(t.get_summary_string() for t in self._tasks),
            options=self._options,
            visible=self.visible,
            internal=self.internal,
            done=self.done)

    def _print(self):
        """
        Pretty print the packages attributes and tasks info.
        """
        print(self._get_digest())

    def __repr__(self):
        return '<crysetup Package "%s" %s>' % (self.name, hex(id(self)))


class Installation(object):

    def __init__(self, exepath='', v='', v_display=''):
        self.exepath = exepath
        self.v = v
        self.v_display = v_display
        self.ignored = False
        self.tooltip = ''
        self._is64 = None

    @property
    def is64(self):
        if self._is64 is None:
            self._is64 = crypy.file.is_64bit(self.exepath)
        return self._is64

    @property
    def bitness(self):
        return [32, 64][self.is64]

    def display_data(self):
        return pformat(self.__dict__, indent=2, width=100)
