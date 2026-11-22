"""
Copyright 2001-2016 Crytek GmbH / Crytek Group. All rights reserved.
"""
from functools import partial

# Disable Missing docstring (protected module)
# pylint: disable=C0111


def bind_checkbox(widget, setting):
    def on_widget_changed(checkbox_state, setting=setting):
        checked = checkbox_state != 0
        if checked != setting.value:
            setting.value = checked

    def on_setting_changed(setting, checkbox=widget):
        if checkbox.isChecked() != setting.value:
            checkbox.setChecked(setting.value)

    def on_widget_destroyed(setting=setting, callback=on_setting_changed):
        setting.remove_callback(callback)

    # Call just so widget is updated to existing setting value immediately.
    on_setting_changed(setting)

    widget.clicked[bool].connect(on_widget_changed)
    widget.destroyed.connect(on_widget_destroyed)
    setting.register_callback(on_setting_changed)
    if setting.tooltip and not widget.toolTip():
        widget.setToolTip(setting.tooltip)


def bind_lineedit(widget, string_setting):
    def on_widget_changed(text, setting=string_setting):
        if text != setting.value:
            setting.value = text

    def on_setting_changed(setting, lineedit=widget):
        if lineedit.text() != setting.value:
            lineedit.setText(setting.value)

    def on_widget_destroyed(setting=string_setting, callback=on_setting_changed):
        setting.remove_callback(callback)

    # Call just so widget is updated to existing setting value immediately.
    on_setting_changed(string_setting)

    widget.textChanged.connect(on_widget_changed)
    widget.destroyed.connect(on_widget_destroyed)
    string_setting.register_callback(on_setting_changed)


def bind_textedit(widget, string_setting):
    def on_widget_changed(textedit=widget, setting=string_setting):
        if textedit.toPlainText() != setting.value:
            setting.value = textedit.toPlainText()

    def on_setting_changed(setting, textedit=widget):
        if textedit.toPlainText() != setting.value:
            textedit.setPlainText(setting.value)

    def on_widget_destroyed(setting=string_setting, callback=on_setting_changed):
        setting.remove_callback(callback)

    # Call just so widget is updated to existing setting value immediately.
    on_setting_changed(string_setting)

    widget.textChanged.connect(on_widget_changed)
    widget.destroyed.connect(on_widget_destroyed)
    string_setting.register_callback(on_setting_changed)


def bind_spinbox(widget, int_setting):
    def on_widget_changed(widget_value, setting=int_setting):
        if widget_value != setting.value:
            setting.value = widget_value

    def on_setting_changed(setting, widget=widget):
        if widget.value() != setting.value:
            widget.setValue(setting.value)

    def on_widget_destroyed(setting=int_setting, callback=on_setting_changed):
        setting.remove_callback(callback)

    widget.setMinimum(int_setting.minimum)
    widget.setMaximum(int_setting.maximum)

    # Call just so widget is updated to existing setting value immediately.
    on_setting_changed(int_setting)

    widget.valueChanged.connect(on_widget_changed)
    widget.destroyed.connect(on_widget_destroyed)
    int_setting.register_callback(on_setting_changed)


def bind_listwidget(widget, setting):
    """
    TODO: on_widget_changed is not implemented here! There seems to be no easy way of
    getting a QListWidget to emit changed signals when order was changed, delete key pressed or
    test was edited without re-implementing it. And yeah that's what we need to do:
    re-implement with signals and nice methods for all that.
    """
    def on_setting_changed(setting=setting, widget=widget):
        current_list = [widget.item(i).text() for i in range(widget.count())]
        if current_list != setting.value:
            selected = [i.text() for i in widget.selectedItems()]
            widget.clear()
            widget.insertItems(0, setting.value)
            [widget.item(i).setSelected(True) for i in range(widget.count())
             if widget.item(i).text() in selected]

    # Call just so widget is updated to existing setting value immediately.
    on_setting_changed()

    widget.destroyed.connect(partial(setting.remove_callback, on_setting_changed))
    setting.register_callback(on_setting_changed)


def bind_combobox_list(widget, setting):
    """
    There does not seem to be a proper editingFinished signal.
    So we sidecar the keyPressEvent to see if there was actually an item added.
    """
    def on_widget_changed(event):
        _keyPressEvent(event)
        current_list = [widget.itemText(i) for i in range(widget.count())]
        if current_list != setting.value:
            setting.value = current_list

    def on_setting_changed(setting=setting, widget=widget):
        current_list = [widget.itemText(i) for i in range(widget.count())]
        if current_list != setting.value:
            current_text = widget.currentText()
            widget.clear()
            widget.insertItems(0, setting.value)
            if current_text in setting.value:
                widget.setCurrentIndex(setting.value.index(current_text))

    _keyPressEvent = widget.keyPressEvent
    widget.keyPressEvent = on_widget_changed

    # Call just so widget is updated to existing setting value immediately.
    on_setting_changed()

    widget.destroyed.connect(partial(setting.remove_callback, on_setting_changed))
    setting.register_callback(on_setting_changed)


def bind_rolling_combobox(widget, setting):
    # flag for bypassing internal changes
    widget._settings_change = False

    def on_widget_changed(text, setting=setting, widget=widget):
        if widget._settings_change:
            return
        setting.append_value(text)
        on_setting_changed()

    def _background_change(setting=setting, widget=widget):
        widget._settings_change = True
        widget.clear()
        widget.insertItems(0, setting.value)
        widget._settings_change = False

    def on_key_pressed(event):
        _keyPressEvent(event)
        current_list = [widget.itemText(i) for i in range(widget.count())]
        if current_list != setting.value:
            setting.value = current_list
            _background_change()

    def on_setting_changed(setting=setting, widget=widget):
        current_list = [widget.itemText(i) for i in range(widget.count())]
        if current_list != setting.value:
            _background_change()

    _keyPressEvent = widget.keyPressEvent
    widget.keyPressEvent = on_key_pressed

    # Call just so widget is updated to existing setting value immediately.
    on_setting_changed()

    widget.currentIndexChanged[str].connect(on_widget_changed)
    widget.destroyed.connect(partial(setting.remove_callback, on_setting_changed))
    setting.register_callback(on_setting_changed)


def bind_tagfield(widget, setting):
    def on_widget_changed(widget_value, setting=setting):
        # tagfield checks itself for actual change
        setting.value = widget_value

    def on_setting_changed(setting, widget=widget):
        if sorted(setting.value) != sorted(widget.tags):
            widget.tags = setting.value

    def on_widget_destroyed(setting=setting, callback=on_setting_changed):
        setting.remove_callback(callback)

    # Call just so widget is updated to existing setting value immediately.
    on_setting_changed(setting)

    widget.changed.connect(on_widget_changed)
    widget.destroyed.connect(on_widget_destroyed)
    setting.register_callback(on_setting_changed)


def bind_path_field(widget, setting):
    def on_widget_changed(widget_value, setting=setting):
        setting.value = widget_value

    def on_setting_changed(setting, widget=widget):
        if setting.value != widget.path:
            widget.set_path(setting.value)

    def on_widget_destroyed(setting=setting, callback=on_setting_changed):
        setting.remove_callback(callback)

    # Call just so widget is updated to existing setting value immediately.
    on_setting_changed(setting)

    widget.path_changed.connect(on_widget_changed)
    widget.destroyed.connect(on_widget_destroyed)
    setting.register_callback(on_setting_changed)


def bind_action(widget, setting):
    def on_widget_changed(state, setting=setting):
        if state != setting.value:
            setting.value = state

    def on_setting_changed(setting, widget=widget):
        if widget.isChecked() != setting.value:
            widget.setChecked(setting.value)

    def on_widget_destroyed(setting=setting, callback=on_setting_changed):
        setting.remove_callback(callback)

    widget.setCheckable(True)
    # Call just so widget is updated to existing setting value immediately.
    on_setting_changed(setting)

    widget.toggled[bool].connect(on_widget_changed)
    widget.destroyed.connect(on_widget_destroyed)
    setting.register_callback(on_setting_changed)


def bind_tabwidget(widget, setting):
    def on_widget_changed(index, setting=setting):
        if index != setting.value:
            setting.value = index

    def on_setting_changed(setting, widget=widget):
        if widget.currentIndex() != setting.value:
            widget.setCurrentIndex(setting.value)

    def on_widget_destroyed(setting=setting, callback=on_setting_changed):
        setting.remove_callback(callback)

    on_setting_changed(setting)

    widget.currentChanged.connect(on_widget_changed)
    widget.destroyed.connect(on_widget_destroyed)
    setting.register_callback(on_setting_changed)


def bind_combobox_int(widget, setting):
    def on_widget_changed(widget_value, setting=setting):
        if widget_value != setting.value:
            setting.value = widget_value

    def on_setting_changed(setting, widget=widget):
        if widget.currentIndex() != setting.value:
            widget.setCurrentIndex(setting.value)

    def on_widget_destroyed(setting=setting, callback=on_setting_changed):
        setting.remove_callback(callback)

    # Call just so widget is updated to existing setting value immediately.
    on_setting_changed(setting)

    widget.currentIndexChanged.connect(on_widget_changed)
    widget.destroyed.connect(on_widget_destroyed)
    setting.register_callback(on_setting_changed)


def bind_radiobuttons(widgets, setting):
    for i, widget in enumerate(widgets):
        def on_widget_changed(widget_value, setting=setting, index=i):
            if widget_value is True:
                setting.value = index

        def on_setting_changed(setting=setting, widget=widget, index=i):
            if setting.value == index and not widget.isChecked():
                widget.setChecked(True)

        def on_widget_destroyed(setting=setting, callback=on_setting_changed):
            setting.remove_callback(callback)

        # Call just so widget is updated to existing setting value immediately.
        on_setting_changed()

        widget.toggled.connect(on_widget_changed)
        widget.destroyed.connect(on_widget_destroyed)
        setting.register_callback(on_setting_changed)


def bind_expandable_frame(widget, setting):
    def on_widget_changed(state, setting=setting):
        if state != setting.value:
            setting.value = state

    def on_setting_changed(setting, widget=widget):
        if widget.open != setting.value:
            widget.open = setting.value

    def on_widget_destroyed(setting=setting, callback=on_setting_changed):
        setting.remove_callback(callback)

    # Call just so widget is updated to existing setting value immediately.
    on_setting_changed(setting)

    widget.toggled.connect(on_widget_changed)
    widget.destroyed.connect(on_widget_destroyed)
    setting.register_callback(on_setting_changed)
