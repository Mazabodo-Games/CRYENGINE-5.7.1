# Copyright 2026 Mazabodo. Custom addition to CRYENGINE 5.7.1, shared with the CRYENGINE community.
# Anyone interested is welcome to use and improve it.

"""Bridge Export Tool window for 3ds Max (PySide2): same four tabs and wording as the Blender panel."""

import json
import os

try:
    from PySide2 import QtCore, QtGui, QtWidgets  # 3ds Max 2022-2024
except ImportError:
    from PySide6 import QtCore, QtGui, QtWidgets  # 3ds Max 2025+
from pymxs import runtime as rt

import bridge_export_tool as tool
from bridge_export_core import organize
from bridge_export_core import targets
# Code Modification - Bridge Export Tool LODs: every LOD label, range, tooltip and preset comes from the shared core.
from bridge_export_core import lods
# End of Code Modification - Bridge Export Tool LODs
# Code Modification - Bridge Export Tool Character Scene Fix: labels, tooltips and defaults shared with Blender.
from bridge_export_core import character_fix
# End of Code Modification - Bridge Export Tool Character Scene Fix
# Code Modification - Bridge Export Tool UI Parity: labels, tooltips and the project list are shared with Blender.
from bridge_export_core import projects
from bridge_export_core.ui_layout import LABELS, TOOLTIPS, group_title
# End of Code Modification - Bridge Export Tool UI Parity

_window = [None]


def _main_window():
    try:
        import qtmax
        return qtmax.GetQMaxMainWindow()
    except ImportError:
        return None


class BridgeWindow(QtWidgets.QDialog):
    def __init__(self, parent=None):
        super(BridgeWindow, self).__init__(parent)
        self.setWindowTitle("Bridge Export Tool")
        layout = QtWidgets.QVBoxLayout(self)

        connection = QtWidgets.QGroupBox("Sandbox connection")
        row = QtWidgets.QHBoxLayout(connection)
        self.connection_label = QtWidgets.QLabel("Not connected")
        connect = QtWidgets.QPushButton("Connect")
        connect.clicked.connect(self.on_connect)
        row.addWidget(self.connection_label, 1)
        row.addWidget(connect)
        layout.addWidget(connection)

        tabs = QtWidgets.QTabWidget()
        # All four tabs stay readable: no eliding and no scroll arrows (the window's minimum width makes room instead).
        tabs.setUsesScrollButtons(False)
        tabs.setElideMode(QtCore.Qt.ElideNone)
        self._pages = [self._props_tab(), self._characters_tab(),
                       self._todo_tab("Animations"), self._settings_tab()]
        for page, title in zip(self._pages, ("Props", "Characters", "Animations", "Settings")):
            tabs.addTab(self._scroll(page), title)
        layout.addWidget(tabs, 1)
        self._tabs = tabs
        # The skeleton list follows the scene: refreshed whenever the Characters tab is shown.
        tabs.currentChanged.connect(lambda index: self.refresh_skeletons() if index == 1 else None)

        self.status = QtWidgets.QLabel("Ready")
        self.status.setWordWrap(True)
        layout.addWidget(self.status)
        tool._listeners.append(self.status.setText)

        # Code Modification - Bridge Export Tool Live Link: Live Link and Update on scene save callbacks exist only while
        # their checkbox is on and this window is open (installed in showEvent, removed in closeEvent).
        from . import live_max
        self.live_sync = live_max.LiveSync(self.options, self)
        self.live_link.toggled.connect(lambda checked: self.live_sync.set_live(checked and self.isVisible()))
        self.update_on_save.toggled.connect(
            lambda checked: self.live_sync.set_update_on_save(checked and self.isVisible()))
        # End of Code Modification - Bridge Export Tool Live Link

        self.refresh_target()
        self.refresh_skeletons()
        self._apply_size_limits()

    # Window size: the window used to open 360 px wide, which cut the title and the tabs and showed a horizontal
    # scroll bar. Sizes below are in logical pixels and scaled by the screen DPI; the last size and position are kept.
    BASE_SIZE = (500, 700)
    MIN_HEIGHT = 420

    def _dpi_scale(self):
        # Qt already scales logical pixels when high-DPI scaling is on (device pixel ratio > 1); otherwise the
        # logical DPI tells the Windows display scale.
        screen = self.screen() if hasattr(self, "screen") else QtWidgets.QApplication.primaryScreen()
        if screen is None or screen.devicePixelRatio() > 1.0:
            return 1.0
        return max(1.0, screen.logicalDotsPerInch() / 96.0)

    def _content_min_width(self):
        """Narrowest width that shows the four tabs and every page without a horizontal scroll bar."""
        # The application style: in 3ds Max the widget's own style() wrapper can point at a deleted C++ object.
        style = QtWidgets.QApplication.style()
        scroll_bar = style.pixelMetric(QtWidgets.QStyle.PM_ScrollBarExtent) if style is not None else 17
        pages = max(page.minimumSizeHint().width() for page in self._pages) + scroll_bar + 8
        tab_bar = self._tabs.tabBar().sizeHint().width() + 8
        title = QtGui.QFontMetrics(self.font()).horizontalAdvance("Bridge Export Tool") + 160  # title text + caption buttons
        margins = self.layout().contentsMargins()
        return max(pages, tab_bar, title) + margins.left() + margins.right() + 4

    def _apply_size_limits(self):
        scale = self._dpi_scale()
        self.setMinimumSize(self._content_min_width(), int(self.MIN_HEIGHT * scale))
        width = max(int(self.BASE_SIZE[0] * scale), self.minimumWidth())
        height = max(int(self.BASE_SIZE[1] * scale), self.minimumHeight())
        self.resize(width, height)

    def restore_placement(self):
        """Last size and position, when the saved window still lands on a connected screen."""
        stored = organize.load_settings().get("max_window_geometry", "")
        if stored and self.restoreGeometry(QtCore.QByteArray.fromBase64(stored.encode("ascii"))):
            centre = self.frameGeometry().center()
            if any(screen.availableGeometry().contains(centre) for screen in QtWidgets.QApplication.screens()):
                self.resize(max(self.width(), self.minimumWidth()), max(self.height(), self.minimumHeight()))
                return
        self._apply_size_limits()
        parent = self.parentWidget()
        area = parent.frameGeometry() if parent else QtWidgets.QApplication.primaryScreen().availableGeometry()
        self.move(area.center() - self.rect().center())

    def save_placement(self):
        settings = organize.load_settings()
        settings["max_window_geometry"] = bytes(self.saveGeometry().toBase64()).decode("ascii")
        organize.save_settings(settings)

    def hideEvent(self, event):
        self.save_placement()
        super(BridgeWindow, self).hideEvent(event)

    def showEvent(self, event):
        super(BridgeWindow, self).showEvent(event)
        # Code Modification - Bridge Export Tool Live Link: reopening the window restores the callbacks still checked.
        self.live_sync.set_live(self.live_link.isChecked())
        self.live_sync.set_update_on_save(self.update_on_save.isChecked())
        if self.status.setText not in tool._listeners:
            tool._listeners.append(self.status.setText)
        # End of Code Modification - Bridge Export Tool Live Link

    def closeEvent(self, event):
        if self.status.setText in tool._listeners:
            tool._listeners.remove(self.status.setText)
        # Code Modification - Bridge Export Tool Live Link: a closed window leaves no callback behind in 3ds Max.
        self.live_sync.shutdown()
        # End of Code Modification - Bridge Export Tool Live Link
        self.save_placement()
        super(BridgeWindow, self).closeEvent(event)

    @staticmethod
    def _scroll(widget):
        area = QtWidgets.QScrollArea()
        area.setWidgetResizable(True)
        area.setWidget(widget)
        # Pages never scroll sideways; the window's minimum width fits them.
        area.setHorizontalScrollBarPolicy(QtCore.Qt.ScrollBarAlwaysOff)
        return area

    def _props_tab(self):
        page = QtWidgets.QWidget()
        form = QtWidgets.QVBoxLayout(page)
        self.send_to_scene = QtWidgets.QCheckBox(LABELS["send_to_scene"])
        self.send_to_scene.setChecked(True)
        form.addWidget(self.send_to_scene)
        distance_row = QtWidgets.QHBoxLayout()
        distance_row.addWidget(QtWidgets.QLabel(LABELS["distance"]))
        self.distance = QtWidgets.QDoubleSpinBox()
        self.distance.setRange(0.1, 100.0)
        self.distance.setValue(2.0)
        distance_row.addWidget(self.distance)
        form.addLayout(distance_row)
        self.existing = QtWidgets.QComboBox()
        self.existing.addItems([LABELS["existing_replace"], LABELS["existing_place_new"]])
        form.addWidget(QtWidgets.QLabel(LABELS["existing"]))
        form.addWidget(self.existing)
        self.live_link = QtWidgets.QCheckBox(LABELS["live_link"])
        self.live_link.setToolTip(TOOLTIPS["live_link"])
        form.addWidget(self.live_link)
        # The destination is set in Settings > Engine and project; shown here so the user sees where models go.
        self.destination_label = QtWidgets.QLabel()
        self.destination_label.setWordWrap(True)
        form.addWidget(self.destination_label)
        # Code Modification - Bridge Export Tool LODs: same group as the Blender Props tab, built from lods.py.
        form.addWidget(self._lods_group())
        # End of Code Modification - Bridge Export Tool LODs
        selected = QtWidgets.QPushButton(LABELS["export_selected"])
        selected.clicked.connect(lambda: self.on_export(False))
        everything = QtWidgets.QPushButton(LABELS["export_all"])
        everything.clicked.connect(lambda: self.on_export(True))
        form.addWidget(selected)
        form.addWidget(everything)
        form.addStretch(1)
        return page

    # Code Modification - Bridge Export Tool LODs: the LODs group of the Props tab. Values live in the shared per-user
    # settings (lods_enabled, lods_preset, lods_count, lods_levels, lods_lod_ratio) so Blender shows the same state.
    # Editing any level switches Preset to Custom, like the collision Quality presets.
    def _lods_group(self):
        group = QtWidgets.QGroupBox("LODs")
        group.setToolTip(lods.TOOLTIPS["group"])
        box = QtWidgets.QVBoxLayout(group)
        self.lods_enabled = QtWidgets.QCheckBox("Generate LODs")
        self.lods_enabled.setToolTip(lods.TOOLTIPS["enabled"])
        box.addWidget(self.lods_enabled)

        top = QtWidgets.QFormLayout()
        self.lods_preset = QtWidgets.QComboBox()
        for key in lods.PRESET_ORDER:
            self.lods_preset.addItem(lods.PRESET_LABELS[key], key)
            self.lods_preset.setItemData(self.lods_preset.count() - 1, lods.PRESET_TOOLTIPS[key], QtCore.Qt.ToolTipRole)
        self.lods_count = QtWidgets.QSpinBox()
        self.lods_count.setRange(lods.MIN_COUNT, lods.MAX_COUNT)
        self.lods_lod_ratio = QtWidgets.QSpinBox()
        # LodRatio is a byte on the placed object.
        self.lods_lod_ratio.setRange(1, 255)
        for label, widget, tooltip in (("Preset", self.lods_preset, lods.TOOLTIPS["preset"]),
                                       ("LOD count", self.lods_count, lods.TOOLTIPS["count"]),
                                       ("Instance LodRatio", self.lods_lod_ratio, lods.TOOLTIPS["lod_ratio"])):
            widget.setToolTip(tooltip)
            top.addRow(label, widget)
            top.labelForField(widget).setToolTip(tooltip)
        box.addLayout(top)

        self._lod_rows_box = QtWidgets.QVBoxLayout()
        box.addLayout(self._lod_rows_box)
        # Shown only when no Sandbox is open for the chosen project: the LODs are then built at its next start.
        self.lods_offline = QtWidgets.QLabel(lods.TOOLTIPS["offline"])
        self.lods_offline.setWordWrap(True)
        box.addWidget(self.lods_offline)
        add = QtWidgets.QPushButton("Add LODs to sent model")
        add.setToolTip(lods.TOOLTIPS["add_lods"])
        add.clicked.connect(self.on_add_lods)
        box.addWidget(add)
        self.lods_status = QtWidgets.QLabel()
        self.lods_status.setWordWrap(True)
        box.addWidget(self.lods_status)

        self._lod_rows = []
        # Estimated switch distances per LOD number, from the last finished job: (metres, LodRatio of that send).
        self._lod_distances = {}
        self._lod_jobs = {}
        self._lod_poll_ticks = 0
        self._lod_timer = QtCore.QTimer(self)
        self._lod_timer.setInterval(1000)
        self._lod_timer.timeout.connect(self._poll_lod_jobs)
        self._loading_lods = False
        self._show_lods()
        self.lods_enabled.toggled.connect(lambda checked: self._save_lods(lods_enabled=bool(checked)))
        self.lods_preset.currentIndexChanged.connect(lambda _index: self._choose_lod_preset())
        self.lods_count.valueChanged.connect(lambda value: self._save_lods(rebuild=True, lods_count=int(value)))
        self.lods_lod_ratio.valueChanged.connect(lambda value: self._save_lods(lods_lod_ratio=int(value)))
        return group

    def _show_lods(self):
        """Shows the stored settings (the preset's levels, or the custom rows) without saving them back."""
        self._loading_lods = True
        try:
            settings = organize.load_settings()
            self.lods_enabled.setChecked(bool(settings["lods_enabled"]))
            self.lods_preset.setCurrentIndex(max(0, self.lods_preset.findData(settings["lods_preset"])))
            self.lods_count.setValue(len(lods.levels_for(settings)))
            self.lods_lod_ratio.setValue(lods.to_options(dict(settings, lods_enabled=True))["lods"]["lod_ratio"])
            self._build_lod_rows(lods.levels_for(settings))
        finally:
            self._loading_lods = False

    def _save_lods(self, rebuild=False, **values):
        if self._loading_lods:
            return
        settings = organize.load_settings()
        settings.update(values)
        organize.save_settings(settings)
        if rebuild:
            # Deferred: the signal may come from a widget the rebuild deletes.
            QtCore.QTimer.singleShot(0, self._show_lods)
        else:
            self._update_lod_rows(lods.levels_for(settings))

    def _choose_lod_preset(self):
        if self._loading_lods:
            return
        key = self.lods_preset.currentData()
        settings = organize.load_settings()
        if key == "custom":
            # Custom starts from the rows on screen, so switching keeps what the user sees.
            self._save_lods(rebuild=True, lods_preset="custom", lods_levels=lods.levels_for(settings))
        else:
            self._save_lods(rebuild=True, lods_preset=key, lods_count=lods.PRESETS[key]["count"])

    def _edit_lod_level(self, index, field, value):
        if self._loading_lods:
            return
        levels = lods.levels_for(organize.load_settings())
        if field == "method":
            levels = lods.set_level_method(levels, index, value)
        else:
            levels[index][field] = value
        # A changed method or Target shows other fields, so those rebuild; plain values only refresh the row states.
        self._loading_lods = True
        try:
            self.lods_preset.setCurrentIndex(self.lods_preset.findData("custom"))
        finally:
            self._loading_lods = False
        self._save_lods(rebuild=field in ("method", "target"), lods_preset="custom", lods_levels=levels)

    def _build_lod_rows(self, levels):
        while self._lod_rows_box.count():
            item = self._lod_rows_box.takeAt(0)
            if item.widget() is not None:
                item.widget().hide()
                item.widget().deleteLater()
        self._lod_rows = []
        states = lods.validate(levels)
        for index, (level, state) in enumerate(zip(levels, states)):
            row = QtWidgets.QGroupBox("LOD %d" % state["lod"])
            layout = QtWidgets.QFormLayout(row)
            method = QtWidgets.QComboBox()
            for key, label, tooltip in lods.METHODS:
                method.addItem(label, key)
                position = method.count() - 1
                reason = state["disabled_methods"].get(key)
                # Card methods are kept in the list on earlier rows but cannot be picked; the reason is the tooltip.
                method.setItemData(position, reason or tooltip, QtCore.Qt.ToolTipRole)
                if reason:
                    method.model().item(position).setEnabled(False)
            method.setCurrentIndex(max(0, method.findData(level["method"])))
            method.setToolTip(lods.METHOD_TOOLTIPS.get(level["method"], ""))
            method.currentIndexChanged.connect(
                lambda _position, index=index, combo=method: self._edit_lod_level(index, "method", combo.currentData()))
            layout.addRow("Method", method)
            fields = {}
            for field, label, kind, low, high, tooltip in lods.FIELDS.get(level["method"], ()):
                widget = self._lod_field_widget(index, field, kind, low, high, level.get(field))
                widget.setToolTip(tooltip)
                layout.addRow(label, widget)
                layout.labelForField(widget).setToolTip(tooltip)
                fields[field] = widget
            notes = QtWidgets.QLabel()
            notes.setWordWrap(True)
            layout.addRow(notes)
            distance = QtWidgets.QLabel()
            distance.setToolTip(lods.TOOLTIPS["distance"])
            layout.addRow(distance)
            self._lod_rows_box.addWidget(row)
            self._lod_rows.append({"layout": layout, "fields": fields, "notes": notes, "distance": distance})
        self._update_lod_rows(levels)

    def _lod_field_widget(self, index, field, kind, low, high, value):
        if kind == "choice":
            widget = QtWidgets.QComboBox()
            for choice in low:
                widget.addItem(str(choice).capitalize() if isinstance(choice, str) else str(choice), choice)
            widget.setCurrentIndex(max(0, widget.findData(value)))
            widget.currentIndexChanged.connect(
                lambda _position, combo=widget: self._edit_lod_level(index, field, combo.currentData()))
        elif kind == "bool":
            widget = QtWidgets.QCheckBox()
            widget.setChecked(bool(value))
            widget.toggled.connect(lambda checked: self._edit_lod_level(index, field, bool(checked)))
        elif kind == "int":
            widget = QtWidgets.QSpinBox()
            widget.setRange(int(low), int(high))
            widget.setValue(int(value or low))
            widget.valueChanged.connect(lambda number: self._edit_lod_level(index, field, int(number)))
        else:
            widget = QtWidgets.QDoubleSpinBox()
            widget.setDecimals(3 if low < 0.01 else 2)
            widget.setRange(low, high)
            widget.setSingleStep(1.0 if high > 10.0 else (0.005 if low < 0.01 else 0.05))
            widget.setValue(float(value if value is not None else low))
            widget.valueChanged.connect(lambda number: self._edit_lod_level(index, field, float(number)))
        return widget

    def _update_lod_rows(self, levels):
        """Warnings, errors, the switch distance and which Reduce target field shows, without rebuilding the rows."""
        ratio = self.lods_lod_ratio.value()
        for row, level, state in zip(self._lod_rows, levels, lods.validate(levels)):
            # Percent and Triangles are alternatives: only the one the Target uses is shown (hidden, not greyed out).
            for field, wanted in (("percent", "percent"), ("triangles", "triangles")):
                widget = row["fields"].get(field)
                if widget is not None and "target" in row["fields"]:
                    visible = level.get("target") == wanted
                    widget.setVisible(visible)
                    row["layout"].labelForField(widget).setVisible(visible)
            lines = ["Error: %s" % error for error in state["errors"]] + state["warnings"]
            row["notes"].setText("\n".join(lines))
            row["notes"].setVisible(bool(lines))
            measured = self._lod_distances.get(state["lod"])
            if measured is None:
                row["distance"].setText(lods.distance_label(state["lod"]))
            else:
                # The estimate scales with LodRatio, so it follows the field after the send.
                row["distance"].setText(lods.distance_label(state["lod"], measured[0] * ratio / float(measured[1]), ratio))

    def on_add_lods(self):
        try:
            replies = tool.add_lods_to_sent(list(rt.selection))
        except Exception as error:
            tool.log(str(error))
            self.lods_status.setText(str(error))
            return
        self.lods_status.setText("\n".join("%s: %s" % (name, lods.reply_summary(reply)) for name, reply in replies))
        self._track_lod_jobs([(name, reply) for name, reply in replies])

    def _track_lod_jobs(self, entries):
        """entries: [(asset name, "lods" reply entry)]. Live jobs are polled with lod_status until they finish; their
        levels give the switch distances shown under each row."""
        ratio = self.lods_lod_ratio.value()
        for name, entry in entries:
            if entry and entry.get("state") == "queued" and entry.get("job") is not None:
                self._lod_jobs[str(entry["job"])] = (name, ratio)
        if self._lod_jobs:
            self._lod_poll_ticks = 0
            self._lod_timer.start()

    def _poll_lod_jobs(self):
        self._lod_poll_ticks += 1
        try:
            status = tool.lod_status()
        except Exception as error:
            status = None
            tool.log("LOD status: %s" % error)
        # Ten minutes covers the slowest bakes; a Sandbox closed meanwhile ends the polling.
        if status is None or self._lod_poll_ticks > 600:
            self._lod_timer.stop()
            self._lod_jobs.clear()
            return
        lines = []
        for job in status.get("jobs", []):
            key = str(job.get("job"))
            if key not in self._lod_jobs:
                continue
            name, ratio = self._lod_jobs.pop(key)
            lines.append("%s: %s" % (name, lods.reply_summary(job)))
            for level in job.get("levels", []):
                if level.get("est_distance_m") is not None and not level.get("error"):
                    self._lod_distances[int(level.get("lod", 0))] = (float(level["est_distance_m"]), ratio)
        if lines:
            self.lods_status.setText("\n".join(lines))
            for line in lines:
                tool.log(line)
            self._update_lod_rows(lods.levels_for(organize.load_settings()))
        if not self._lod_jobs:
            self._lod_timer.stop()
    # End of Code Modification - Bridge Export Tool LODs

    # Characters: same controls and wording as the Blender Characters tab. Characters always compile through the
    # engine's Resource Compiler (bridge_export_core.delivery.deliver_character).
    def _characters_tab(self):
        page = QtWidgets.QWidget()
        form = QtWidgets.QVBoxLayout(page)
        # Same destination as Props (Settings > Engine and project); each character gets its own folder in it.
        self.character_destination_label = QtWidgets.QLabel()
        self.character_destination_label.setWordWrap(True)
        form.addWidget(self.character_destination_label)

        skeleton = QtWidgets.QGroupBox("Skeleton")
        skeleton_box = QtWidgets.QVBoxLayout(skeleton)
        row = QtWidgets.QHBoxLayout()
        self.skeleton_root = QtWidgets.QComboBox()
        # Long rig names must not widen the window: the list shrinks and shows the full name in its popup.
        self.skeleton_root.setSizeAdjustPolicy(QtWidgets.QComboBox.AdjustToMinimumContentsLengthWithIcon)
        self.skeleton_root.setMinimumContentsLength(14)
        self.skeleton_root.setToolTip("Biped root or top bone of the rig to export")
        self.skeleton_root.currentIndexChanged.connect(lambda _index: self._show_skeleton_info())
        refresh = QtWidgets.QPushButton("Refresh")
        refresh.setToolTip("Pick the rig of the selection, else the largest rig in the scene")
        refresh.clicked.connect(lambda: self.refresh_skeletons(from_selection=True))
        row.addWidget(self.skeleton_root, 1)
        row.addWidget(refresh)
        skeleton_box.addLayout(row)
        self.skeleton_info = QtWidgets.QLabel("No skeleton")
        self.skeleton_info.setWordWrap(True)
        skeleton_box.addWidget(self.skeleton_info)
        form.addWidget(skeleton)

        options = QtWidgets.QGroupBox("Options")
        options_box = QtWidgets.QFormLayout(options)
        # Code Modification - Bridge Export Tool Character Name: same field as Blender; empty uses the scene file name,
        # else the skeleton root name.
        self.character_name = QtWidgets.QLineEdit()
        self.character_name.setToolTip(TOOLTIPS["character_name"])
        self.character_name.textChanged.connect(lambda _text: self._show_skeleton_info())
        options_box.addRow(LABELS["character_name"], self.character_name)
        options_box.labelForField(self.character_name).setToolTip(TOOLTIPS["character_name"])
        # End of Code Modification - Bridge Export Tool Character Name
        self.max_influences = QtWidgets.QComboBox()
        self.max_influences.addItem("4", 4)
        self.max_influences.addItem("8", 8)
        self.max_influences.setToolTip(TOOLTIPS["max_influences"])
        options_box.addRow(LABELS["max_influences"], self.max_influences)
        self.face_plus_y = QtWidgets.QCheckBox(LABELS["face_plus_y"])
        self.face_plus_y.setChecked(True)
        self.face_plus_y.setToolTip("The engine expects characters facing +Y; Max characters usually face -Y. "
                                    "Turns the skeleton and the meshes together.\n"
                                    # Code Modification - Bridge Export Tool Character Scene Fix: same Face +Y note
                                    # as Blender, on how the export turn combines with a scene turned by the fix.
                                    + character_fix.TOOLTIPS["face_plus_y"])
                                    # End of Code Modification - Bridge Export Tool Character Scene Fix
        options_box.addRow(self.face_plus_y)
        self.rename_profile = QtWidgets.QComboBox()
        for key, label in tool.reader_max.RENAME_PROFILES:
            self.rename_profile.addItem(label, key)
        self.rename_profile.setToolTip(TOOLTIPS["rename_profile"])
        options_box.addRow(LABELS["rename_profile"], self.rename_profile)
        reference_row = QtWidgets.QHBoxLayout()
        self.reference_chr = QtWidgets.QLineEdit()
        self.reference_chr.setPlaceholderText("Optional, for .skin export")
        self.reference_chr.setToolTip(TOOLTIPS["reference_chr"])
        browse_reference = QtWidgets.QPushButton(LABELS["browse"])
        browse_reference.clicked.connect(self.on_browse_reference)
        reference_row.addWidget(self.reference_chr, 1)
        reference_row.addWidget(browse_reference)
        options_box.addRow(LABELS["reference_chr"], reference_row)
        form.addWidget(options)
        # Code Modification - Bridge Export Tool Character Scene Fix: optional scene repair before the export.
        form.addWidget(self._scene_fix_group())
        # End of Code Modification - Bridge Export Tool Character Scene Fix

        for kind, label in (("chr", LABELS["export_chr"]), ("skin", LABELS["export_skin"]),
                            ("character", LABELS["export_character"])):
            button = QtWidgets.QPushButton(label)
            button.clicked.connect(lambda _checked=False, kind=kind: self.on_export_character(kind))
            form.addWidget(button)
        self.character_debug_package = QtWidgets.QCheckBox(LABELS["write_debug_package"])
        form.addWidget(self.character_debug_package)

        form.addWidget(QtWidgets.QLabel(LABELS["character_report"]))
        # Resource Compiler and Sandbox errors and warnings are shown verbatim, with the bone report.
        self.character_report = QtWidgets.QPlainTextEdit()
        self.character_report.setReadOnly(True)
        self.character_report.setLineWrapMode(QtWidgets.QPlainTextEdit.WidgetWidth)
        self.character_report.setMinimumHeight(120)
        form.addWidget(self.character_report, 1)
        return page

    # Code Modification - Bridge Export Tool Character Scene Fix: the only Characters control that changes the scene, so
    # it runs on its own button and saves a backup copy first (scene_fix_max.fix_character_scene).
    def _scene_fix_group(self):
        labels, tips, defaults = character_fix.LABELS, character_fix.TOOLTIPS, character_fix.DEFAULTS
        group = QtWidgets.QGroupBox(labels["group"])
        box = QtWidgets.QFormLayout(group)
        intro = QtWidgets.QLabel(labels["intro"])
        intro.setWordWrap(True)
        box.addRow(intro)
        self.fix_rotate = QtWidgets.QCheckBox(labels["rotate"])
        self.fix_rotate.setChecked(defaults["rotate"])
        self.fix_rotate.setToolTip(tips["rotate"])
        box.addRow(self.fix_rotate)
        rotate_row = QtWidgets.QHBoxLayout()
        self.fix_axis = QtWidgets.QComboBox()
        for axis in character_fix.ROTATE_AXES:
            self.fix_axis.addItem(axis, axis)
        self.fix_axis.setCurrentIndex(self.fix_axis.findData(defaults["rotate_axis"]))
        self.fix_axis.setToolTip(tips["rotate_axis"])
        # Editable: the four quarter turns are offered, any other angle can be typed.
        self.fix_angle = QtWidgets.QComboBox()
        self.fix_angle.setEditable(True)
        for angle in character_fix.ROTATE_ANGLES:
            self.fix_angle.addItem(str(angle))
        self.fix_angle.setEditText("%g" % defaults["rotate_angle"])
        self.fix_angle.setValidator(QtGui.QDoubleValidator(-3600.0, 3600.0, 3, self.fix_angle))
        self.fix_angle.setToolTip(tips["rotate_angle"])
        rotate_row.addWidget(QtWidgets.QLabel(labels["rotate_axis"]))
        rotate_row.addWidget(self.fix_axis)
        rotate_row.addWidget(QtWidgets.QLabel(labels["rotate_angle"]))
        rotate_row.addWidget(self.fix_angle, 1)
        box.addRow(rotate_row)
        self.fix_rotate.toggled.connect(self.fix_axis.setEnabled)
        self.fix_rotate.toggled.connect(self.fix_angle.setEnabled)
        self.fix_axis.setEnabled(defaults["rotate"])
        self.fix_angle.setEnabled(defaults["rotate"])
        self.fix_add_root = QtWidgets.QCheckBox(labels["add_root"])
        self.fix_add_root.setChecked(defaults["add_root"])
        self.fix_add_root.setToolTip(tips["add_root"])
        box.addRow(self.fix_add_root)
        self.fix_move_root = QtWidgets.QCheckBox(labels["move_root_to_origin"])
        self.fix_move_root.setChecked(defaults["move_root_to_origin"])
        self.fix_move_root.setToolTip(tips["move_root_to_origin"])
        box.addRow(self.fix_move_root)
        self.fix_bake = QtWidgets.QCheckBox(labels["bake_bind_pose"])
        self.fix_bake.setChecked(defaults["bake_bind_pose"])
        self.fix_bake.setToolTip(tips["bake_bind_pose"])
        box.addRow(self.fix_bake)
        run = QtWidgets.QPushButton(labels["run"])
        run.setToolTip(tips["run"])
        run.clicked.connect(lambda _checked=False: self.on_fix_character_scene())
        box.addRow(run)
        return group

    def scene_fix_options(self):
        try:
            angle = float(self.fix_angle.currentText().replace(",", "."))
        except ValueError:
            angle = character_fix.DEFAULTS["rotate_angle"]
        return {"rotate": self.fix_rotate.isChecked(), "rotate_axis": self.fix_axis.currentData(),
                "rotate_angle": angle, "add_root": self.fix_add_root.isChecked(),
                "move_root_to_origin": self.fix_move_root.isChecked(), "bake_bind_pose": self.fix_bake.isChecked()}

    def on_fix_character_scene(self, show_dialog=True):
        from . import scene_fix_max
        lines = []
        tool._listeners.append(lines.append)
        result = None
        try:
            # Code Modification - Bridge Export Tool Live Link: the fix edits the scene; Live Link must not send it.
            with tool.tool_operation():
                result = scene_fix_max.fix_character_scene(self._current_root(), list(rt.selection),
                                                           self.scene_fix_options(), self.rename_profile.currentData(),
                                                           log=tool.log)
            # End of Code Modification - Bridge Export Tool Live Link
        except Exception as error:
            tool.log("Character Scene Fix: %s" % error)
        finally:
            tool._listeners.remove(lines.append)
        if result is not None:
            # The export's Face +Y follows the facing found after the fix, so the two never turn the character twice.
            if result["face_plus_y"] is not None:
                previous = self.face_plus_y.isChecked()
                self.face_plus_y.setChecked(result["face_plus_y"])
                result["changes"].append("The character faces %s: export option Face +Y %s%s." % (
                    result["facing"], "on" if result["face_plus_y"] else "off",
                    "" if previous == result["face_plus_y"] else " (was %s)" % ("on" if previous else "off")))
                result["summary"] = character_fix.format_summary(result["changes"], result["backup"], result["warnings"])
                lines.append(result["changes"][-1])
            self.refresh_skeletons()
            index = self.skeleton_root.findData(int(rt.getHandleByAnim(result["root"])))
            if index >= 0:
                self.skeleton_root.setCurrentIndex(index)
        self.character_report.setPlainText("\n".join(lines))
        if show_dialog:
            box = QtWidgets.QMessageBox.information if result is not None else QtWidgets.QMessageBox.warning
            box(self, character_fix.LABELS["summary_title"], result["summary"] if result is not None else "\n".join(lines))
        return result
    # End of Code Modification - Bridge Export Tool Character Scene Fix

    def _current_root(self):
        handle = self.skeleton_root.currentData()
        # Combo items keep the anim handle (rt.getHandleByAnim), which survives renames.
        return rt.getAnimByHandle(handle) if handle else None

    def refresh_skeletons(self, from_selection=False):
        previous = self.skeleton_root.currentData()
        try:
            roots = tool.reader_max.skeleton_roots()
            chosen = tool.reader_max.root_of(list(rt.selection)) if from_selection or previous is None else None
        except Exception as error:
            self.skeleton_info.setText(str(error))
            return
        self._skeleton_counts = {}
        self.skeleton_root.blockSignals(True)
        self.skeleton_root.clear()
        for node, count in roots:
            handle = int(rt.getHandleByAnim(node))
            self._skeleton_counts[handle] = count
            self.skeleton_root.addItem(str(node.name), handle)
        wanted = int(rt.getHandleByAnim(chosen)) if chosen is not None else previous
        index = self.skeleton_root.findData(wanted) if wanted is not None else -1
        self.skeleton_root.setCurrentIndex(index if index >= 0 else 0)
        self.skeleton_root.blockSignals(False)
        self._show_skeleton_info()

    def _show_skeleton_info(self):
        root = self._current_root()
        if root is None:
            self.skeleton_info.setText("No skeleton in the scene (a Biped or a bone hierarchy).")
            return
        try:
            meshes = tool.reader_max.skinned_nodes(root)
        except Exception as error:
            meshes = []
            tool.log(str(error))
        count = getattr(self, "_skeleton_counts", {}).get(self.skeleton_root.currentData(), 0)
        self.skeleton_info.setText("%d bones, %d skinned mesh%s. Character: %s" % (
            count, len(meshes), "" if len(meshes) == 1 else "es", tool.character_name(root, self.character_name.text())))

    def on_browse_reference(self):
        target = targets.resolve()
        path, _filter = QtWidgets.QFileDialog.getOpenFileName(self, "Reference character", target["assets"] or "",
                                                              "Character (*.chr)")
        if not path:
            return
        assets = target["assets"]
        # Game paths are relative to the project assets; a file outside them is kept as chosen.
        if assets and os.path.normcase(os.path.abspath(path)).startswith(os.path.normcase(os.path.abspath(assets)) + os.sep):
            path = os.path.relpath(path, assets)
        self.reference_chr.setText(path.replace("\\", "/"))

    def character_options(self):
        options = self.options()
        options.update({"write_debug_package": self.character_debug_package.isChecked(),
                        "max_influences": self.max_influences.currentData(),
                        "face_plus_y": self.face_plus_y.isChecked(),
                        "rename_profile": self.rename_profile.currentData(),
                        "reference_chr": self.reference_chr.text().strip(),
                        # Code Modification - Bridge Export Tool Character Name: empty lets the tool pick the name.
                        "character_name": self.character_name.text().strip()})
                        # End of Code Modification - Bridge Export Tool Character Name
        return options

    def on_export_character(self, kind):
        lines = []
        tool._listeners.append(lines.append)
        reply = None
        try:
            reply = tool.export_character(self._current_root(), list(rt.selection), kind, self.character_options())
        except Exception as error:
            tool.log(str(error))
        finally:
            tool._listeners.remove(lines.append)
        self.character_report.setPlainText("\n".join(lines + format_character_reply(reply)))

    @staticmethod
    def _todo_tab(title):
        page = QtWidgets.QWidget()
        form = QtWidgets.QVBoxLayout(page)
        form.addWidget(QtWidgets.QLabel(title + ": not implemented yet."))
        form.addStretch(1)
        return page

    def _settings_tab(self):
        page = QtWidgets.QWidget()
        form = QtWidgets.QVBoxLayout(page)
        form.addWidget(self._engine_group())
        group = QtWidgets.QGroupBox(group_title("Find & link textures", qt=True))
        box = QtWidgets.QVBoxLayout(group)
        folder_row = QtWidgets.QHBoxLayout()
        self.search_folder = QtWidgets.QLineEdit()
        self.search_folder.setToolTip(TOOLTIPS["texture_folder"])
        browse = QtWidgets.QPushButton("...")
        browse.clicked.connect(self.on_browse)
        folder_row.addWidget(self.search_folder, 1)
        folder_row.addWidget(browse)
        box.addLayout(folder_row)
        find = QtWidgets.QPushButton(LABELS["find_textures"])
        find.setToolTip(TOOLTIPS["find_textures"])
        find.clicked.connect(self.on_find)
        box.addWidget(find)
        form.addWidget(group)

        options = QtWidgets.QGroupBox(group_title("Texture & material options", qt=True))
        opts = QtWidgets.QVBoxLayout(options)
        self.convert_textures = QtWidgets.QCheckBox(LABELS["convert_textures"])
        self.convert_textures.setChecked(True)
        self.move_sources = QtWidgets.QCheckBox(LABELS["move_sources"])
        self.move_sources.setChecked(True)
        self.replace_paths = QtWidgets.QCheckBox(LABELS["always_replace_texture_paths"])
        self.replace_material = QtWidgets.QCheckBox(LABELS["always_replace_material"])
        self.update_on_save = QtWidgets.QCheckBox(LABELS["update_on_save"])
        self.update_on_save.setToolTip(TOOLTIPS["update_on_save"])
        self.debug_package = QtWidgets.QCheckBox(LABELS["write_debug_package"])
        for widget in (self.convert_textures, self.move_sources, self.replace_paths, self.replace_material,
                       self.update_on_save, self.debug_package):
            opts.addWidget(widget)
        form.addWidget(options)

        # Same group and wording as the Blender Settings tab; stored per user and shared with Blender.
        stored = organize.load_settings()
        level = QtWidgets.QGroupBox("Level organization")
        level_box = QtWidgets.QVBoxLayout(level)
        self.organize_layers = QtWidgets.QCheckBox(LABELS["organize_layers"])
        self.organize_layers.setToolTip(TOOLTIPS["organize_layers"])
        self.organize_layers.setChecked(bool(stored["organize_layers"]))
        self.batch_layer_override = QtWidgets.QLineEdit(stored["batch_layer_override"])
        self.batch_layer_override.setPlaceholderText("Batch layer name (empty: <source folder>_DD-MM-YYYY_HH-MM)")
        self.batch_layer_override.setEnabled(self.organize_layers.isChecked())
        self.organize_layers.toggled.connect(self.batch_layer_override.setEnabled)
        self.organize_layers.toggled.connect(lambda _checked: self.save_level_organization())
        self.batch_layer_override.editingFinished.connect(self.save_level_organization)
        level_box.addWidget(self.organize_layers)
        level_box.addWidget(self.batch_layer_override)
        form.addWidget(level)

        # Collision: same group and wording as Blender; the Sandbox plugin builds one collision per object and child.
        collision = QtWidgets.QGroupBox("Collision")
        collision_box = QtWidgets.QFormLayout(collision)
        self.collision_mode = QtWidgets.QComboBox()
        for key, label, description in organize.COLLISION_MODES:
            self.collision_mode.addItem(label, key)
            self.collision_mode.setItemData(self.collision_mode.count() - 1, description, QtCore.Qt.ToolTipRole)
        index = self.collision_mode.findData(stored["collision_mode"])
        self.collision_mode.setCurrentIndex(max(0, index))
        self.collision_quality = QtWidgets.QComboBox()
        for key, label, description in organize.COLLISION_QUALITIES:
            self.collision_quality.addItem(label, key)
            self.collision_quality.setItemData(self.collision_quality.count() - 1, description, QtCore.Qt.ToolTipRole)
        self.collision_quality.setCurrentIndex(max(0, self.collision_quality.findData(stored.get("collision_quality", "medium"))))
        self.collision_quality.setToolTip(TOOLTIPS["collision_quality"])
        self.include_children = QtWidgets.QCheckBox(LABELS["include_children"])
        self.include_children.setToolTip(TOOLTIPS["include_children"])
        self.include_children.setChecked(bool(stored["include_children"]))
        collision_box.addRow(self.collision_mode)
        collision_box.addRow(LABELS["collision_quality"], self.collision_quality)
        # Hand-set fields, same list and wording as Blender (bridge_export_core.organize.COLLISION_FIELDS).
        self._collision_layout = collision_box
        self.collision_fields = {}
        for key, label, kind, low, high, tooltip, _modes, _sent in organize.COLLISION_FIELDS:
            if kind == "bool":
                widget = QtWidgets.QCheckBox()
                widget.toggled.connect(lambda checked, key=key: self._edit_collision_field(key, bool(checked)))
            elif kind == "int":
                widget = QtWidgets.QSpinBox()
                widget.setRange(int(low), int(high))
                widget.valueChanged.connect(lambda value, key=key: self._edit_collision_field(key, int(value)))
            else:
                widget = QtWidgets.QDoubleSpinBox()
                widget.setRange(low, high)
                widget.setDecimals(2)
                widget.setSingleStep(0.01 if high <= 1.0 else 0.1)
                widget.valueChanged.connect(lambda value, key=key: self._edit_collision_field(key, float(value)))
            widget.setToolTip(tooltip)
            collision_box.addRow(label, widget)
            collision_box.labelForField(widget).setToolTip(tooltip)
            self.collision_fields[key] = widget
        collision_box.addRow(self.include_children)
        self._loading_collision = False
        self._show_collision_values()
        self.collision_mode.currentIndexChanged.connect(lambda _index: self.save_collision(mode_chosen=True))
        self.collision_quality.currentIndexChanged.connect(lambda _index: self._choose_collision_quality())
        self.include_children.toggled.connect(lambda _checked: self.save_collision())
        self._update_collision_enabled()
        form.addWidget(collision)
        form.addStretch(1)
        return page

    def _update_collision_enabled(self):
        # Incompatible fields are hidden, not greyed out: only the chosen mode's fields are shown.
        mode = self.collision_mode.currentData()
        voxel_mode = mode in ("voxel", "boxes", "convex")
        for widget in (self.collision_quality, self._collision_layout.labelForField(self.collision_quality)):
            widget.setVisible(voxel_mode)
        for key, _label, _kind, _low, _high, _tooltip, modes, _sent in organize.COLLISION_FIELDS:
            widget = self.collision_fields[key]
            for item in (widget, self._collision_layout.labelForField(widget)):
                item.setVisible(mode in modes)

    def _show_collision_values(self):
        """Shows the effective values (the preset's, or the stored ones under Custom) without saving them back."""
        self._loading_collision = True
        try:
            values = organize.collision_values()
            for key, widget in self.collision_fields.items():
                if isinstance(widget, QtWidgets.QCheckBox):
                    widget.setChecked(bool(values[key]))
                else:
                    widget.setValue(values[key])
            quality = organize.load_settings().get("collision_quality", "medium")
            self.collision_quality.setCurrentIndex(max(0, self.collision_quality.findData(quality)))
        finally:
            self._loading_collision = False

    def _choose_collision_quality(self):
        if self._loading_collision:
            return
        organize.set_collision_quality(self.collision_quality.currentData())
        self._show_collision_values()

    def _edit_collision_field(self, key, value):
        if self._loading_collision:
            return
        organize.set_collision_field(key, value)
        self._show_collision_values()

    def save_collision(self, mode_chosen=False):
        self._update_collision_enabled()
        settings = organize.load_settings()
        settings["include_children"] = self.include_children.isChecked()
        if mode_chosen:
            settings.update({"collision_mode": self.collision_mode.currentData(), "collision_mode_chosen": True})
        organize.save_settings(settings)

    def save_level_organization(self):
        settings = organize.load_settings()
        settings.update({"organize_layers": self.organize_layers.isChecked(),
                         "batch_layer_override": self.batch_layer_override.text()})
        organize.save_settings(settings)

    def options(self):
        return {
            "send_to_scene": self.send_to_scene.isChecked(),
            "distance": self.distance.value(),
            "existing": "replace" if self.existing.currentIndex() == 0 else "place_new",
            "convert_textures": self.convert_textures.isChecked(),
            "move_sources": self.move_sources.isChecked(),
            "always_replace_texture_paths": self.replace_paths.isChecked(),
            "always_replace_material": self.replace_material.isChecked(),
            "live_link": self.live_link.isChecked(),
            "update_on_save": self.update_on_save.isChecked(),
            "write_debug_package": self.debug_package.isChecked(),
        }

    # Engine and project: same fields and wording as the Blender Settings tab, stored per user and shared with it.
    # Empty Engine root means Auto; the detected values are shown under the fields.
    # Code Modification - Bridge Export Tool Project List: the Project field lists Auto, the projects used before (with
    # the engine root and destination remembered for each) and the projects the engine already knows
    # (bridge_export_core.projects); Add... and Remove edit the remembered list.
    def _engine_group(self):
        stored = organize.load_settings()
        group = QtWidgets.QGroupBox("Engine and project")
        grid = QtWidgets.QGridLayout(group)
        self.project_file = QtWidgets.QComboBox()
        self.project_file.setEditable(True)
        # Long project paths must not widen the window; the full path is each item's tooltip.
        self.project_file.setSizeAdjustPolicy(QtWidgets.QComboBox.AdjustToMinimumContentsLengthWithIcon)
        self.project_file.setMinimumContentsLength(14)
        self.project_file.setToolTip(TOOLTIPS["project_file"])
        self._loading_projects = False
        self._fill_projects(stored)
        add_project = QtWidgets.QPushButton(LABELS["project_add"])
        add_project.setToolTip(TOOLTIPS["project_add"])
        add_project.clicked.connect(self.on_add_project)
        remove_project = QtWidgets.QPushButton(LABELS["project_remove"])
        remove_project.setToolTip(TOOLTIPS["project_remove"])
        remove_project.clicked.connect(self.on_remove_project)
        self.engine_root = QtWidgets.QComboBox()
        self.engine_root.setEditable(True)
        self.engine_root.addItem("", "")
        for engine in targets.installed_engines():
            self.engine_root.addItem(engine["root"], engine["root"])
        self.engine_root.lineEdit().setPlaceholderText("Auto (the engine the project requires)")
        self.engine_root.setEditText(stored.get("engine_root", ""))
        self.engine_root.setToolTip(TOOLTIPS["engine_root"])
        browse_engine = QtWidgets.QPushButton(LABELS["browse"])
        browse_engine.clicked.connect(self.on_browse_engine)
        self.destination_folder = QtWidgets.QLineEdit(stored.get("destination_folder", targets.DEFAULT_DESTINATION))
        self.destination_folder.setToolTip(TOOLTIPS["destination_folder"])
        browse_destination = QtWidgets.QPushButton(LABELS["browse"])
        browse_destination.clicked.connect(self.on_browse_destination)
        self.target_status = QtWidgets.QLabel()
        self.target_status.setWordWrap(True)
        self.target_status.setTextInteractionFlags(QtCore.Qt.TextSelectableByMouse)
        rows = ((LABELS["project_file"], self.project_file, (add_project, remove_project)),
                (LABELS["engine_root"], self.engine_root, (browse_engine,)),
                (LABELS["destination_folder"], self.destination_folder, (browse_destination,)))
        for row, (label, field, buttons) in enumerate(rows):
            grid.addWidget(QtWidgets.QLabel(label), row, 0)
            grid.addWidget(field, row, 1)
            for column, button in enumerate(buttons):
                grid.addWidget(button, row, 2 + column)
        grid.setColumnStretch(1, 1)
        grid.addWidget(self.target_status, len(rows), 0, 1, 4)
        self.project_file.editTextChanged.connect(lambda _text: self.save_target())
        self.engine_root.editTextChanged.connect(lambda _text: self.save_target())
        self.destination_folder.editingFinished.connect(self.save_target)
        return group

    def _fill_projects(self, settings=None):
        """Auto, then the remembered projects (missing files greyed, so they can be removed), then the engine's."""
        settings = settings or organize.load_settings()
        self._loading_projects = True
        try:
            combo = self.project_file
            combo.clear()
            combo.addItem(LABELS["project_auto"], "")
            combo.setItemData(0, TOOLTIPS["project_file"], QtCore.Qt.ToolTipRole)
            for row in projects.choices(settings):
                combo.addItem(row["label"], row["file"])
                index = combo.count() - 1
                combo.setItemData(index, row["tooltip"], QtCore.Qt.ToolTipRole)
                if not row["exists"]:
                    combo.setItemData(index, QtGui.QBrush(QtGui.QColor(128, 128, 128)), QtCore.Qt.ForegroundRole)
            current = settings.get("project_file", "")
            index = next((i for i in range(combo.count())
                          if projects.normalize(combo.itemData(i) or "") == projects.normalize(current)), -1)
            if index >= 0:
                combo.setCurrentIndex(index)
            else:
                combo.setEditText(current)
        finally:
            self._loading_projects = False

    def _project_path(self):
        """The chosen .cryproject: the data of the picked item, else the path typed in the field ("" = Auto)."""
        combo = self.project_file
        text = combo.currentText().strip()
        index = combo.currentIndex()
        if index >= 0 and text == combo.itemText(index):
            return combo.itemData(index) or ""
        return "" if text == LABELS["project_auto"] else text

    def _show_target_fields(self, settings):
        for widget, text in ((self.engine_root, settings.get("engine_root", "")),
                             (self.destination_folder, settings.get("destination_folder", ""))):
            widget.blockSignals(True)
            if isinstance(widget, QtWidgets.QComboBox):
                widget.setEditText(text)
            else:
                widget.setText(text)
            widget.blockSignals(False)

    def save_target(self):
        if self._loading_projects:
            return
        settings = organize.load_settings()
        path = self._project_path()
        if projects.normalize(path) != projects.normalize(settings.get("project_file", "")):
            # Another project: its remembered engine root and destination come back with it.
            known = projects.find(settings, path) is not None or path.lower().endswith(".cryproject")
            projects.select(settings, path, targets.DEFAULT_DESTINATION)
            self._show_target_fields(settings)
            organize.save_settings(settings)
            if known and path and os.path.isfile(path):
                # Deferred: the list is rebuilt outside the combo's own signal.
                QtCore.QTimer.singleShot(0, self._fill_projects)
        else:
            settings.update({"engine_root": self.engine_root.currentText().strip(),
                             "destination_folder": self.destination_folder.text().strip() or targets.DEFAULT_DESTINATION})
            organize.save_settings(settings)
        self.refresh_target()

    def on_add_project(self):
        path, _filter = QtWidgets.QFileDialog.getOpenFileName(self, "CRYENGINE project", self._project_path(),
                                                              "CRYENGINE project (*.cryproject)")
        if path:
            self.add_project(path)

    def add_project(self, path):
        settings = projects.select(organize.load_settings(), os.path.normpath(path), targets.DEFAULT_DESTINATION)
        organize.save_settings(settings)
        self._fill_projects(settings)
        self._show_target_fields(settings)
        self.refresh_target()

    def on_remove_project(self):
        settings = projects.remove(organize.load_settings(), self._project_path())
        organize.save_settings(settings)
        self._fill_projects(settings)
        self.refresh_target()
    # End of Code Modification - Bridge Export Tool Project List

    def refresh_target(self):
        target = targets.resolve()
        lines = ["Project: %s (%s)" % (target["project"] or "none", target["project_source"]),
                 "Engine: %s (%s)" % (target["engine_root"] or "none", target["engine_source"]),
                 "Models go to: %s" % (target["destination_path"] or "unknown")]
        self.target_status.setText("\n".join(lines))
        self.destination_label.setText("Destination: %s" % (target["destination_path"] or target["destination"]))
        base = (target["destination_path"] or target["destination"] or "").rstrip("/\\")
        # Same separator as the destination itself (absolute paths use "\\", the relative setting "/").
        self.character_destination_label.setText("Destination: %s%s<character>" % (base, "\\" if "\\" in base else "/"))
        self.connection_label.setText(targets.describe(target))
        self.connection_label.setWordWrap(True)
        # Code Modification - Bridge Export Tool LODs: without an open Sandbox the LODs are built at its next start.
        self.lods_offline.setVisible(not target["server"])
        # End of Code Modification - Bridge Export Tool LODs
        return target

    def on_browse_engine(self):
        folder = QtWidgets.QFileDialog.getExistingDirectory(self, "CRYENGINE engine folder", self.engine_root.currentText())
        if folder:
            self.engine_root.setEditText(folder)

    def on_browse_destination(self):
        target = targets.resolve()
        start = target["destination_path"] or target["assets"]
        folder = QtWidgets.QFileDialog.getExistingDirectory(self, "Destination folder inside the project assets", start)
        if folder:
            self.destination_folder.setText(folder)
            self.save_target()

    def on_connect(self):
        target = self.refresh_target()
        tool.log(targets.describe(target))

    def on_export(self, everything):
        nodes = list(rt.geometry) if everything else list(rt.selection)
        try:
            reply = tool.export_nodes(nodes, self.options())
        except Exception as error:
            tool.log(str(error))
            return
        # Code Modification - Bridge Export Tool LODs: follow the LOD jobs the send queued, for the switch distances.
        entries = [(result.get("name", ""), result["lods"]) for result in reply.get("results", []) if result.get("lods")]
        if entries:
            self.lods_status.setText("\n".join("%s: %s" % (name, lods.reply_summary(entry)) for name, entry in entries))
            self._track_lod_jobs(entries)
        # End of Code Modification - Bridge Export Tool LODs

    def on_browse(self):
        folder = QtWidgets.QFileDialog.getExistingDirectory(self, "Texture folder", self.search_folder.text())
        if folder:
            self.search_folder.setText(folder)

    def on_find(self):
        try:
            tool.find_textures(list(rt.selection), self.search_folder.text())
        except Exception as error:
            tool.log(str(error))


def format_character_reply(reply):
    """Result lines of a character export: each output's files, errors, warnings and bone report as the engine wrote
    them, then the DCC half of the bone report."""
    if not reply:
        return []
    lines = [""]
    for result in reply.get("results", []):
        lines.append("[%s] %s: %s" % (result.get("kind"), result.get("name"), "OK" if result.get("ok") else "FAILED"))
        for path in result.get("files", []):
            lines.append("  " + path)
        if result.get("error"):
            lines.append("  Error: %s" % result["error"])
        for warning in result.get("warnings", []):
            lines.append("  Warning: %s" % warning)
        if result.get("bone_report"):
            lines.append("  Bone report: " + json.dumps(result["bone_report"], indent=1))
    for error in reply.get("errors", []):
        lines.append("Error: %s" % error)
    summary = reply.get("dcc", reply)
    for name, skin in (summary.get("skin") or {}).items():
        lines.append("%s: %d bones used, %d unweighted, %d truncated, %d morph targets%s" % (
            name, len(skin["bones_used"]), skin["unweighted_vertices"], skin["truncated_vertices"], skin["shape_keys"],
            (", dropped: " + ", ".join(skin["dropped_groups"])) if skin["dropped_groups"] else ""))
    return lines


def show():
    if _window[0] is None:
        _window[0] = BridgeWindow(_main_window())
        _window[0].setAttribute(QtCore.Qt.WA_DeleteOnClose, False)
        _window[0].restore_placement()
    _window[0].show()
    _window[0].raise_()
    return _window[0]
