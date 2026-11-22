#!/usr/bin/env python
# -*- coding: utf-8 -*-
# pylint: disable=no-member
"""
Written by: Hussein Dari 2019
Added Features:
- Presets to save your settings

Todo List:
- Add some kind of warning/check in the preview windows
    if something will not be renamed
- Add a feature to replace the counting numbers with letters

Copyright 2001-2019 Crytek GmbH / Crytek Group. All rights reserved.
"""
import crypy.ui
import crypy.file
import crypy.paths
from crypy import log
from crypy.util import jayson
from CrySide import QtWidgets, QtGui
from collections import Counter
import uuid
import os

try:
    import sandbox
except ImportError:
    sandbox = None


class RenameTool(crypy.ui.ToolWindow):

    def __init__(self):
        super(RenameTool, self).__init__()
        self.preset_path = crypy.paths.get_cry_appdata_local(
            'Sandbox', self.__class__.__name__)
        self._init_state()
        self.menuBar().setVisible(False)
        self.main_layout = QtWidgets.QVBoxLayout()
        self.centralWidget().setLayout(self.main_layout)
        self.ui.custom_name_qckbx.stateChanged.connect(self.get_name_preview)
        self.ui.custom_name_qline.textChanged.connect(self.get_name_preview)
        self.ui.prefix_qckbx.stateChanged.connect(self.get_name_preview)
        self.ui.prefix_qline.textChanged.connect(self.get_name_preview)
        self.ui.suffix_qckbx.stateChanged.connect(self.get_name_preview)
        self.ui.suffix_qline.textChanged.connect(self.get_name_preview)
        self.ui.replace_qckbx.stateChanged.connect(self.get_name_preview)
        self.ui.replace_qckbx.stateChanged.connect(self.get_name_preview)
        self.ui.replace_qline.textChanged.connect(self.get_name_preview)
        self.ui.find_qline.textChanged.connect(self.get_name_preview)
        self.ui.remove_first_qckbx.stateChanged.connect(self.get_name_preview)
        self.ui.remove_first_qspin.valueChanged.connect(self.get_name_preview)
        self.ui.remove_last_qckbx.stateChanged.connect(self.get_name_preview)
        self.ui.remove_last_qspin.valueChanged.connect(self.get_name_preview)
        self.ui.numb_qckbx.stateChanged.connect(self.get_name_preview)
        self.ui.numb_qckbx.stateChanged.connect(self.get_num_enabled)
        self.ui.end_numb_qckbx.stateChanged.connect(self.get_name_preview)
        self.ui.numbr_indiv_qckbx.stateChanged.connect(self.get_name_preview)
        self.ui.numb_start_qckbx.valueChanged.connect(self.get_name_preview)
        self.ui.numb_step_qspin.valueChanged.connect(self.get_name_preview)
        self.ui.numb_zero_qspin.valueChanged.connect(self.get_name_preview)
        self.ui.numb_seper_qline.textChanged.connect(self.get_name_preview)
        self.ui.case_qcombx.activated.connect(self.get_name_preview)
        self.ui.preset_load_qbtn.clicked.connect(self.get_preset)
        self.ui.preset_save_qbtn.clicked.connect(self.set_preset)
        self.ui.rename_qbtn.clicked.connect(self.rename_function)
        self.ui.reset_qbtn.clicked.connect(self._init_state)
        self.ui.preset_remove_qbtn.clicked.connect(self.del_preset)
        self.get_name_preview()
        self.set_presetlist()

    def _init_state(self):
        self.ui.custom_name_qckbx.setChecked(False)
        self.ui.custom_name_qline.setEnabled(False)
        self.ui.custom_name_qline.setText('')
        self.ui.remove_first_qckbx.setChecked(False)
        self.ui.remove_first_qspin.setValue(0)
        self.ui.remove_last_qckbx.setChecked(False)
        self.ui.remove_last_qspin.setValue(0)
        self.ui.prefix_qckbx.setChecked(False)
        self.ui.prefix_qline.setEnabled(False)
        self.ui.prefix_qline.setText('')
        self.ui.suffix_qckbx.setChecked(False)
        self.ui.suffix_qline.setEnabled(False)
        self.ui.suffix_qline.setText('')
        self.ui.replace_qckbx.setChecked(False)
        self.ui.find_qline.setEnabled(False)
        self.ui.find_qline.setText('')
        self.ui.replace_qline.setEnabled(False)
        self.ui.replace_qline.setText('')
        self.ui.case_qcombx.setCurrentIndex(0)
        self.ui.numb_qckbx.setChecked(False)
        self.ui.end_numb_qckbx.setEnabled(True)
        self.ui.end_numb_qckbx.setChecked(False)
        self.ui.numbr_indiv_qckbx.setEnabled(False)
        self.ui.numbr_indiv_qckbx.setChecked(False)
        self.ui.numb_start_qckbx.setValue(1)
        self.ui.numb_step_qspin.setValue(1)
        self.ui.numb_zero_qspin.setValue(1)
        self.ui.numb_seper_qline.setEnabled(False)
        self.ui.numb_seper_qline.setText('-')
        self.ui.preset_load_qbtn.setEnabled(True)

    def enterEvent(self, event):
        self.get_name_preview()
        return 0

    # Presets part ------------------------------------------
    def get_presetlist(self):
        try:
            file_name = self.ui.preset_qlist.currentItem().text()
            file_path = os.path.join(self.preset_path, file_name + '.json')
        except AttributeError:
            file_path = None
        return file_path

    def set_presetlist(self):
        self.ui.preset_qlist.clear()
        if not os.path.isdir(self.preset_path):
            return
        for _, _, base, _ in crypy.file.iter_type(self.preset_path, '.json'):
            self.ui.preset_qlist.addItem(base)

    def set_preset(self):
        crypy.paths.create_if_not_exists(self.preset_path)
        file_name, _filtr = QtWidgets.QFileDialog.getSaveFileName(
            self, 'Save File as:', self.preset_path, filter="Json Files (*.json)")
        if not file_name:
            return
        base, ext = os.path.splitext(file_name)
        if ext.lower() != '.json':
            file_name = base + '.json'

        settings = jayson.read_dict(file_name)
        settings['default'] = {}
        custom_name = self.ui.custom_name_qckbx.isChecked()
        settings['default']['custom_name'] = custom_name
        custom_lineedit = self.ui.custom_name_qckbx.isEnabled()
        settings['default']['custom_lineedit'] = custom_lineedit
        custom_value = self.ui.custom_name_qline.text()
        settings['default']['custom_value'] = custom_value
        remove_first = self.ui.remove_first_qckbx.isChecked()
        settings['default']['remove_first'] = remove_first
        remove_first_value = self.ui.remove_first_qspin.value()
        settings['default']['remove_first_value'] = remove_first_value
        remove_last = self.ui.remove_last_qckbx.isChecked()
        settings['default']['remove_last'] = remove_last
        remove_last_value = self.ui.remove_last_qspin.value()
        settings['default']['remove_last_value'] = remove_last_value
        prefix = self.ui.prefix_qckbx.isChecked()
        settings['default']['prefix'] = prefix
        prefix_lineedit = self.ui.prefix_qline.isEnabled()
        settings['default']['prefix_lineedit'] = prefix_lineedit
        prefix_value = self.ui.prefix_qline.text()
        settings['default']['prefix_value'] = prefix_value
        suffix = self.ui.suffix_qckbx.isChecked()
        settings['default']['suffix'] = suffix
        suffix_lineedit = self.ui.suffix_qline.isEnabled()
        settings['default']['suffix_lineedit'] = suffix_lineedit
        suffix_value = self.ui.suffix_qline.text()
        settings['default']['suffix_value'] = suffix_value
        replace = self.ui.replace_qckbx.isChecked()
        settings['default']['replace'] = replace
        find_lineedit = self.ui.find_qline.isEnabled()
        settings['default']['find_lineedit'] = find_lineedit
        find_value = self.ui.find_qline.text()
        settings['default']['find_value'] = find_value
        replace_lineedit = self.ui.replace_qline.isEnabled()
        settings['default']['replace_lineedit'] = replace_lineedit
        replace_value = self.ui.replace_qline.text()
        settings['default']['replace_value'] = replace_value
        case_value = self.ui.case_qcombx.currentIndex()
        settings['default']['case_value'] = case_value
        numb = self.ui.numb_qckbx.isChecked()
        settings['default']['numb'] = numb
        end_numb = self.ui.end_numb_qckbx.isChecked()
        settings['default']['end_numb'] = end_numb
        end_numb_checkbox = self.ui.end_numb_qckbx.isEnabled()
        settings['default']['end_numb_checkbox'] = end_numb_checkbox
        numbr_indiv = self.ui.numbr_indiv_qckbx.isChecked()
        settings['default']['numbr_indiv'] = numbr_indiv
        numbr_indiv_checkbox = self.ui.numbr_indiv_qckbx.isEnabled()
        settings['default']['numbr_indiv_checkbox'] = numbr_indiv_checkbox
        numb_start_value = self.ui.numb_start_qckbx.value()
        settings['default']['numb_start_value'] = numb_start_value
        numb_step_value = self.ui.numb_step_qspin.value()
        settings['default']['numb_step_value'] = numb_step_value
        numb_zero_value = self.ui.numb_zero_qspin.value()
        settings['default']['numb_zero_value'] = numb_zero_value
        numb_seper_checkbox = self.ui.numb_seper_qline.isEnabled()
        settings['default']['numb_seper_checkbox'] = numb_seper_checkbox
        numb_seper_value = self.ui.numb_seper_qline.text()
        settings['default']['numb_seper_value'] = numb_seper_value

        jayson.write(file_name, settings, sort_keys=True)
        log.info('Preset: %s saved successfully.' % file_name)
        # Do update the list after you create the file
        self.set_presetlist()

    def get_preset(self):
        file_name = self.get_presetlist()
        if not file_name:
            return

        settings = jayson.read_dict(file_name)

        custom_name = settings['default']['custom_name']
        self.ui.custom_name_qckbx.setChecked(custom_name)
        custom_lineedit = settings['default']['custom_lineedit']
        self.ui.custom_name_qline.setEnabled(custom_lineedit)
        custom_value = settings['default']['custom_value']
        self.ui.custom_name_qline.setText(custom_value)
        remove_first = settings['default']['remove_first']
        self.ui.remove_first_qckbx.setChecked(remove_first)
        remove_first_value = settings['default']['remove_first_value']
        self.ui.remove_first_qspin.setValue(remove_first_value)
        remove_last = settings['default']['remove_last']
        self.ui.remove_last_qckbx.setChecked(remove_last)
        remove_last_value = settings['default']['remove_last_value']
        self.ui.remove_last_qspin.setValue(remove_last_value)
        prefix = settings['default']['prefix']
        self.ui.prefix_qckbx.setChecked(prefix)
        prefix_lineedit = settings['default']['prefix_lineedit']
        self.ui.prefix_qline.setEnabled(prefix_lineedit)
        prefix_value = settings['default']['prefix_value']
        self.ui.prefix_qline.setText(prefix_value)
        suffix = settings['default']['suffix']
        self.ui.suffix_qckbx.setChecked(suffix)
        suffix_lineedit = settings['default']['suffix_lineedit']
        self.ui.suffix_qline.setEnabled(suffix_lineedit)
        suffix_value = settings['default']['suffix_value']
        self.ui.suffix_qline.setText(suffix_value)
        replace = settings['default']['replace']
        self.ui.replace_qckbx.setChecked(replace)
        find_lineedit = settings['default']['find_lineedit']
        self.ui.find_qline.setEnabled(find_lineedit)
        find_value = settings['default']['find_value']
        self.ui.find_qline.setText(find_value)
        replace_lineedit = settings['default']['replace_lineedit']
        self.ui.replace_qline.setEnabled(replace_lineedit)
        replace_value = settings['default']['replace_value']
        self.ui.replace_qline.setText(replace_value)
        case_value = settings['default']['case_value']
        self.ui.case_qcombx.setCurrentIndex(case_value)
        numb = settings['default']['numb']
        self.ui.numb_qckbx.setChecked(numb)
        end_numb = settings['default']['end_numb']
        self.ui.end_numb_qckbx.setEnabled(end_numb)
        end_numb_checkbox = settings['default']['end_numb_checkbox']
        self.ui.end_numb_qckbx.setChecked(end_numb_checkbox)
        numbr_indiv = settings['default']['numbr_indiv']
        self.ui.numbr_indiv_qckbx.setEnabled(numbr_indiv)
        numbr_indiv_checkbox = settings['default']['numbr_indiv_checkbox']
        self.ui.numbr_indiv_qckbx.setChecked(numbr_indiv_checkbox)
        numb_start_value = settings['default']['numb_start_value']
        self.ui.numb_start_qckbx.setValue(numb_start_value)
        numb_step_value = settings['default']['numb_step_value']
        self.ui.numb_step_qspin.setValue(numb_step_value)
        numb_zero_value = settings['default']['numb_zero_value']
        self.ui.numb_zero_qspin.setValue(numb_zero_value)
        numb_seper_checkbox = settings['default']['numb_seper_checkbox']
        self.ui.numb_seper_qline.setEnabled(numb_seper_checkbox)
        numb_seper_value = settings['default']['numb_seper_value']
        self.ui.numb_seper_qline.setText(numb_seper_value)
        log.info('Preset: %s loaded successfully.' % file_name)

    def del_preset(self):
        file_name = self.get_presetlist()
        if file_name and os.path.isfile(file_name):
            os.remove(file_name)
            log.warn('Deleting preset: %s' % file_name)
            self.set_presetlist()
        else:
            log.warn('No preset selected.')

    # Name part starts here ---------------------------------------
    def get_name_base(self):
        sandbox_selection = get_sandbox_selection()
        sandbox_len = len(sandbox_selection)

        if self.ui.custom_name_qckbx.isChecked():
            self.ui.custom_name_qline.setEnabled(True)
            name_base = []
            name = self.ui.custom_name_qline.text()
            # str is important or else it breaks the formating
            name_base.extend([str(name) for x in range(sandbox_len)])
        else:
            self.ui.custom_name_qline.setEnabled(False)
            name_base = sandbox_selection
        return name_base

    def get_name_replace(self, name):
        if self.ui.replace_qckbx.isChecked():
            self.ui.find_qline.setEnabled(True)
            self.ui.replace_qline.setEnabled(True)
            tfind = str(self.ui.find_qline.text())
            twith = str(self.ui.replace_qline.text())
            name_replace = name.replace(tfind, twith)
        else:
            self.ui.find_qline.setEnabled(False)
            self.ui.replace_qline.setEnabled(False)
            name_replace = name
        return name_replace

    def get_name_steps_bf(self, name):
        # Get name with steps removed at front
        if self.ui.remove_first_qckbx.isChecked():
            value = self.ui.remove_first_qspin.value()
            name_steps_bf = name[value:]
        else:
            name_steps_bf = name
        return name_steps_bf

    def get_name_steps_af(self, name):
        # Get name with steps removed at back
        if self.ui.remove_last_qckbx.isChecked():
            value = self.ui.remove_last_qspin.value()
            if value != 0:
                v = value * -1
                name_steps_af = name[:v]
            else:
                name_steps_af = name
        else:
            name_steps_af = name
        return name_steps_af

    def get_name_numberless(self, name):
        # Get name with end numbers removed
        if self.ui.end_numb_qckbx.isChecked():
            digits = name.split('-')[-1]
            if digits.isdigit():
                namex = name[:-len(digits)]
                name_numberless = namex[:-1]
            else:
                name_numberless = name
        else:
            name_numberless = name
        return name_numberless

    def get_name_prefix(self):
        if self.ui.prefix_qckbx.isChecked():
            self.ui.prefix_qline.setEnabled(True)
            name_prefix = self.ui.prefix_qline.text()
        else:
            self.ui.prefix_qline.setEnabled(False)
            name_prefix = ''
        return name_prefix

    def get_name_suffix(self):
        if self.ui.suffix_qckbx.isChecked():
            self.ui.suffix_qline.setDisabled(False)
            name_suffix = self.ui.suffix_qline.text()
        else:
            self.ui.suffix_qline.setDisabled(True)
            name_suffix = ''
        return name_suffix

    # Number part starts here ---------------------------------------
    def get_num_enabled(self):
        if self.ui.numb_qckbx.isChecked():
            num_enabled = True
            self.ui.numbr_indiv_qckbx.setEnabled(True)
            self.ui.numb_seper_qline.setEnabled(True)
        else:
            num_enabled = False
            self.ui.numbr_indiv_qckbx.setEnabled(False)
            self.ui.numb_seper_qline.setEnabled(False)
            self.ui.numbr_indiv_qckbx.setEnabled(False)
            self.ui.numbr_indiv_qckbx.setChecked(False)
            self.ui.numb_start_qckbx.setValue(1)
            self.ui.numb_step_qspin.setValue(1)
            self.ui.numb_zero_qspin.setValue(1)
        return num_enabled

    def get_num_separator(self):
        if self.ui.numb_qckbx.isChecked():
            num_separator_check = self.ui.numb_seper_qline.text()
            if num_separator_check != ' ':
                num_separator = num_separator_check
            else:
                log.warn("Seperator can't be empty")
                num_separator = '-'
                self.ui.numb_seper_qline.setText('-')
        else:
            num_separator = '-'
        return num_separator

    def get_num_remove(self):
        return self.ui.end_numb_qckbx.isChecked()

    def get_num_start(self):
        if self.ui.numb_qckbx.isChecked():
            num_start = self.ui.numb_start_qckbx.value()
        else:
            num_start = 0
        return num_start

    def get_num_individual(self):
        return self.ui.numbr_indiv_qckbx.isChecked()

    def get_num_step(self):
        if self.ui.numb_qckbx.isChecked():
            num_step = self.ui.numb_step_qspin.value()
        else:
            num_step = 1
        return num_step

    def get_num_zero(self):
        if self.ui.numb_qckbx.isChecked():
            num_zero = self.ui.numb_zero_qspin.value()
        else:
            num_zero = 1
        return num_zero

    def get_name_assembled(self):
        name_base = self.get_name_base()
        name_prefix = self.get_name_prefix()
        name_suffix = self.get_name_suffix()
        name_assembled = []
        name_semifinal = []

        for name in name_base:
            name = self.get_name_replace(name)
            name = self.get_name_steps_bf(name)
            name = self.get_name_steps_af(name)
            name = self.get_name_numberless(name)

            name_part = str(name_prefix + name + name_suffix)
            name_semifinal.append(name_part)
        name_assembled = name_semifinal
        return name_assembled

    def get_num_assembled(self):
        name_assembled = self.get_name_assembled()
        name_len = len(name_assembled)
        num_start = self.get_num_start()
        num_zero = self.get_num_zero()
        num_separator = self.get_num_separator()
        num_individual = self.get_num_individual()
        num_step = self.get_num_step()

        x = 0
        num_list = []
        num_semifinal = []

        for name in name_assembled:
            # Start & num_step
            if num_start == 0:
                if name_len <= 1:
                    num_part = ''
                else:
                    # if self.ui.custom_name_qckbx.isChecked():
                    # Replaced with a unique check
                    if len(name_assembled) != len(set(name_assembled)):
                        if len(name) != 0:
                            if x == 0:
                                num_part = ''
                                x += 1
                            else:
                                num_part = '%s%i' % ('-', num_start + 1 + x)
                                x += 1
                        else:
                            num_part = ''
                    else:
                        num_part = ''
            else:
                if num_individual is False:
                    num1 = num_start + x
                    if num_step == 1:
                        x += 1
                    else:
                        x += num_step

                if num_individual is True:
                    if Counter(num_list).get(name) is None:
                        num1 = num_start
                        num_list.append(name)
                    else:
                        c = Counter(num_list).get(name)
                        num_list.append(name)
                        if num_step == 1:
                            num1 = num_start + c
                        else:
                            num1 = num_start + c * num_step

                # Leading zero logic
                num2 = str(num1).zfill(num_zero)
                numx = num2

                if num_start != 0:
                    num_part = '%s%s' % (num_separator, numx)
                else:
                    num_part = ''

            name_new = name + str(num_part)
            num_semifinal.append(name_new)

        num_assembled = num_semifinal
        return num_assembled

    def get_case_selection(self):
        case_selection = self.ui.case_qcombx.currentText()
        return case_selection

    def get_name_final(self):
        num_assembled = self.get_num_assembled()
        case_selection = self.get_case_selection()
        name_final = []

        for name in num_assembled:
            # All lowercase or uppercase if checked
            if case_selection == 'No case changes':
                name_case = name
            if case_selection == 'All lower case':
                name_case = name.lower()
            if case_selection == 'All upper case':
                name_case = name.upper()
            if case_selection == 'Capitalize':
                name_case = name.capitalize()
            if case_selection == 'Title':
                name_case = name.title()
            if case_selection == 'Swapcase':
                name_case = name.swapcase()
            name_final.append(name_case)
        return name_final

    def get_name_preview(self):
        name_final = self.get_name_final()
        sandbox_selection = get_sandbox_selection()
        preview_list = []

        for name in name_final:
            if name in sandbox_selection:
                preview_list.append(name)
            else:
                try:
                    sandbox.object.get_position(name)
                    preview_list.append('%s <! name conflict!' % name)
                except RuntimeError:
                    preview_list.append(name)
                except AttributeError:
                    preview_list.append(name)

        name_preview = '\n'.join(map(str, preview_list))
        self.ui.preview_browser.setText(name_preview)
        return name_preview

    def rename_function(self):
        if sandbox is None:
            log.info('Sandbox Lib is not imported')
            return

        sandbox_selection = get_sandbox_selection()
        name_final = self.get_name_final()
        sandbox_tmp_list = list(sandbox_selection)
        sandbox_random_list = []

        if set(name_final).isdisjoint(sandbox_selection) is False:
            # No exact name match - Normal rename
            for sandbox_name, name_new in zip(sandbox_selection, name_final):
                try:
                    sandbox.object.rename_object(sandbox_name, name_new)
                    # log.info('Geometry %s renamed to %s.' % (sandbox_name, name_new))
                except RuntimeError:
                    log.warn('Geometry %s could not be renamed to %s.' % (sandbox_name, name_new))
        else:
            # Exact name found - Rename the objekt first in something else
            for sandbox_name in sandbox_selection:
                try:
                    name_random = str(uuid.uuid4())
                    sandbox.object.rename_object(sandbox_name, name_random)
                except RuntimeError:
                    name_random = str(uuid.uuid4())
                    sandbox.object.rename_object(sandbox_name, name_random)
                sandbox_random_list.append(name_random)

            for random_name, name_new, sandbox_name in zip(sandbox_random_list, name_final, sandbox_tmp_list):
                try:
                    sandbox.object.rename_object(random_name, name_new)
                    # log.info('Geometry %s renamed to %s.' % (sandbox_name, name_new))
                except RuntimeError:
                    sandbox.object.rename_object(random_name, sandbox_name)
                    log.warn('Geometry %s could not be renamed to %s.' % (sandbox_name, name_new))


def get_sandbox_selection():
    if sandbox is None:
        # This is a placeholder list for non sandbox environments
        return ['primitive_sphere-331',
                'book_b-1',
                'basicentity',
                'primitive_sphere-2',
                'book_b-2', 'entity-2',
                'primitive_sphere-3',
                'primitive_sphere-91']
    else:
        return sandbox.selection.get_object_names()

if __name__ == "__main__":
    RenameTool.run_standalone()
    # RenameTool.run()
