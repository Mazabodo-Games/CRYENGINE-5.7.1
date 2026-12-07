"""
LayerSets 0.1
Read more about the LayerSets tool:
https://crywiki.intern.crytek.de/display/GV/LayerSets+Tool

Copyright 2001-2020 Crytek GmbH / Crytek Group. All rights reserved.


"""
# pylint: disable=no-member
import crypy.ui
import os
from crypy import log
from CrySide import QtWidgets, QtGui, QtCore
from CrySide.QtWidgets import QTreeWidget, QTreeWidgetItem
import xml.etree.cElementTree as etree
try:
    import sandbox
except ImportError:
    sandbox = None


class LayerSets(crypy.ui.ToolWindow):
    def __init__(self):
        super(LayerSets, self).__init__()
        self.menuBar().setVisible(False)
        _level_name = None
        _level_path = None
        _game_folder = None
        _lvp_path = None
        _lvp_level_path = None

        self.ui.save.clicked.connect(self.lvpbox_save_data)
        self.ui.load.clicked.connect(self.lvpbox_load_data)
        self._init_start()

    def _init_start(self):
        try:
            self._level_name = sandbox.general.get_current_level_name()
        except AttributeError:
            self._level_name = 'python'

        try:
            self._level_path = sandbox.general.get_current_level_path()
        except AttributeError:
            self._level_path = r'J:\Hunt\game_hunt\levels\!test_levels\python'

        try:
            self._game_folder = sandbox.general.get_game_folder()
        except AttributeError:
            self._game_folder = r"J:\Hunt\game_hunt"

        self._lvp_path = os.path.join(self._game_folder, 'libs', 'layersets')
        self._lvp_level_path = os.path.join(self._lvp_path, self._level_name)

        self.lvpbox_get_all_lvps()

    def lvpbox_get_all_lvps(self):
        if not os.path.isdir(self._lvp_level_path):
            os.makedirs(self._lvp_level_path)

        lvp_files = [i.base for i in crypy.path_iter.ext(self._lvp_level_path,
                                                         'lvp')]

        self.ui.lvpbox.clear()
        self.ui.lvpbox.addItems(lvp_files)

    def lvpbox_save_data(self):
        lvp_name = self.get_save_dialog('Save LayerPreset',
                                        previous_path=self._lvp_level_path)

        list_name = []
        list_visible = []
        list_hidden = []
        for path, _dirs, files in os.walk(self._level_path):
            for file in files:
                if file.endswith('.lyr'):
                    filename = os.path.join(path, file)
                    try:
                        root = etree.parse(filename).getroot()
                    except:  # ParseError
                        pass
                    for param in root.findall('.//Layer'):
                        name = param.get('Name')
                        list_name.append(name)
                        visible = param.get('Hidden')
                        if visible == '0':
                            visible = '1'
                        else:
                            visible = '0'
                        list_visible.append(visible)
                        frozen = param.get('Frozen')
                        list_hidden.append(frozen)

        if not lvp_name:
            return

        with open(lvp_name, 'w') as file_obj:
            file_obj.write('<Visibility>\n')
            for name, visible in zip(list_name, list_visible):
                file_obj.write('  <Layer Name="%s" Visible="%s" />\n' % (name, visible))
            file_obj.write('</Visibility>')

        # Updates the checkbox and select new created lvp
        self.lvpbox_get_all_lvps()
        text = lvp_name.split('/')[-1]
        i = self.ui.lvpbox.findText(text, QtCore.Qt.MatchFixedString)
        if i >= 0:
            self.ui.lvpbox.setCurrentIndex(i)

    def get_save_dialog(self, title, previous_path='', parent=None):
        options = QtWidgets.QFileDialog.Options()
        if parent is not None and not parent._native.isChecked():
            options |= QtWidgets.QFileDialog.DontUseNativeDialog
        file_name, _used_file_filter = QtWidgets.QFileDialog.getSaveFileName(
            parent, title, previous_path, "Lvp Files (*.lvp)", "",
            options)
        if file_name:
            return file_name

    def lvpbox_load_data(self):
        lvp_selected = self.ui.lvpbox.itemText(self.ui.lvpbox.currentIndex())
        lvp_file = lvp_selected + '.lvp'
        lvpfile_path = os.path.join(self._lvp_level_path, lvp_file)

        data_list = []
        root = etree.parse(lvpfile_path).getroot()
        for param in root.findall('.//Layer'):
            tmp_list = []
            tmp_list.append(param.get('Name'))
            tmp_list.append(param.get('Visible'))
            tmp_list.append(param.get('Frozen'))
            data_list.append(tmp_list)

        for item in data_list:
            name = item[0]
            visible = item[1]
            if visible == '0':
                try:
                    sandbox.layer.hide(name)
                except AttributeError:
                    pass
            else:
                try:
                    sandbox.layer.show(name)
                except AttributeError:
                    pass


if __name__ == '__main__':
    LayerSets.run_standalone()
