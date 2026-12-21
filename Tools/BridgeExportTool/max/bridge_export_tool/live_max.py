# Copyright 2026 Mazabodo. Custom addition to CRYENGINE 5.7.1, shared with the CRYENGINE community.
# Anyone interested is welcome to use and improve it.

"""Live Link and Update on scene save for 3ds Max, matching the Blender add-on.

Live Link: a NodeEventCallback (MAXScript) only records the anim handles of changed nodes and the time of the last
change; it does no work itself, so editing stays as fast as without the tool. A Qt timer looks at that list and, once
the user paused for ui_layout.LIVE_LINK_DELAY_SECONDS, sends again the sent assets those nodes belong to, through the
normal export path with "Already placed" = Replace; a drag keeps moving that pause, so it becomes one send. The
callback does not use mouse-up mode: in that mode edits made without a mouse release (typed values, scripts) were never
reported (tested in 3ds Max 2024). Nothing is sent while
the tool itself exports or fixes the scene (tool.tool_operation), and only while a Sandbox is open for the project.

Update on scene save: a #filePostSave callback sends again every asset sent in this session; the backup copy written
by Character Scene Fix (scene_fix_max.SAVING_BACKUP) is not a user save.

Both are installed only while their checkbox is on and the window is open, and removed when unchecked or closed.
"""

try:
    from PySide2 import QtCore  # 3ds Max 2022-2024
except ImportError:
    from PySide6 import QtCore  # 3ds Max 2025+
from pymxs import runtime as rt

import time

import bridge_export_tool as tool
from bridge_export_core import targets, ui_layout

CALLBACK_ID = "BridgeExportToolUpdateOnSave"
POLL_MILLISECONDS = 100

# Change events: mesh edits (geometry, topology, UVs) and material edits, the same changes the Blender add-on reacts to
# (geometry and shading updates). Moving an object does not change what is sent, so it does not re-send.
_INSTALL = r"""
global bridgeExportLiveHandles = #()
global bridgeExportLiveStamp = 0
global bridgeExportLiveCallback
global bridgeExportLiveOnEvent
fn bridgeExportLiveOnEvent ev nd = (
    for h in nd do appendIfUnique ::bridgeExportLiveHandles h
    ::bridgeExportLiveStamp = timeStamp()
)
if ::bridgeExportLiveCallback != undefined do (try (::bridgeExportLiveCallback.enabled = false) catch ())
::bridgeExportLiveCallback = NodeEventCallback geometryChanged:bridgeExportLiveOnEvent \
    topologyChanged:bridgeExportLiveOnEvent mappingChanged:bridgeExportLiveOnEvent \
    materialStructured:bridgeExportLiveOnEvent materialOtherEvent:bridgeExportLiveOnEvent
::bridgeExportLiveHandles = #()
ok
"""

# A NodeEventCallback lives until it is disabled and garbage collected.
_REMOVE = r"""
if ::bridgeExportLiveCallback != undefined do (try (::bridgeExportLiveCallback.enabled = false) catch ())
::bridgeExportLiveCallback = undefined
::bridgeExportLiveHandles = #()
gc light:true
ok
"""

_SAVE_SCRIPT = 'python.execute "import bridge_export_tool.live_max as live; live.on_file_saved()"'

_active = [None]  # the open window's LiveSync, reached by the #filePostSave script


def live_installed():
    """True while the Live Link NodeEventCallback exists (tests and diagnostics)."""
    return rt.execute("::bridgeExportLiveCallback != undefined") is True


def save_callback_installed():
    return bool(rt.execute('(callbacks.show #filePostSave id:#%s asArray:true).count > 0' % CALLBACK_ID))


# 3ds Max reports node changes when it is next idle, so the changes made by the tool's own export or scene fix arrive
# just after the operation ends; changes reported within this many seconds after it are dropped too (tested in 3ds Max
# 2024: they arrive within the first idle, well inside this window).
QUIET_AFTER_OPERATION_SECONDS = 0.5
_quiet_until = [0.0]


def discard_pending():
    """Drops queued changes (the tool's own operation made them) and the ones still to be reported for it."""
    _quiet_until[0] = time.perf_counter() + QUIET_AFTER_OPERATION_SECONDS
    if rt.execute("::bridgeExportLiveHandles != undefined") is True:
        rt.execute("::bridgeExportLiveHandles = #()")


tool._after_operation.append(discard_pending)


class LiveSync(object):
    """Owned by the Bridge Export Tool window. get_options returns the window's current export options."""

    def __init__(self, get_options, parent=None):
        self._get_options = get_options
        self.live = False
        self.update_on_save = False
        self.sends = 0  # sends done by Live Link and Update on scene save (tests)
        self._no_sandbox_logged = False
        self._timer = QtCore.QTimer(parent)
        self._timer.setInterval(POLL_MILLISECONDS)
        self._timer.timeout.connect(self.poll)

    def set_live(self, enabled):
        enabled = bool(enabled)
        if enabled == self.live:
            return
        if enabled:
            rt.execute(_INSTALL)
            self._no_sandbox_logged = False
            self._timer.start()
        else:
            self._timer.stop()
            rt.execute(_REMOVE)
        self.live = enabled

    def set_update_on_save(self, enabled):
        enabled = bool(enabled)
        rt.callbacks.removeScripts(rt.Name("filePostSave"), id=rt.Name(CALLBACK_ID))
        if enabled:
            rt.callbacks.addScript(rt.Name("filePostSave"), _SAVE_SCRIPT, id=rt.Name(CALLBACK_ID))
            _active[0] = self
        elif _active[0] is self:
            _active[0] = None
        self.update_on_save = enabled

    def shutdown(self):
        self.set_live(False)
        self.set_update_on_save(False)

    def _options(self):
        # Live updates refresh the placed instance; they never place a new one.
        return dict(self._get_options(), existing="replace")

    def poll(self):
        """Timer tick: sends the changed sent assets once the edits paused. Cheap when nothing changed."""
        if tool.is_busy():
            return
        handles = rt.bridgeExportLiveHandles
        if handles is None or not len(handles):
            return
        if time.perf_counter() < _quiet_until[0]:
            rt.execute("::bridgeExportLiveHandles = #()")
            return
        elapsed = int(rt.timeStamp()) - int(rt.bridgeExportLiveStamp)
        # timeStamp() counts milliseconds from midnight; a negative difference means the day changed.
        if 0 <= elapsed < int(ui_layout.LIVE_LINK_DELAY_SECONDS * 1000):
            return
        changed = [int(handle) for handle in handles]
        rt.execute("::bridgeExportLiveHandles = #()")
        nodes = tool.sent_tops_for(changed)
        if not nodes:
            return
        try:
            if not targets.resolve()["server"]:
                if not self._no_sandbox_logged:
                    tool.log("Live Link: no Sandbox open for the chosen project; edits are not sent.")
                    self._no_sandbox_logged = True
                return
            self._no_sandbox_logged = False
            self.sends += 1
            tool.export_nodes(nodes, self._options())
        except Exception as error:
            tool.log("Live Link: %s" % error)

    def send_on_save(self):
        nodes = tool.sent_top_nodes()
        if not nodes:
            return
        try:
            self.sends += 1
            tool.export_nodes(nodes, self._options())
        except Exception as error:
            tool.log("Update on scene save: %s" % error)


def on_file_saved():
    """#filePostSave: re-sends the sent assets, except for the Character Scene Fix backup and the tool's own work."""
    from . import scene_fix_max
    sync = _active[0]
    if sync is None or not sync.update_on_save or scene_fix_max.SAVING_BACKUP or tool.is_busy():
        return
    sync.send_on_save()
