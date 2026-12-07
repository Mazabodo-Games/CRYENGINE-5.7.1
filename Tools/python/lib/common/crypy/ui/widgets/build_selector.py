"""
A DirectoryField to select build directories ...
WIP!

Copyright 2001-2016 Crytek GmbH / Crytek Group. All rights reserved.
"""
import os
import crypy.paths

from crypy.ui.widgets.path_field import DirectoryField


class BuildSelector(DirectoryField):
    def __init__(self, parent=None, path='', label='', changable=True):
        super(BuildSelector, self).__init__(
            parent, path, label, writable=False, changable=changable)
        self.browser_title = 'Select a Build Directory'
        self._game_folder = None

    @property
    def game_folder(self):
        if self._game_folder is None:
            try:
                self._game_folder = os.path.join(
                    os.path.normpath(self.path),
                    crypy.paths.load_game_folder_name(self.path))
            except Exception as error:
                print(error)
                return ''

        return self._game_folder

    def check_path(self, path):
        if path and os.path.isdir(os.path.join(path, 'bin')):
            try:
                crypy.paths.load_game_folder_name(self.path)
            except Exception:
                name = os.path.basename(path)
            return (path, name)
        return None


if __name__ == '__main__':
    pass
