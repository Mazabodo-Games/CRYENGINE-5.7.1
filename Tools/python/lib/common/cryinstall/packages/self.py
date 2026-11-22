"""
Seems weird but: Crysetup package for installing/uninstalling ITSELF
and cleaning up legacy installations.

Copyright 2001-2016 Crytek GmbH / Crytek Group. All rights reserved.
"""
import tasks
import crypy.environment
import crypy.paths
from packages import BasePackage


NAME = 'CrySetup'


def get_install_tasks():
    """
    :rtype: BasePackage
    """
    nfo = BasePackage(NAME, 'self')
    nfo.visible = False
    nfo.set_installed(True)
    nfo.internal = True
    nfo.task_type = tasks.Type.update

    executable = crypy.paths.get_tools('crysetup.exe')
    key = crypy.reg.Domains().uninstall + '\\' + NAME
    data = {'HKCU': {key: {'DisplayIcon': '"%s"' % executable,
                           'DisplayName': NAME,
                           'Publisher': 'Crytek GmbH',
                           'UninstallString': '"%s" --uninstall' % executable}}}

    task = tasks.RegSetTask(data, description='%s Uninstall Info' % NAME)
    if not task.done:
        nfo.add_task(task)
    _get_cleanup_tasks(nfo)
    return nfo


def get_uninstall_tasks():
    """
    :rtype: BasePackage
    """
    nfo = BasePackage(NAME, 'self')
    nfo.visible = False
    nfo.internal = True
    task = tasks.FunctionCallTask(_remove_from_reg, _uninstall_done, 'CrySetup self-cleanup')
    task.reason = 'remove registry entries'
    nfo.add_task(task)
    _get_cleanup_tasks(nfo)
    return nfo


def _remove_from_reg():
    """
    Removes the crysetup key from the uninstall reg domain to complete deinstallation.
    """
    key = '%s\\%s' % (crypy.reg.Domains().uninstall, NAME)
    task = tasks.RegKeyDeleteTask(key, description='%s Uninstall Info Remove' % NAME)
    task.do()


def _uninstall_done():
    """
    Checks if there are no more 'package_' keys left on uninstallation so we can savely
    uninstall the whole thing.
    """
    keys = crypy.reg.get(key=NAME, domain=crypy.reg.Domains().uninstall, silent=True)
    package_keys = [k for k in keys if k.startswith('package_')]
    return package_keys == []


def _get_cleanup_tasks(nfo):
    """
    Creates tasks to delete some legacy-installer registry entries and files.
    """
    for name in 'CryMaxTools CryMayaTools CryPhotoshop CrySetup'.split():
        key = '%s\\%s' % (crypy.reg.Domains().uninstall, name)
        task = tasks.RegKeyDeleteTask(key, 'HKLM', 'CrySetup legacy-cleanup')
        if not task.done:
            if not crypy.environment.is_admin():
                task.error = tasks.Errors.admin_rights_needed
            nfo.add_task(task)

    legacy_installers = ['CryToolsInstaller', 'Uninstall_CryMaxTools.exe', 'Uninstall_CryMayaTools.exe', 'Uninstall_CryPhotoshop.exe']
    legacy_paths = [crypy.paths.get_cry_appdata_roaming(i) for i in legacy_installers]
    task = tasks.FileDeleteTask('', legacy_paths, 'CrySetup legacy-cleanup')
    nfo.add_task(task)


if __name__ == '__main__':
    nfo = get_install_tasks()
    _get_cleanup_tasks(nfo)
    nfo._print()
