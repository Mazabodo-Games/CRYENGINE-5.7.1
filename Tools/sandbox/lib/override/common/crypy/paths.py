"""
Paths for things. Sandbox version.

Copyright 2001-2017 Crytek GmbH / Crytek Group. All rights reserved.
"""
import os
import sys
import inherit

import sandbox


def get_build(*subfolder):
    """
    Path to cryengine build relative from running Sandbox executable.

    :param str subfolder: If given a subfolder is added when building the path.
    :rtype: str
    """
    build_path = os.path.abspath(os.path.join(sys.executable, '..', '..', '..'))
    if subfolder:
        return os.path.join(build_path, *subfolder)
    else:
        return build_path


def set_build(path):
    """
    Sets the path to cryengine build in the registry
    """
    raise RuntimeError('The Build can not be set in running Sandbox environment!')


def get_game_folder(*subfolder):
    """
    Path of the current build game_folder

    :param str subfolder: If given a subfolder is added when building the path.
    :rtype: str
    """
    game_folder = os.path.normpath(sandbox.general.get_game_folder())
    return os.path.join(game_folder, *subfolder)


if __name__ == '__main__':
    pass
