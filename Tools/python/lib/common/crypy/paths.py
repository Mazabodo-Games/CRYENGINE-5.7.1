"""
Paths for things in and around CRYENGINE and crypy environments.

Copyright 2001-2020 Crytek GmbH / Crytek Group. All rights reserved.
"""
import os
import sys


PROJECT_FILE_EXT = '.cryproject'
REGISTRY_BUILD_VALUE = 'ENG_RootPath'
SYSTEM_CGF_NAME = 'system.cfg'


def get_build(*subfolder):
    """
    Path to CRYENGINE build.

    What kind of situations do we have:
    * we are in DCC:
        * build_path HAS to be fetched from reg
    * we are in standalone
        * build_path is relative to scripts
        * in TECHART: build_path separate from tools_path:
            * HAS to be fetched from reg
    * we are in sandbox:
        * build_path is coming from executable path
            * handled via override already

    :param str subfolder: If given a subfolder is added when building the path.
    :rtype: str
    """
    tools_folder = get_tools()
    tools_parent = os.path.dirname(tools_folder)
    if (os.path.basename(tools_folder).lower() == 'tools' and
            os.path.isdir(os.path.join(tools_parent, 'bin'))):
        build_path = tools_parent
    else:
        build_path = get_build_from_reg()

    if subfolder:
        return os.path.join(build_path, *subfolder)
    else:
        return build_path


def get_build_from_reg():
    """
    Explicitly looks up Windows registry for CRYENGINE build path.

    :rtype: str
    """
    import crypy.reg
    key = crypy.reg.Domains().settings
    try:
        value = crypy.reg.get_value(key, REGISTRY_BUILD_VALUE)
    except WindowsError:
        if not crypy.reg.key_exists(key):
            raise NoRegistryBuildPathError(
                'Expected Windows Registry key does not exist: "%s"' % key)
        elif REGISTRY_BUILD_VALUE not in crypy.reg.get_values(key):
            raise NoRegistryBuildPathError(
                'Expected Value "%s" does not exist under Windows Registry key: "%s"' %
                (REGISTRY_BUILD_VALUE, key))
    return value


def set_build(path):
    """
    Sets the path to cryengine build in the Windows registry.

    :param str path: Path to set in registry.
    """
    import crypy.reg
    crypy.reg.set(REGISTRY_BUILD_VALUE, path)


def get_build_tools(*subfolder):
    """
    Use build tools path for finding things that aren't from Tech-Art,
    but are put into the tools folder.
    Eg: DCC Exporter Plugins, Resource Compiler

    :param str subfolder: If given a subfolder is added when building the path.
    :rtype: str
    """
    return get_build('tools', *subfolder)


def get_crypy(*subfolder):
    """
    Gives you the path into the crypy folder

    :param str subfolder: If given a subfolder is added when building the path.
    :rtype: str
    """
    # some Python environments give you a relative __file__. So we do abspath here.
    path = os.path.dirname(os.path.abspath(__file__))
    if subfolder:
        return os.path.join(path, *subfolder)
    else:
        return path


def get_lib(*subfolder):
    """
    Path to the common lib folder. Which is a level below this very file here.

    :param str subfolder: If given a subfolder is added when building the path.
    :rtype: str
    """
    return os.path.abspath(get_crypy('..', *subfolder))


def get_tools(*subfolder):
    """
    Gives you the path to the current tools folder
    which is different from the {build}\\Tools path in techart-dev environment.

    :param str subfolder: If given a subfolder is added when building the path.
    :rtype: str
    """
    # This is abspath twice here. Once to make __file__ absolute, second to beautify
    # dots traversing. Which is also needed by p4 for instance.
    return os.path.abspath(get_crypy('..', '..', '..', '..', *subfolder))


def get_thirdparty(*subfolder):
    """
    Path to thirdparty applications

    :param str subfolder: If given a subfolder is added when building the path.
    :rtype: str
    """
    return os.path.join(get_tools(), 'thirdparty', *subfolder)


def get_pypackages(*subfolder):
    """
    Path to the thirdparty python packages.

    .. note:: There is now 'common' and the python version specific folders next-door

    :rtype: str
    """
    return os.path.join(get_tools(), 'python', 'packages', *subfolder)


def get_python_root(*subfolder):
    """
    Path to python27 installation

    :param str subfolder: if given a subfolder is added when building the path
    :rtype: str
    """
    return os.path.join(get_tools(), 'python', 'python27', *subfolder)


def get_python_apps(*subfolder):
    """
    Builds path to our python standalone apps folder.

    :param str subfolder: if given a subfolder is added when building the path
    :rtype: str
    """
    return get_tools('standalone', *subfolder)


def get_game_folder(*subfolder):
    """
    Path of the current build game_folder fetched from it's cfg-file

    :param str subfolder: If given a subfolder is added when building the path.
    :rtype: str
    """
    build_path = get_build()
    return os.path.join(build_path, load_game_folder_name(build_path), *subfolder)


def get_project_file(path=None):
    """
    Looks up a build path to find a .cryproject file.

    The default will always be 'game.cryproject'! If inexistent
    the first .cryproject file will be returned.
    A RuntimeError will be raised if none was found.

    :param str path: Optional path to a build. If not given
        it tries the default build path.
    :rtype: str
    """
    if path is None:
        path = get_build()

    try_path = os.path.join(path, 'game' + PROJECT_FILE_EXT)
    if os.path.isfile(try_path):
        return try_path
    else:
        import crypy.path_iter
        for item in crypy.path_iter.ext(path, PROJECT_FILE_EXT):
            return item.path

    raise InvalidBuildPathError('No project file in given path!\n  %s' % path)


def load_game_folder_name(build_path=None):
    """
    From a given path tries to read according congig files to get the
    asset directory aka game_folder.
    First target is the 'game.cryproject' json file. If that fails we try to
    fallback to parse the oldschool system.cfg.

    :param str path: A build path to get the config files from.
    :rtype: str
    """
    import json

    if build_path is None:
        build_path = get_build()

    game_folder = None
    project_file = get_project_file(build_path)
    try:
        with open(os.path.join(build_path, project_file)) as fobj:
            project_settings = json.load(fobj)
        game_folder = project_settings['content']['assets'][0]
    except Exception:
        try:
            from crypy.util import cfg_parser
            game_folder = cfg_parser.get_engine_system_config(
                build_path)['sys_game_folder']
        except Exception:
            pass

    if not game_folder:
        raise RuntimeError('Could not get game_folder from "%s" or '
                           '"system.cfg"! (%s)' % (project_file, build_path))
    return game_folder


def get_game_folder_name():
    """
    Get name of game folder in currently set build.

    :rtype: str
    """
    return load_game_folder_name(get_build())


def get_cry_program_data(*subfolder):
    """
    Builds path to Crytek programdata folder.
    This is for local machine files that are not tied to a specific user.

    :param str subfolder: If given a subfolder is added when building the
        path and also created if not existent yet.
    :rtype: str
    """
    return _get_cry_app_data("ProgramData", *subfolder)


def get_cry_appdata_local(*subfolder):
    """
    Builds path to local Crytek appdata folder.

    :param str subfolder: If given a subfolder is added when building the path and also
        created if not existent yet.
    :rtype: str
    """
    return _get_cry_app_data("LOCALAPPDATA", *subfolder)


def get_cry_appdata_roaming(*subfolder):
    """
    Builds path to Crytek roaming appdata folder, which is used across the network!

    :param str subfolder: If given a subfolder is added when building the path and also
        created if not existent yet.
    :rtype: str
    """
    return _get_cry_app_data("APPDATA", *subfolder)


def _get_cry_app_data(env_var, *subfolder):
    """
    Helper to have the environ queries in one place.

    :param str subfolder: If given a subfolder is added when building the path.
    :rtype: str
    """
    return os.path.join(os.environ[env_var], "Crytek", *subfolder)


def get_temp(*subfolder):
    """
    Gets path to users temp folder.

    :param str subfolder: If given a subfolder is added when building the path.
    :rtype: str
    """
    if subfolder:
        return os.path.join(os.getenv('temp'), *subfolder)
    else:
        return os.getenv('temp')


def get_host_type_appdata(*subfolder):
    """
    According to the current python environment this gets a path to
    the host_type directory in the users Appdata/Local space.

    :param str subfolder: If given a subfolder is added when building the path.
    :rtype: str
    """
    import crypy.environment
    return _get_cry_app_data('LOCALAPPDATA', 'host_type', crypy.environment.host_type(), *subfolder)


def is_subdir(path, directory):
    """
    Checks if the given path is a subdirectory of a supposed given parent directory

    :param str path: path to checked sub-path
    :param str directory: supposed parent directory
    :rtype: bool
    """
    path = os.path.realpath(path)
    directory = os.path.realpath(directory)
    relative = os.path.relpath(path, directory)
    return not relative.startswith(os.pardir + os.sep)


def add_to_sys_path(path, index=None):
    """
    Checks sys.path for the given path and adds it if not present yet.

    .. note:: Note that this performs os.path.normpath on the given path
     to make it match the os style and check consistently.

    :param str path: path to be added to pythons sys.path
    :param int index: optional index insert the path at a certain point e.g. index=0 for first.
    """
    path = os.path.normpath(path).strip()
    if path not in sys.path:
        if index is not None:
            sys.path.insert(index, path)
        else:
            sys.path.append(path)


def create_if_not_exists(path):
    """
    To just have this as a oneliner

    :param str path: Path to a folder to make sure it exists.
    :return: the path if it's created
    :rtype: str
    """
    if not os.path.isdir(path):
        os.makedirs(path)
    return path


def find_game_folder(path):
    """
    Traverse path to find game folder attribute and return found path.

    :param str path: Path to traverse. Highest path possible is build path.
    :return: Path to game folder.
    :rtype: str
    """
    try_path = os.path.abspath(path)
    last_base = ''
    while try_path:
        try:
            this_name = load_game_folder_name(try_path)
            if not last_base or this_name.lower() == last_base.lower():
                # Must have been the build path directly
                # Or we are one folder up and come from below.
                return os.path.join(try_path, this_name)

        except (InvalidBuildPathError, RuntimeError):
            pass

        try_path, last_base = os.path.split(try_path)
        if not last_base:
            # Must have arrived at topmost directory.
            break

    raise InvalidBuildPathError(
        'Could not get build path and thus game folder from "%s"' % path)


def _test_print_paths():
    """finds all "get"-functions sorts them, executes and prints their values"""
    import types
    funcs = globals().values()
    funcs = sorted([(f.__name__, f) for f in funcs
                    if isinstance(f, types.FunctionType) and f.__name__.startswith('get')])
    maxlen = max([len(f[0]) for f in funcs]) + 1
    errors = []
    for func_name, func in funcs:
        try:
            print('%s%s: %s' % (func_name, ' ' * (maxlen - len(func_name)), func()))
        except (TypeError, WindowsError, NoRegistryBuildPathError, RuntimeError):
            errors.append(func_name)

    if errors:
        print('Errors raised calling these getters:\n  ' +
              '\n  '.join(errors))


def equal(path_a, path_b):
    """
    Use normcase to test if 2 given paths match.
    :rtype: bool
    """
    return os.path.normcase(path_a) == os.path.normcase(path_b)


class NoRegistryBuildPathError(Exception):
    pass


class InvalidBuildPathError(Exception):
    pass


if __name__ == '__main__':
    _test_print_paths()
    import unittest
    import test.test_paths
    unittest.main(test.test_paths, verbosity=2, exit=False)
