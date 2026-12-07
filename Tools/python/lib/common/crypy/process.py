"""
Library to get information about currently running processes

Right now it is only working on windows,
but later can be extended to other platforms.

Use :class:`EProcessInfo` to specify the array of information
to gather about process.

Examples::
    get_infos([EProcessInfo.ExecutablePath, EProcessInfo.ProcessId])
    get_info_by_pid(7332, [EProcessInfo.ExecutablePath, EProcessInfo.ProcessId])
    x = get_info_by_name("firefox.exe", [EProcessInfo.ExecutablePath,
                                         EProcessInfo.ProcessId])
    print('get_info_by_name: %s' % x)

"""
import os
import enum
import subprocess
from xml.etree import ElementTree


class EProcessInfo(enum.Enum):
    """
    Enumeration holding all possible information to get about process
    """
    CommandLine = 1
    Caption = 2
    Description = 3
    ExecutablePath = 4
    InstallDate = 5
    Name = 6
    ProcessId = 7
    ParentProcessId = 8
    ThreadCount = 9


def get_infos(flags=None):
    """
    Gather desired information about all running processes.

    :param list[EProcessInfo] flags: Specify flags to select fields
        to gather about the process.
    :return: List of dictionaries containing all requested fields.
    :rtype: list[dict]
    """
    return _handle_flags(['process', 'get'], flags)


def get_info_by_name(name, flags=None):
    """
    Gather desired information about process with specified name.

    :param str name: name of process executable.
    :param list[EProcessInfo] flags: Specify flags to select fields
        to gather about the process.
    :return: List of dictionary per found process containing all requested fields.
    :rtype: list[dict]
    """
    return _handle_flags(['process', 'where', "Name='%s'" % name, 'get'], flags)


def get_info_by_pid(pid, flags=None):
    """
    Gather desired information about process with specified pid

    :param int pid: Id of the process to return information about
    :param list[EProcessInfo] flags: Specify flags to select fields
        to gather about the process.
    :return: dictionary containing all requested fields
    :rtype: dict
    """
    result = _handle_flags(['process', 'where', 'ProcessID=%s' % pid, 'get'], flags)
    if result and len(result) == 1:
        return result[0]
    return None


def get_process_path_dict():
    """
    Gathers all running processes in a dictionary with their names as key
    and their executable paths as a list of values. For example::

     {    ...
          'maya.exe': ['c:\\program files\\autodesk\\maya2015\\bin\\maya.exe',
                       'c:\\program files\\autodesk\\maya2016\\bin\\maya.exe'],
           ...}

    :rtype: dict
    """
    allprocs = {}
    for procdict in get_infos([EProcessInfo.ExecutablePath, EProcessInfo.Name]):
        exe = procdict["ExecutablePath"]
        if not exe:
            continue
        allprocs.setdefault(procdict["Name"].lower(), []).append(exe.lower())
    return allprocs


def _construct_flags(flags):
    return ",".join([x.name for x in flags])


def _handle_flags(args, flags):
    if flags:
        if not isinstance(flags, (list, tuple)):
            _flags = (flags,)
        for flag in flags:
            if flag not in EProcessInfo:
                raise TypeError(
                    'Flag given not of type EProcessInfo!\n  (%s, %s ?!?)' %
                    (str(flags), type(flags)))
        _flags = flags
    else:
        # Instead of erroring we give some default flags
        _flags = [EProcessInfo.Name, EProcessInfo.ProcessId]

    return _call_wmic(args + [_construct_flags(_flags)])


def _call_wmic(args):
    output = subprocess.check_output(
        ['wmic.exe'] + args + ["/format:rawxml"], shell=True,
        stdin=subprocess.PIPE, stderr=subprocess.PIPE)
    return _handle_wmic_output(output)


def _handle_wmic_output(string):
    final_array = []
    if not string:
        return final_array

    try:
        tree = ElementTree.XML(string)
    except ElementTree.ParseError:
        # german umlauts might have killed it
        tree = ElementTree.XML(string.decode('latin1').encode('utf8'))

    for instance in tree.findall("./RESULTS/CIM/INSTANCE"):
        instance_dict = {}
        for prop in instance:
            val = prop.find("VALUE")
            if val is not None:
                tp = prop.attrib["TYPE"]
                value = val.text
                if tp in ["uint32", "uint64"]:
                    value = int(value)
            else:
                value = ""
            instance_dict[prop.attrib["NAME"]] = value
        final_array.append(instance_dict)
    return final_array


def pid_is_running(pid):
    """
    Checks if a given process id is currently among the running processes.

    :param int pid: The process id to look for.
    :rtype: bool
    """
    if not isinstance(pid, int):
        pid = int(pid)

    result = get_info_by_pid(pid, [EProcessInfo.Name])
    return result is not None


def check_executables(in_path, _process_list=None):
    """
    Gather info of processes running under a given path.

    Gives you for instance::

        {'python.exe:12322': {
            'name': 'python.exe',
            'pid': 12322,
            'path': 'c:\\python37\\python.exe'
            'cmd': 'c:\\python37\\python.exe -u "c:\\some_path\\script.py"'
            }
        }

    :param str in_path: Path to look for in running processes.
    :paran list _process_list: Because retrieving list of running processes is the
        heaviest part of this function one can pass a pre-fetched list here. Each
        dictionary in the list must have ProcessId, ExecutablePath and CommandLine keys.
    :return: Dictionary with process-shortname:process-id keys and a
         name, pid, path, cmd-dictionary as values.
    :rtype: dict
    """
    found_processes = {}
    if _process_list is None:
        _process_list = get_details()

    for info in _process_list:
        if info['ExecutablePath']:
            try:
                rel = os.path.relpath(info['ExecutablePath'], in_path)
            except ValueError:
                continue

            if not rel.startswith('..\\'):
                app_name = os.path.basename(info['ExecutablePath'])
                app_key = '%s:%s' % (app_name, info['ProcessId'])
                found_processes[app_key] = {
                    'name': app_name,
                    'pid': info['ProcessId'],
                    'path': info['ExecutablePath'],
                    'cmd': info['CommandLine']}
    return found_processes


def get_details():
    """
    Retrieve some detailed process info list.

    :return: List of dictionaries with pid, exe path, and used commandline params.
    :rtype: list
    """
    return get_infos([EProcessInfo.ProcessId,
                      EProcessInfo.ExecutablePath,
                      EProcessInfo.CommandLine])


if __name__ == '__main__':
    import unittest
    import test.test_process
    unittest.main(test.test_process, verbosity=2, exit=False)
