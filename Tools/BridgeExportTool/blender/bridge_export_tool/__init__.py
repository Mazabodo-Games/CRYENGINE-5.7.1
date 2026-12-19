"""Bridge Export Tool for Blender: sends meshes and materials straight to the CRYENGINE Sandbox
(BridgeExportTool plugin) over a named pipe and shared memory. No FBX, no intermediate file."""

bl_info = {
    "name": "Bridge Export Tool",
    "author": "Mazabodo Games",
    "version": (0, 1, 0),
    "blender": (4, 0, 0),
    "location": "View3D > Sidebar (N) > Bridge Export",
    "description": "Direct export, live link and import between Blender and CRYENGINE 5.7.1",
    "category": "Import-Export",
}

import os
import sys

# Development layout: the shared core sits two folders up; an installed add-on carries its own copy.
_here = os.path.dirname(os.path.abspath(__file__))
for _candidate in (_here, os.path.normpath(os.path.join(_here, "..", ".."))):
    if os.path.isdir(os.path.join(_candidate, "bridge_export_core")) and _candidate not in sys.path:
        sys.path.insert(0, _candidate)

import time

import bpy
from bpy.props import BoolProperty, EnumProperty, FloatProperty, IntProperty, StringProperty

import bridge_export_core
from bridge_export_core import BridgeClient, write_debug_package
from bridge_export_core import delivery, targets
from bridge_export_core import lods
from bridge_export_core import offline
from bridge_export_core import organize
from bridge_export_core import character_fix
# Code Modification - Bridge Export Tool UI Parity: the sidebar follows the 3ds Max window (bridge_export_core.ui_layout):
# same tabs, group order, labels and tooltips; the project list is shared too.
from bridge_export_core import projects
from bridge_export_core.ui_layout import LABELS, TOOLTIPS, LIVE_LINK_DELAY_SECONDS
# End of Code Modification - Bridge Export Tool UI Parity

from . import reader
from . import scene_fix

_LOG_LINES = []


def log(message):
    stamp = time.strftime("%H:%M:%S")
    line = "[%s] %s" % (stamp, message)
    _LOG_LINES.append(line)
    del _LOG_LINES[:-200]
    print("Bridge Export Tool: " + message)


def last_log_line():
    return _LOG_LINES[-1] if _LOG_LINES else "Ready."


# Level organization options live in the per-user settings file shared with 3ds Max, so they survive sessions.
def _get_stored(key):
    return lambda self: organize.load_settings()[key]


def _set_stored(key):
    def setter(self, value):
        settings = organize.load_settings()
        settings[key] = value
        organize.save_settings(settings)
    return setter


class BridgeExportSettings(bpy.types.PropertyGroup):
    tab: EnumProperty(name="Tab", items=[
        ("PROPS", "Props", "Static props (.cgf)"),
        ("CHARACTERS", "Characters", "Characters (.chr / .skin / .cdf)"),
        ("ANIMATIONS", "Animations", "Animations (.caf)"),
        ("SETTINGS", "Settings", "Textures, materials and options"),
    ], default="PROPS")
    # Code Modification - Bridge Export Tool UI Parity: labels, ranges and tooltips of the 3ds Max window.
    send_to_scene: BoolProperty(name=LABELS["send_to_scene"], default=True)
    distance: FloatProperty(name=LABELS["distance"], default=2.0, min=0.1, max=100.0)
    existing_instance: EnumProperty(name=LABELS["existing"], items=[
        ("replace", LABELS["existing_replace"], "Update the instance already placed by this object"),
        ("place_new", LABELS["existing_place_new"], "Place another instance"),
    ], default="replace")
    live_link: BoolProperty(name=LABELS["live_link"], default=False, description=TOOLTIPS["live_link"])
    # End of Code Modification - Bridge Export Tool UI Parity
    # Engine and project: same fields and wording as the 3ds Max Settings tab, stored per user and shared with it.
    # Empty Project / Engine root mean Auto; the detected values are shown under the fields.
    project_file: StringProperty(name="Project (.cryproject)", subtype="FILE_PATH",
                                 get=_get_stored("project_file"), set=_set_stored("project_file"),
                                 search=lambda self, context, text: [p["file"] for p in targets.known_projects()
                                                                     if text.lower() in p["file"].lower()],
                                 description="The .cryproject that receives the exports. Empty: the project of the "
                                             "open Sandbox; with no Sandbox open, pick a .cryproject here")
    engine_root: StringProperty(name="Engine root", subtype="DIR_PATH",
                                get=_get_stored("engine_root"), set=_set_stored("engine_root"),
                                search=lambda self, context, text: [e["root"] for e in targets.installed_engines()
                                                                    if text.lower() in e["root"].lower()],
                                description="Engine folder whose Sandbox and Resource Compiler build the exports. "
                                            "Empty: the engine the project requires (CRYENGINE Launcher registry)")
    destination_folder: StringProperty(name="Destination folder", get=_get_stored("destination_folder"),
                                       set=_set_stored("destination_folder"),
                                       description="Folder inside the project assets for the exported models, created "
                                                   "if missing. Relative (Objects/_temp) or an absolute folder inside the assets")
    # Code Modification - Bridge Export Tool UI Parity: labels and tooltips of the 3ds Max window.
    convert_textures: BoolProperty(name=LABELS["convert_textures"], default=True)
    move_sources: BoolProperty(name=LABELS["move_sources"], default=True)
    always_replace_texture_paths: BoolProperty(name=LABELS["always_replace_texture_paths"], default=False)
    always_replace_material: BoolProperty(name=LABELS["always_replace_material"], default=False)
    update_on_save: BoolProperty(name=LABELS["update_on_save"], default=False, description=TOOLTIPS["update_on_save"])
    organize_layers: BoolProperty(name=LABELS["organize_layers"], get=_get_stored("organize_layers"),
                                  set=_set_stored("organize_layers"), description=TOOLTIPS["organize_layers"])
    batch_layer_override: StringProperty(name=LABELS["batch_layer_override"], get=_get_stored("batch_layer_override"),
                                         set=_set_stored("batch_layer_override"),
                                         description=TOOLTIPS["batch_layer_override"])
    texture_search_folder: StringProperty(name=LABELS["texture_folder"], subtype="DIR_PATH", default="",
                                          description=TOOLTIPS["texture_folder"])
    # UI only: open state of the collapsible groups (the 3ds Max window shows them all open).
    group_skeleton: BoolProperty(name="Skeleton", default=True)
    group_options: BoolProperty(name="Options", default=True)
    group_engine: BoolProperty(name="Engine and project", default=True)
    group_textures: BoolProperty(name="Find & link textures", default=True)
    group_texture_options: BoolProperty(name="Texture & material options", default=True)
    group_level: BoolProperty(name="Level organization", default=True)
    group_collision: BoolProperty(name="Collision", default=True)
    # End of Code Modification - Bridge Export Tool UI Parity
    collision_mode: EnumProperty(name="Collision", items=[(key, label, description) for key, label, description in organize.COLLISION_MODES],
                                 get=lambda self: [m[0] for m in organize.COLLISION_MODES].index(organize.load_settings()["collision_mode"])
                                 if organize.load_settings()["collision_mode"] in [m[0] for m in organize.COLLISION_MODES] else 3,
                                 set=lambda self, value: organize.set_collision_mode(organize.COLLISION_MODES[value][0]))
    collision_quality: EnumProperty(name=LABELS["collision_quality"], description=TOOLTIPS["collision_quality"], items=[(key, label, description) for key, label, description in organize.COLLISION_QUALITIES],
                                    get=lambda self: [q[0] for q in organize.COLLISION_QUALITIES].index(organize.load_settings().get("collision_quality", "medium"))
                                    if organize.load_settings().get("collision_quality", "medium") in [q[0] for q in organize.COLLISION_QUALITIES] else 1,
                                    set=lambda self, value: organize.set_collision_quality(organize.COLLISION_QUALITIES[value][0]))
    include_children: BoolProperty(name=LABELS["include_children"], get=_get_stored("include_children"),
                                   set=_set_stored("include_children"), description=TOOLTIPS["include_children"])
    write_debug_package: BoolProperty(name=LABELS["write_debug_package"], default=False)
    connection: StringProperty(name="Connection", default="")
    # Characters tab. The target folder is the shared Destination folder: the Resource Compiler writes
    # <destination>/<character name>/ for a character.
    character_skeleton: bpy.props.PointerProperty(name="Skeleton", type=bpy.types.Object,
                                                  poll=lambda self, obj: obj.type == "ARMATURE",
                                                  description="Armature of the character. Empty: the selected or "
                                                              "active armature (or the armature of the selected mesh)")
    character_name: StringProperty(name=LABELS["character_name"], default="", description=TOOLTIPS["character_name"])
    character_max_influences: EnumProperty(name=LABELS["max_influences"], description=TOOLTIPS["max_influences"], items=[
        ("4", "4", "Up to 4 bones per vertex"),
        ("8", "8", "Up to 8 bones per vertex (dense facial rigs)"),
    ], default="4")
    character_face_plus_y: BoolProperty(name=LABELS["face_plus_y"], default=True,
                                        description="Blender characters face -Y and the engine expects +Y forward; "
                                                    "bones and meshes are turned together. "
                                                    + character_fix.TOOLTIPS["face_plus_y"].replace("\n", " "))
    character_rename_profile: EnumProperty(name=LABELS["rename_profile"], description=TOOLTIPS["rename_profile"],
                                           items=reader.RENAME_PROFILES, default="NONE")
    character_reference_chr: StringProperty(name=LABELS["reference_chr"], default="",
                                            description=TOOLTIPS["reference_chr"] +
                                            " (Objects/Characters/Hero/Hero.chr)")
    # Character Scene Fix: labels, tooltips and defaults come from the shared core so 3ds Max shows the same group.
    character_fix_expanded: BoolProperty(name=character_fix.LABELS["group"], default=False,
                                         description=character_fix.LABELS["intro"])
    character_fix_rotate: BoolProperty(name=character_fix.LABELS["rotate"], default=character_fix.DEFAULTS["rotate"],
                                       description=character_fix.TOOLTIPS["rotate"])
    character_fix_rotate_axis: EnumProperty(name=character_fix.LABELS["rotate_axis"],
                                            items=[(axis, axis, character_fix.TOOLTIPS["rotate_axis"])
                                                   for axis in character_fix.ROTATE_AXES],
                                            default=character_fix.DEFAULTS["rotate_axis"])
    character_fix_rotate_angle: FloatProperty(name=character_fix.LABELS["rotate_angle"],
                                              default=character_fix.DEFAULTS["rotate_angle"], soft_min=-360.0,
                                              soft_max=360.0, description=character_fix.TOOLTIPS["rotate_angle"])
    character_fix_add_root: BoolProperty(name=character_fix.LABELS["add_root"],
                                         default=character_fix.DEFAULTS["add_root"],
                                         description=character_fix.TOOLTIPS["add_root"])
    character_fix_move_root: BoolProperty(name=character_fix.LABELS["move_root_to_origin"],
                                          default=character_fix.DEFAULTS["move_root_to_origin"],
                                          description=character_fix.TOOLTIPS["move_root_to_origin"])
    character_fix_bake_bind_pose: BoolProperty(name=character_fix.LABELS["bake_bind_pose"],
                                               default=character_fix.DEFAULTS["bake_bind_pose"],
                                               description=character_fix.TOOLTIPS["bake_bind_pose"])


def _collision_property(field):
    """One hand-set collision field: shows the effective value; editing it switches Quality to Custom."""
    key, label, kind, low, high, tooltip, _modes, _sent = field
    get = lambda self: organize.collision_values()[key]
    set_ = lambda self, value: organize.set_collision_field(key, value)
    if kind == "bool":
        return BoolProperty(name=label, description=tooltip, get=get, set=set_)
    if kind == "int":
        return bpy.props.IntProperty(name=label, description=tooltip, min=int(low), max=int(high), get=get, set=set_)
    return FloatProperty(name=label, description=tooltip, min=low, max=high, precision=2, get=get, set=set_)


for _field in organize.COLLISION_FIELDS:
    BridgeExportSettings.__annotations__[_field[0]] = _collision_property(_field)


# ---------------------------------------------------------------------------------------------
# LODs: every label, range, tooltip and preset comes from bridge_export_core.lods, so the Blender and 3ds Max groups
# match. The values live in the shared per-user settings file (organize), like Collision.

def _lod_rows(stored=None):
    """Effective rows, normalized (clamped, missing keys filled) exactly as they would be sent."""
    stored = stored or organize.load_settings()
    return lods.to_options(dict(stored, lods_enabled=True))["lods"]["levels"]


def _store_custom_rows(levels):
    # Editing any value switches the preset to Custom and keeps the edited rows, like the collision Quality.
    settings = organize.load_settings()
    settings["lods_levels"] = levels
    settings["lods_preset"] = "custom"
    organize.save_settings(settings)


def _set_lods_preset(self, value):
    settings = organize.load_settings()
    key = lods.PRESET_ORDER[value]
    if key == "custom" and settings.get("lods_preset") != "custom":
        # Custom starts from the rows on screen instead of jumping to unrelated values.
        settings["lods_levels"] = lods.levels_for(settings)
    settings["lods_preset"] = key
    organize.save_settings(settings)


def _get_lods_preset(self):
    preset = organize.load_settings().get("lods_preset", "prop")
    return lods.PRESET_ORDER.index(preset) if preset in lods.PRESET_ORDER else 0


_METHOD_ITEMS = {}  # Blender needs the dynamic enum item strings kept alive while the dropdown is open


def _method_items(lod):
    def items(self, context):
        last = lod >= organize.load_settings().get("lods_count", 3)
        key = (lod, last)
        if key not in _METHOD_ITEMS:
            # Blender cannot grey out a single enum item: card methods stay listed on earlier rows with the reason,
            # and the setter refuses them.
            reasons = {} if last else lods.validate([{"method": "reduce"}, {"method": "reduce"}])[0]["disabled_methods"]
            _METHOD_ITEMS[key] = [(method, label + (" (last LOD only)" if method in reasons else ""),
                                   reasons.get(method, tooltip), "ERROR" if method in reasons else "NONE", number)
                                  for number, (method, label, tooltip) in enumerate(lods.METHODS)]
        return _METHOD_ITEMS[key]
    return items


def _method_property(lod):
    def get(self):
        rows = _lod_rows()
        method = rows[lod - 1]["method"] if lod <= len(rows) else "reduce"
        return lods.METHOD_KEYS.index(method) if method in lods.METHOD_KEYS else 0

    def set_(self, value):
        settings = organize.load_settings()
        levels = lods.levels_for(settings)
        if lod > len(levels):
            return
        method = lods.METHOD_KEYS[value]
        reason = lods.validate(lods.set_level_method(levels, lod - 1, method))[lod - 1]["disabled_methods"].get(method)
        if reason:
            log("LOD%d: %s" % (lod, reason))
            return
        if method != levels[lod - 1].get("method"):
            _store_custom_rows(lods.set_level_method(levels, lod - 1, method))

    return EnumProperty(name="Method", description="LOD%d method" % lod, items=_method_items(lod), get=get, set=set_)


def _lod_field_property(lod, method, field):
    """One field of one row; shows the effective value, editing it switches the preset to Custom."""
    key, label, kind, low, high, tooltip = field

    def current():
        rows = _lod_rows()
        row = rows[lod - 1] if lod <= len(rows) else None
        if row is None or row.get("method") != method:
            row = lods.default_level(method, lod)
        return row.get(key)

    def get(self):
        value = current()
        if kind == "choice":
            return low.index(value) if value in low else 0
        if kind == "bool":
            return bool(value)
        if kind == "int":
            return int(value or 0)
        return float(value or 0.0)

    def set_(self, value):
        levels = lods.levels_for(organize.load_settings())
        if lod > len(levels) or levels[lod - 1].get("method") != method:
            return
        levels[lod - 1][key] = low[value] if kind == "choice" else value
        _store_custom_rows(levels)

    if kind == "choice":
        return EnumProperty(name=label, description=tooltip, get=get, set=set_,
                            items=[(str(choice), str(choice).replace("_", " ").capitalize(), tooltip)
                                   for choice in low])
    if kind == "bool":
        return BoolProperty(name=label, description=tooltip, get=get, set=set_)
    if kind == "int":
        return IntProperty(name=label, description=tooltip, min=int(low), max=int(high), get=get, set=set_)
    return FloatProperty(name=label, description=tooltip, min=low, max=high, precision=3 if low < 0.01 else 2,
                         get=get, set=set_)


def _lod_field_name(lod, method, field_key):
    return "lod%d_%s_%s" % (lod, method, field_key)


BridgeExportSettings.__annotations__.update({
    # UI only: whether the LODs group is open in the sidebar.
    "lods_expanded": BoolProperty(name="LODs", description=lods.TOOLTIPS["group"], default=False),
    "lods_enabled": BoolProperty(name=LABELS["lods_enabled"], description=lods.TOOLTIPS["enabled"],
                                 get=_get_stored("lods_enabled"), set=_set_stored("lods_enabled")),
    "lods_preset": EnumProperty(name=LABELS["lods_preset"], description=lods.TOOLTIPS["preset"],
                                items=[(key, lods.PRESET_LABELS[key], lods.PRESET_TOOLTIPS[key]) for key in lods.PRESET_ORDER],
                                get=_get_lods_preset, set=_set_lods_preset),
    "lods_count": IntProperty(name=LABELS["lods_count"], description=lods.TOOLTIPS["count"], min=lods.MIN_COUNT, max=lods.MAX_COUNT,
                              get=_get_stored("lods_count"), set=_set_stored("lods_count")),
    "lods_lod_ratio": IntProperty(name=LABELS["lods_lod_ratio"], description=lods.TOOLTIPS["lod_ratio"], min=1, max=255,
                                  get=_get_stored("lods_lod_ratio"), set=_set_stored("lods_lod_ratio")),
})
for _lod in range(1, lods.MAX_COUNT + 1):
    BridgeExportSettings.__annotations__["lod%d_method" % _lod] = _method_property(_lod)
    for _method, _fields in lods.FIELDS.items():
        for _lod_field in _fields:
            BridgeExportSettings.__annotations__[_lod_field_name(_lod, _method, _lod_field[0])] = \
                _lod_field_property(_lod, _method, _lod_field)


def _visible_lod_fields(row):
    """FIELDS of the row's method; a Reduce row shows Percent or Triangles, whichever its target uses."""
    for field in lods.FIELDS[row["method"]]:
        if row["method"] == "reduce" and field[0] == ("triangles" if row.get("target") != "triangles" else "percent"):
            continue
        yield field


def lod_send_options(stored=None):
    """options["lods"] for a send; raises when an enabled row could not be built (a card LOD that is not last)."""
    stored = stored or organize.load_settings()
    block = lods.to_options(stored)
    if block["lods"]["enabled"]:
        for row in lods.validate(block["lods"]["levels"]):
            if row["errors"]:
                raise RuntimeError("LOD%d: %s" % (row["lod"], row["errors"][0]))
    return block


_sent_cgf = {}  # object name -> .cgf of its last successful send, for "Add LODs to sent model"
_lod_distances = {}  # LOD number -> est_distance_m of the last finished LOD job
_lod_watch = {}  # job id -> (pipe, give-up time): live jobs whose lod_status is polled until they finish
LOD_POLL_SECONDS = 1.0
LOD_WATCH_SECONDS = 600.0


def _watch_lod_job(job, pipe):
    if job is None or not pipe:
        return
    _lod_watch[str(job)] = (pipe, time.perf_counter() + LOD_WATCH_SECONDS)
    if not bpy.app.timers.is_registered(_lod_status_timer):
        bpy.app.timers.register(_lod_status_timer, first_interval=LOD_POLL_SECONDS)


def _lod_status_timer():
    """Polls the open Sandbox's lod_status until the watched jobs finish, then logs their summary and keeps the
    estimated switch distances for the rows."""
    now = time.perf_counter()
    for pipe in set(pipe for pipe, _deadline in _lod_watch.values()):
        try:
            with BridgeClient(pipe) as client:
                status = client.lod_status()
        except Exception as error:
            log("LOD status: %s" % error)
            for job in [job for job, (watched_pipe, _deadline) in _lod_watch.items() if watched_pipe == pipe]:
                _lod_watch.pop(job, None)
            continue
        for job in status.get("jobs", []) or []:
            key = str(job.get("job"))
            if key in _lod_watch and job.get("state") in ("done", "failed", "skipped"):
                _lod_watch.pop(key, None)
                log(lods.reply_summary(job))
                distances = dict((level.get("lod"), level.get("est_distance_m")) for level in job.get("levels", []) or []
                                 if level.get("est_distance_m") is not None)
                if distances:
                    _lod_distances.clear()
                    _lod_distances.update(distances)
    for job in [job for job, (_pipe, deadline) in _lod_watch.items() if now > deadline]:
        _lod_watch.pop(job, None)
    return LOD_POLL_SECONDS if _lod_watch else None


def _remember_sent_cgf(reply):
    for result in reply.get("results", []) or []:
        if result.get("ok") and result.get("cgf"):
            _sent_cgf[result.get("name", "")] = result["cgf"]


def sent_cgf(obj):
    """.cgf of the object's last send (the sent top object of a child), or None."""
    if obj is None:
        return None
    return _sent_cgf.get(_sent_top(obj).name) or _sent_cgf.get(obj.name)


def add_lods_to_sent(context):
    """Builds the LODs of the selected object's last sent model without sending it again. Returns the status line."""
    obj = context.active_object if context.active_object in context.selected_objects else \
        next((o for o in context.selected_objects if o.type == "MESH"), None)
    if obj is None:
        raise RuntimeError("Select a sent object.")
    cgf = sent_cgf(obj)
    if not cgf:
        raise RuntimeError("%s has not been sent in this session; send it first." % obj.name)
    # The button asks for LODs explicitly, so it uses the group's levels even while the send checkbox is off.
    block = lod_send_options(dict(organize.load_settings(), lods_enabled=True))["lods"]
    target = targets.resolve()
    _target_cache[:] = [target]
    if target["problems"]:
        raise RuntimeError(target["problems"][0])
    if target["server"]:
        pipe = target["server"]["pipe"]
        with BridgeClient(pipe) as client:
            reply = client.add_lods(cgf, block)
            if not reply.get("ok"):
                raise RuntimeError("LODs failed: %s" % reply.get("error", "unknown error"))
            status = client.lod_status()
        line = lods.reply_summary(reply)
        current = status.get("current") or {}
        if str(current.get("job")) == str(reply.get("job")):
            line += " Building LOD%s of %s." % (current.get("lod", 1), current.get("levels", len(block["levels"])))
        _watch_lod_job(reply.get("job"), pipe)
    else:
        path = cgf if os.path.isabs(cgf) else os.path.join(target["assets"], cgf)
        queued = offline._queue_lod_jobs([{"ok": True, "cgf": path, "name": _sent_top(obj).name}], {"lods": block},
                                          target["assets"])
        if not queued:
            raise RuntimeError("The sent model %s is missing; send it again." % path)
        line = lods.reply_summary({"state": "pending"})
    log(line)
    return line


def export_options(settings):
    return {
        "send_to_scene": settings.send_to_scene,
        "distance": settings.distance,
        "existing": settings.existing_instance,
        "convert_textures": settings.convert_textures,
        "move_sources": settings.move_sources,
        "always_replace_texture_paths": settings.always_replace_texture_paths,
        "always_replace_material": settings.always_replace_material,
    }


def export_objects(context, objects, settings=None):
    """Exports mesh objects to the running Sandbox. Returns the server reply (dict)."""
    settings = settings or context.scene.bridge_export
    clicked = time.perf_counter()
    blend_dir = os.path.dirname(bpy.data.filepath) or bpy.app.tempdir
    unpack_folder = os.path.join(blend_dir, "_BridgeSources")
    stored = organize.load_settings()
    props, timings, warnings = reader.read_objects(objects, context, unpack_folder, stored["include_children"])
    if not props:
        raise RuntimeError("Select at least one mesh object.")
    for warning in warnings:
        log("Warning: " + warning)
    options = export_options(settings)
    options.update(organize.layer_options(bpy.data.filepath, context.scene.name))
    options.update(organize.collision_options(stored))
    # LODs ride on the props send only: off sends {"enabled": False}, which leaves the plugin output unchanged.
    options.update(lod_send_options(stored))
    if settings.write_debug_package:
        package = os.path.join(blend_dir, (props[0].name if len(props) == 1 else "export") + ".bridgeexport")
        write_debug_package(package, props, options, timings)
        log("Debug package written: " + package)
    # Open Sandbox for the chosen engine and project: live through its pipe; none: the engine's Resource Compiler.
    timings["pack_ms"] = (time.perf_counter() - clicked) * 1000.0 - timings["read_ms"]
    reply = delivery.deliver(props, options, timings, log)
    _target_cache[:] = [targets.resolve()]
    reply["timings"]["click_to_visible_ms"] = (time.perf_counter() - clicked) * 1000.0
    for result in reply.get("results", []):
        for warning in result.get("warnings", []):
            log("%s: %s" % (result.get("name"), warning))
    _remember_sent_cgf(reply)
    for result in reply.get("results", []) or []:
        # The Resource Compiler route already logs one "queued" line for all pending LOD jobs.
        if result.get("lods") and result["lods"].get("state") != "pending":
            log("%s: %s" % (result.get("name"), lods.reply_summary(result["lods"])))
            if result["lods"].get("state") == "queued" and reply.get("route") == "sandbox":
                _watch_lod_job(result["lods"].get("job"), (_target_cache[0].get("server") or {}).get("pipe"))
    if reply.get("ok"):
        _remember_sent(objects)
        if reply.get("route") == "resource_compiler":
            # No Sandbox open for this engine and project: the files are in the project, ready when it opens.
            log("Saved %d object(s) to %s in %.0f ms (no Sandbox open; they are there when Sandbox opens the project)." % (
                len(props), reply.get("target", {}).get("destination_path", ""), reply["timings"]["click_to_visible_ms"]))
        else:
            log("Sent %d object(s) in %.0f ms." % (len(props), reply["timings"]["click_to_visible_ms"]))
    else:
        log("Export failed: %s" % (reply.get("error") or [r.get("error") for r in reply.get("results", []) if not r.get("ok")]))
    return reply


# ---------------------------------------------------------------------------------------------
# Characters: always compiled by the engine's Resource Compiler (bridge_export_core.delivery.deliver_character).

CHARACTER_OUTPUTS = {"CHR": ["chr"], "SKIN": ["skin"], "FULL": ["chr", "skin", "cdf"]}
_CHARACTER_REPORT = []  # lines of the last character export, shown in the Characters tab


def character_armature(context, settings):
    """The picked skeleton, else the active or selected armature, else the armature of a selected mesh."""
    if settings.character_skeleton is not None:
        return settings.character_skeleton
    return reader.find_armature([context.active_object] + list(context.selected_objects))


def character_name(settings, armature):
    """The typed Character name, else the .blend file name, else the armature name; ASCII letters, digits and
    underscores only (organize.character_file_name, the same rule as 3ds Max)."""
    # Code Modification - Bridge Export Tool Character Name: one naming rule in both DCCs.
    for base in (settings.character_name, os.path.splitext(os.path.basename(bpy.data.filepath))[0],
                 armature.name if armature is not None else ""):
        name = organize.character_file_name(base)
        if name:
            return name
    return "Character"
    # End of Code Modification - Bridge Export Tool Character Name


def character_options(settings, armature, mode):
    options = export_options(settings)
    options.update({
        "outputs": list(CHARACTER_OUTPUTS[mode]),
        "character_name": character_name(settings, armature),
        "max_influences": int(settings.character_max_influences),
        "face_plus_y": settings.character_face_plus_y,
        "rename_profile": settings.character_rename_profile,
    })
    if settings.character_reference_chr.strip():
        options["reference_chr"] = settings.character_reference_chr.strip().replace("\\", "/")
    return options


def _report_lines(reply):
    """Engine reply as text lines: errors, warnings and bone reports verbatim."""
    import json
    lines = []
    for error in reply.get("errors", []) or []:
        lines.append("Error: %s" % error)
    if reply.get("error"):
        lines.append("Error: %s" % reply["error"])
    for result in reply.get("results", []) or []:
        lines.append("%s %s: %s%s" % (result.get("kind", "?"), result.get("name", ""),
                                      "ok" if result.get("ok") else "FAILED",
                                      "" if result.get("ok") else " - %s" % result.get("error", "")))
        counts = ["%s %s" % (result[key], key) for key in ("bones", "vertices", "triangles") if key in result]
        if counts:
            lines.append("  " + ", ".join(counts))
        for path in result.get("files", []) or []:
            lines.append("  " + path)
        for warning in result.get("warnings", []) or []:
            lines.append("  Warning: %s" % warning)
        for key, value in sorted((result.get("bone_report") or {}).items()):
            lines.append("  %s: %s" % (key, json.dumps(value)))
    return lines


def export_character(context, mode, settings=None):
    """Reads the picked skeleton and its skinned meshes and compiles .chr / .skin / .cdf through the engine's
    Resource Compiler; with Write Debug Package on, only the package is written. Returns the reply (dict)."""
    settings = settings or context.scene.bridge_export
    clicked = time.perf_counter()
    armature = character_armature(context, settings)
    if armature is None:
        raise RuntimeError("Pick a skeleton (armature) in the Characters tab, or select one.")
    blend_dir = os.path.dirname(bpy.data.filepath) or bpy.app.tempdir
    unpack_folder = os.path.join(blend_dir, "_BridgeSources")
    objects, skeleton, timings, warnings = reader.read_character(
        armature, context, unpack_folder, int(settings.character_max_influences), settings.character_face_plus_y,
        settings.character_rename_profile)
    if mode != "CHR" and not objects:
        raise RuntimeError("%s deforms no mesh: a .skin needs a mesh with an Armature modifier." % armature.name)
    for warning in warnings:
        log("Warning: " + warning)
    options = character_options(settings, armature, mode)
    lines = ["%s: %d bones, %d skinned mesh(es), read in %.0f ms." % (
        options["character_name"], len(skeleton["bones"]), len(objects), timings["read_ms"])]
    for prop in objects:
        lines.append("%s: %s" % (prop.name, ", ".join("%s %s" % (key, value) for key, value in sorted(prop.skin.items()))))
    lines.extend("Warning: " + warning for warning in warnings)
    if settings.write_debug_package:
        package = os.path.join(blend_dir, "%s_%s.bridgeexport" % (options["character_name"], mode.lower()))
        write_debug_package(package, objects, options, timings, cmd="send_character", extra={"skeleton": skeleton})
        log("Debug package written (not compiled): " + package)
        lines.append("Debug package written (not compiled): " + package)
        _CHARACTER_REPORT[:] = lines
        return {"ok": True, "package": package, "results": [], "timings": timings}
    timings["pack_ms"] = (time.perf_counter() - clicked) * 1000.0 - timings["read_ms"]
    try:
        reply = delivery.deliver_character(objects, skeleton, options, timings, log)
    except Exception as error:
        lines.append("Error: %s" % error)
        _CHARACTER_REPORT[:] = lines
        raise
    _target_cache[:] = [targets.resolve()]
    reply.setdefault("timings", {})["click_to_visible_ms"] = (time.perf_counter() - clicked) * 1000.0
    report = _report_lines(reply)
    for line in report:
        log(line)
    lines.extend(report)
    if reply.get("ok"):
        log("Character %s compiled in %.0f ms." % (options["character_name"], reply["timings"]["click_to_visible_ms"]))
    else:
        log("Character export failed.")
    _CHARACTER_REPORT[:] = lines
    return reply


class BRIDGE_OT_export_character(bpy.types.Operator):
    bl_idname = "bridge_export.export_character"
    bl_label = "Export Character"
    bl_description = "Compile the skeleton and its skinned meshes through the engine's Resource Compiler"
    mode: EnumProperty(items=[("CHR", "Export .chr (skeleton)", "Skeleton only"),
                              ("SKIN", "Export .skin (+ bone report)", "One .skin per skinned mesh"),
                              ("FULL", "Export character (.chr + .skin + .cdf)", "Skeleton, skins and definition")])

    def execute(self, context):
        try:
            reply = export_character(context, self.mode)
        except Exception as error:
            log(str(error))
            self.report({"ERROR"}, str(error))
            return {"CANCELLED"}
        if not reply.get("ok"):
            self.report({"ERROR"}, last_log_line())
            return {"CANCELLED"}
        self.report({"INFO"}, last_log_line())
        return {"FINISHED"}


def character_fix_options(settings):
    """The Characters tab fields as character_fix option keys."""
    return {"rotate": settings.character_fix_rotate, "rotate_axis": settings.character_fix_rotate_axis,
            "rotate_angle": settings.character_fix_rotate_angle, "add_root": settings.character_fix_add_root,
            "move_root_to_origin": settings.character_fix_move_root,
            "bake_bind_pose": settings.character_fix_bake_bind_pose}


class BRIDGE_OT_fix_character_scene(bpy.types.Operator):
    bl_idname = "bridge_export.fix_character_scene"
    bl_label = character_fix.LABELS["run"]
    bl_description = character_fix.TOOLTIPS["run"]
    bl_options = {"REGISTER", "UNDO"}

    def execute(self, context):
        settings = context.scene.bridge_export
        armature = character_armature(context, settings)
        try:
            result = scene_fix.fix_character_scene(context, armature, character_fix_options(settings),
                                                   settings.character_rename_profile, settings)
        except Exception as error:
            log("%s: %s" % (character_fix.LABELS["run"], error))
            self.report({"ERROR"}, str(error))
            # Code Modification - Bridge Export Tool Character Scene Fix Undo: a failure after the backup may leave
            # the scene half changed; FINISHED records an undo step, so Undo returns to the scene before the fix
            # (CANCELLED records none, and Undo would skip past the user's previous step instead).
            return {"FINISHED"} if isinstance(error, scene_fix.SceneFixError) else {"CANCELLED"}
            # End of Code Modification - Bridge Export Tool Character Scene Fix Undo
        for line in scene_fix.FIX_REPORT:
            log(line)
        self.report({"INFO"}, "Scene fixed; backup: %s" % result["backup"])
        if not bpy.app.background and context.window_manager is not None:
            lines = list(scene_fix.FIX_REPORT)
            context.window_manager.popup_menu(lambda menu, _context: [menu.layout.label(text=line) for line in lines],
                                              title=character_fix.LABELS["summary_title"], icon="INFO")
        return {"FINISHED"}


class BRIDGE_OT_fix_character_angle(bpy.types.Operator):
    bl_idname = "bridge_export.fix_character_angle"
    bl_label = "Angle preset"
    bl_description = character_fix.TOOLTIPS["rotate_angle"]
    bl_options = {"INTERNAL"}
    angle: FloatProperty()

    def execute(self, context):
        context.scene.bridge_export.character_fix_rotate_angle = self.angle
        return {"FINISHED"}


class BRIDGE_OT_connect(bpy.types.Operator):
    bl_idname = "bridge_export.connect"
    bl_label = "Connect"
    bl_description = "Look for a running Sandbox with the BridgeExportTool plugin"

    def execute(self, context):
        target = targets.resolve()
        settings = context.scene.bridge_export
        settings.connection = targets.describe(target)
        _target_cache[:] = [target]
        log(settings.connection)
        return {"FINISHED"}


class BRIDGE_OT_add_lods(bpy.types.Operator):
    bl_idname = "bridge_export.add_lods"
    bl_label = "Add LODs to sent model"
    bl_description = lods.TOOLTIPS["add_lods"]

    def execute(self, context):
        try:
            line = add_lods_to_sent(context)
        except Exception as error:
            log(str(error))
            self.report({"ERROR"}, str(error))
            return {"CANCELLED"}
        self.report({"INFO"}, line)
        return {"FINISHED"}


class BRIDGE_OT_export(bpy.types.Operator):
    bl_idname = "bridge_export.export"
    bl_label = "Export"
    bl_description = "Send the objects to CRYENGINE"
    mode: EnumProperty(items=[("SELECTED", "Export Selected", ""), ("ALL", "Export All", "")])

    def execute(self, context):
        objects = context.selected_objects if self.mode == "SELECTED" else context.scene.objects
        try:
            reply = export_objects(context, [o for o in objects if o.type == "MESH"])
        except Exception as error:
            log(str(error))
            self.report({"ERROR"}, str(error))
            return {"CANCELLED"}
        if not reply.get("ok"):
            self.report({"ERROR"}, last_log_line())
            return {"CANCELLED"}
        self.report({"INFO"}, last_log_line())
        return {"FINISHED"}


_target_cache = []  # last targets.resolve(); refreshed by Connect, by an export and when the add-on loads


def _wrapped_label(layout, context, text):
    """Labels do not wrap in Blender; split long status lines to the sidebar width."""
    import textwrap
    width = max(20, int((context.region.width if context.region else 300) / (7.0 * context.preferences.system.ui_scale)))
    column = layout.column(align=True)
    for line in textwrap.wrap(str(text), width) or [""]:
        column.label(text=line)


# Code Modification - Bridge Export Tool Project List: the Project dropdown of Settings > Engine and project, same list as
# 3ds Max (bridge_export_core.projects): Auto, the projects used before, then the projects the engine already knows.
_PROJECT_ITEMS = []  # Blender needs the dynamic enum item strings kept alive while the dropdown is open
_project_cache = {"key": None, "time": 0.0, "rows": []}
PROJECT_LIST_SECONDS = 2.0  # the engine's lists are files and registry values; read them at most this often while drawing


def _project_rows(settings):
    import json
    key = json.dumps([settings.get("engine_root"), settings.get("projects")])
    now = time.perf_counter()
    if key != _project_cache["key"] or now - _project_cache["time"] > PROJECT_LIST_SECONDS:
        _project_cache.update(key=key, time=now, rows=projects.choices(settings))
    return _project_cache["rows"]


def _project_items(self, context):
    settings = organize.load_settings()
    items = [("AUTO", LABELS["project_auto"], TOOLTIPS["project_file"], "NONE", 0)]
    for row in _project_rows(settings):
        items.append((row["file"], row["label"], row["tooltip"], "NONE" if row["exists"] else "ERROR", len(items)))
    current = settings.get("project_file", "")
    if current and not any(projects.normalize(item[0]) == projects.normalize(current) for item in items[1:]):
        items.append((current, os.path.basename(current), current, "NONE", len(items)))
    _PROJECT_ITEMS[:] = items
    return items


def _get_project_choice(self):
    current = organize.load_settings().get("project_file", "")
    for item in _project_items(self, None):
        if current and item[0] != "AUTO" and projects.normalize(item[0]) == projects.normalize(current):
            return item[4]
    return 0


def _set_project_choice(self, value):
    item = next((item for item in _PROJECT_ITEMS if item[4] == value), None)
    if item is None:
        return
    select_project("" if item[0] == "AUTO" else item[0])


def select_project(path):
    """Picks the export project; its remembered engine root and destination folder come back with it."""
    settings = projects.select(organize.load_settings(), path, targets.DEFAULT_DESTINATION)
    organize.save_settings(settings)
    _project_cache["key"] = None
    _target_cache[:] = [targets.resolve()]


BridgeExportSettings.__annotations__["project_choice"] = EnumProperty(
    name=LABELS["project_file"], description=TOOLTIPS["project_file"], items=_project_items,
    get=_get_project_choice, set=_set_project_choice)


class BRIDGE_OT_add_project(bpy.types.Operator):
    bl_idname = "bridge_export.add_project"
    bl_label = LABELS["project_add"]
    bl_description = TOOLTIPS["project_add"]
    filepath: StringProperty(subtype="FILE_PATH")
    filter_glob: StringProperty(default="*.cryproject", options={"HIDDEN"})

    def invoke(self, context, event):
        context.window_manager.fileselect_add(self)
        return {"RUNNING_MODAL"}

    def execute(self, context):
        if not self.filepath.lower().endswith(".cryproject") or not os.path.isfile(self.filepath):
            self.report({"ERROR"}, "Pick a .cryproject file.")
            return {"CANCELLED"}
        select_project(os.path.normpath(self.filepath))
        log("Project: %s" % self.filepath)
        return {"FINISHED"}


class BRIDGE_OT_remove_project(bpy.types.Operator):
    bl_idname = "bridge_export.remove_project"
    bl_label = LABELS["project_remove"]
    bl_description = TOOLTIPS["project_remove"]

    def execute(self, context):
        settings = organize.load_settings()
        organize.save_settings(projects.remove(settings, settings.get("project_file", "")))
        _project_cache["key"] = None
        _target_cache[:] = [targets.resolve()]
        return {"FINISHED"}
# End of Code Modification - Bridge Export Tool Project List


# Code Modification - Bridge Export Tool Find Textures: the 3ds Max "Find textures (selected)" button. The matching is
# the shared texlink.link_selected; only the Principled BSDF wiring is Blender specific (reader.link_textures_to_objects).
class BRIDGE_OT_find_textures(bpy.types.Operator):
    bl_idname = "bridge_export.find_textures"
    bl_label = LABELS["find_textures"]
    bl_description = TOOLTIPS["find_textures"]
    bl_options = {"REGISTER", "UNDO"}

    def execute(self, context):
        settings = context.scene.bridge_export
        folder = bpy.path.abspath(settings.texture_search_folder) if settings.texture_search_folder else ""
        try:
            count = reader.link_textures_to_objects([o for o in context.selected_objects if o.type == "MESH"],
                                                    folder, log)
        except Exception as error:
            log(str(error))
            self.report({"ERROR"}, str(error))
            return {"CANCELLED"}
        log("Find Textures: %d slot(s) linked." % count)
        self.report({"INFO"}, last_log_line())
        return {"FINISHED"}
# End of Code Modification - Bridge Export Tool Find Textures


# Code Modification - Bridge Export Tool UI Parity: the sidebar draws the 3ds Max window's layout (ui_layout.LAYOUT): the
# same header, tabs, groups in the same order (collapsible boxes here, group boxes in Max), fields and button names.
def _group(layout, settings, prop, title):
    """Collapsible box; returns its body column, or None while it is closed."""
    box = layout.box()
    is_open = getattr(settings, prop)
    box.prop(settings, prop, text=title, emboss=False, icon="TRIANGLE_DOWN" if is_open else "TRIANGLE_RIGHT")
    return box.column() if is_open else None


class BRIDGE_PT_panel(bpy.types.Panel):
    bl_label = "Bridge Export Tool"
    bl_idname = "BRIDGE_PT_panel"
    bl_space_type = "VIEW_3D"
    bl_region_type = "UI"
    bl_category = "Bridge Export"

    def draw(self, context):
        settings = context.scene.bridge_export
        layout = self.layout
        target = _target_cache[0] if _target_cache else None
        box = layout.box()
        box.label(text="Sandbox connection")
        row = box.row()
        row.label(text="Sandbox open" if target and target["server"] else "Not connected" if not target else
                  "No Sandbox open", icon="LINKED" if target and target["server"] else "UNLINKED")
        row.operator("bridge_export.connect", text=LABELS["connect"], icon="FILE_REFRESH")
        if target:
            _wrapped_label(box, context, targets.describe(target))
        # A narrow sidebar cuts the four tab names; below the width they need, they wrap into two rows instead.
        # Blender keeps the sidebar width itself (per area, saved in the .blend), so the add-on cannot size it.
        needed = 360 * context.preferences.system.ui_scale
        columns = 4 if context.region is None or context.region.width >= needed else 2
        layout.grid_flow(row_major=True, columns=columns, even_columns=True, align=True).prop(settings, "tab", expand=True)

        if settings.tab == "PROPS":
            self.draw_props(context, settings, layout, target)
        elif settings.tab == "CHARACTERS":
            self.draw_characters(context, settings, layout)
        elif settings.tab == "ANIMATIONS":
            layout.label(text="Animations: not implemented yet.")
        else:
            self.draw_settings(context, settings, layout, target)
        layout.separator()
        _wrapped_label(layout, context, last_log_line())

    def draw_props(self, context, settings, layout, target):
        column = layout.column()
        column.prop(settings, "send_to_scene")
        column.prop(settings, "distance")
        column.label(text=LABELS["existing"])
        column.row().prop(settings, "existing_instance", expand=True)
        column.prop(settings, "live_link")
        if target:
            _wrapped_label(column, context, "Destination: %s" % (target["destination_path"] or target["destination"]))
        self.draw_lods(context, settings, layout)
        column = layout.column()
        column.operator("bridge_export.export", text=LABELS["export_selected"]).mode = "SELECTED"
        column.operator("bridge_export.export", text=LABELS["export_all"]).mode = "ALL"

    def draw_settings(self, context, settings, layout, target):
        body = _group(layout, settings, "group_engine", "Engine and project")
        if body:
            body.label(text=LABELS["project_file"])
            row = body.row(align=True)
            row.prop(settings, "project_choice", text="")
            row.operator("bridge_export.add_project", text=LABELS["project_add"])
            row.operator("bridge_export.remove_project", text=LABELS["project_remove"])
            body.prop(settings, "engine_root")
            body.prop(settings, "destination_folder")
            if target:
                _wrapped_label(body, context, "Project: %s (%s)" % (target["project"] or "none", target["project_source"]))
                _wrapped_label(body, context, "Engine: %s (%s)" % (target["engine_root"] or "none", target["engine_source"]))
                _wrapped_label(body, context, "Models go to: %s" % (target["destination_path"] or "unknown"))
            else:
                body.label(text="Press Connect to detect the engine and project.")
        body = _group(layout, settings, "group_textures", "Find & link textures")
        if body:
            body.prop(settings, "texture_search_folder", text="")
            body.operator("bridge_export.find_textures", text=LABELS["find_textures"])
        body = _group(layout, settings, "group_texture_options", "Texture & material options")
        if body:
            for prop in ("convert_textures", "move_sources", "always_replace_texture_paths", "always_replace_material",
                         "update_on_save", "write_debug_package"):
                body.prop(settings, prop)
        body = _group(layout, settings, "group_level", "Level organization")
        if body:
            body.prop(settings, "organize_layers")
            sub = body.column()
            sub.enabled = settings.organize_layers
            sub.prop(settings, "batch_layer_override")
        body = _group(layout, settings, "group_collision", "Collision")
        if body:
            body.prop(settings, "collision_mode", text="")
            # Only the fields of the chosen mode are shown; Quality fills them, editing one switches to Custom.
            if settings.collision_mode in ("voxel", "boxes", "convex"):
                body.prop(settings, "collision_quality")
                for field in organize.COLLISION_FIELDS:
                    if settings.collision_mode in field[6]:
                        body.prop(settings, field[0])
            body.prop(settings, "include_children")

    def draw_lods(self, context, settings, layout):
        """Collapsible LODs group: Generate LODs, preset, level count, LodRatio, one row per level, Add LODs."""
        stored = organize.load_settings()
        body = _group(layout, settings, "lods_expanded", "LODs")
        if body is None:
            return
        target = _target_cache[0] if _target_cache else None
        body.prop(settings, "lods_enabled")
        body.prop(settings, "lods_preset")
        body.prop(settings, "lods_count")
        body.prop(settings, "lods_lod_ratio")
        rows = _lod_rows(stored)
        states = lods.validate(rows, offline=bool(target) and not target["server"])
        ratio = int(stored.get("lods_lod_ratio", 100) or 100)
        for row, state in zip(rows, states):
            level = body.box().column(align=True)
            level.label(text="LOD %d" % state["lod"])
            level.prop(settings, "lod%d_method" % state["lod"], text="Method")
            for field in _visible_lod_fields(row):
                level.prop(settings, _lod_field_name(state["lod"], row["method"], field[0]))
            for error in state["errors"]:
                _wrapped_label(level, context, "Error: %s" % error)
            for warning in state["warnings"]:
                _wrapped_label(level, context, warning)
            if state["status"]:
                _wrapped_label(level, context, state["status"])
            level.label(text=lods.distance_label(state["lod"], _lod_distances.get(state["lod"]), ratio))
        # Without an open Sandbox each row already says the LODs are built when Sandbox opens the project.
        selected = context.active_object if context.active_object in context.selected_objects else None
        action = body.row()
        action.enabled = sent_cgf(selected) is not None
        action.operator("bridge_export.add_lods", text=LABELS["add_lods"])

    def draw_characters(self, context, settings, layout):
        armature = character_armature(context, settings)
        target = _target_cache[0] if _target_cache else None
        if target:
            base = (target["destination_path"] or target["destination"] or "").rstrip("/\\")
            _wrapped_label(layout, context, "Destination: %s%s%s" % (
                base, "\\" if "\\" in base else "/",
                character_name(settings, armature) if armature is not None else "<character>"))
        body = _group(layout, settings, "group_skeleton", "Skeleton")
        if body:
            body.prop(settings, "character_skeleton", text="")
            if armature is None:
                body.label(text="No skeleton in the scene (an armature).", icon="ERROR")
            else:
                bones = armature.data.bones
                meshes = len(reader.skinned_meshes(armature, context.scene))
                _wrapped_label(body, context, "%d bones (%d deform), %d skinned mesh%s. Character: %s" % (
                    len(bones), sum(1 for bone in bones if bone.use_deform), meshes, "" if meshes == 1 else "es",
                    character_name(settings, armature)))
        body = _group(layout, settings, "group_options", "Options")
        if body:
            body.prop(settings, "character_name")
            body.row().prop(settings, "character_max_influences", expand=True)
            body.prop(settings, "character_face_plus_y")
            body.prop(settings, "character_rename_profile")
            body.prop(settings, "character_reference_chr")
        self.draw_character_fix(context, settings, layout)
        column = layout.column()
        column.operator("bridge_export.export_character", text=LABELS["export_chr"]).mode = "CHR"
        column.operator("bridge_export.export_character", text=LABELS["export_skin"]).mode = "SKIN"
        column.operator("bridge_export.export_character", text=LABELS["export_character"]).mode = "FULL"
        column.prop(settings, "write_debug_package")
        box = layout.box()
        box.label(text=LABELS["character_report"])
        for line in _CHARACTER_REPORT[:60]:
            _wrapped_label(box, context, line)

    def draw_character_fix(self, context, settings, layout):
        """Collapsible Character Scene Fix group: options, the fix button and the summary of the last fix."""
        body = _group(layout, settings, "character_fix_expanded", character_fix.LABELS["group"])
        if body is None:
            return
        _wrapped_label(body, context, character_fix.LABELS["intro"])
        column = body.column()
        column.prop(settings, "character_fix_rotate")
        sub = column.column(align=True)
        sub.enabled = settings.character_fix_rotate
        sub.row(align=True).prop(settings, "character_fix_rotate_axis", expand=True)
        row = sub.row(align=True)
        for angle in character_fix.ROTATE_ANGLES:
            row.operator("bridge_export.fix_character_angle", text=str(angle),
                         depress=abs(settings.character_fix_rotate_angle - angle) < 1e-6).angle = angle
        sub.prop(settings, "character_fix_rotate_angle")
        column.prop(settings, "character_fix_add_root")
        column.prop(settings, "character_fix_move_root")
        column.prop(settings, "character_fix_bake_bind_pose")
        column.operator("bridge_export.fix_character_scene", text=character_fix.LABELS["run"], icon="MODIFIER")
        if scene_fix.FIX_REPORT:
            report = body.box()
            report.label(text=character_fix.LABELS["summary_title"])
            for line in scene_fix.FIX_REPORT[:40]:
                _wrapped_label(report, context, line)
# End of Code Modification - Bridge Export Tool UI Parity


# ---------------------------------------------------------------------------------------------
# Live Link and Update on Scene Save.
# Edits only mark objects dirty; a timer sends them after the user pauses, so a drag or a sculpt
# stroke becomes one update instead of one per depsgraph event.

_dirty = {}  # LIVE_LINK_DELAY_SECONDS comes from the shared ui_layout, so both DCCs wait the same pause
_sent_names = set()


def _remember_sent(objects):
    # Children are remembered too, so editing a part re-sends the asset it belongs to.
    for obj, _top in reader.expand_hierarchy(objects):
        _sent_names.add(obj.name)


def _sent_top(obj):
    """Outermost sent ancestor: a part edited by Live Link updates the whole asset."""
    top = obj
    parent = obj.parent
    while parent is not None:
        if parent.name in _sent_names:
            top = parent
        parent = parent.parent
    return top


@bpy.app.handlers.persistent
def _on_depsgraph_update(scene, depsgraph):
    settings = getattr(scene, "bridge_export", None)
    if settings is None or not settings.live_link:
        return
    now = time.perf_counter()
    for update in depsgraph.updates:
        obj = update.id.original if isinstance(update.id, bpy.types.Object) else None
        if obj is None or obj.type != "MESH" or obj.name not in _sent_names:
            continue
        if update.is_updated_geometry or update.is_updated_shading:
            _dirty[obj.name] = now


def _live_link_timer():
    if not _dirty:
        return LIVE_LINK_DELAY_SECONDS
    now = time.perf_counter()
    ready = [name for name, stamp in _dirty.items() if now - stamp >= LIVE_LINK_DELAY_SECONDS]
    if not ready:
        return 0.05
    for name in ready:
        _dirty.pop(name, None)
    objects = [_sent_top(bpy.data.objects[name]) for name in ready if name in bpy.data.objects]
    objects = list(dict.fromkeys(objects))
    context = bpy.context
    settings = context.scene.bridge_export
    if objects and settings.live_link:
        # Live updates refresh the placed instance; they never place a new one.
        previous = settings.existing_instance
        try:
            settings.existing_instance = "replace"
            export_objects(context, objects, settings)
        except Exception as error:
            log("Live Link: %s" % error)
        finally:
            settings.existing_instance = previous
    return LIVE_LINK_DELAY_SECONDS


@bpy.app.handlers.persistent
def _on_save_post(*_args):
    context = bpy.context
    settings = getattr(context.scene, "bridge_export", None)
    # The scene fix's backup copy is not a user save; it must not send anything.
    if scene_fix.SAVING_BACKUP:
        return
    if settings is None or not settings.update_on_save or not _sent_names:
        return
    objects = [bpy.data.objects[name] for name in sorted(_sent_names) if name in bpy.data.objects]
    if not objects:
        return
    previous = settings.existing_instance
    try:
        settings.existing_instance = "replace"
        export_objects(context, objects, settings)
    except Exception as error:
        log("Update on Scene Save: %s" % error)
    finally:
        settings.existing_instance = previous


_CLASSES = (BridgeExportSettings, BRIDGE_OT_connect, BRIDGE_OT_export, BRIDGE_OT_add_lods, BRIDGE_OT_export_character,
            BRIDGE_OT_fix_character_scene, BRIDGE_OT_fix_character_angle, BRIDGE_OT_add_project,
            BRIDGE_OT_remove_project, BRIDGE_OT_find_textures, BRIDGE_PT_panel)


def register():
    for cls in _CLASSES:
        bpy.utils.register_class(cls)
    bpy.types.Scene.bridge_export = bpy.props.PointerProperty(type=BridgeExportSettings)
    bpy.app.handlers.depsgraph_update_post.append(_on_depsgraph_update)
    bpy.app.handlers.save_post.append(_on_save_post)
    bpy.app.timers.register(_live_link_timer, first_interval=LIVE_LINK_DELAY_SECONDS, persistent=True)


def unregister():
    if bpy.app.timers.is_registered(_live_link_timer):
        bpy.app.timers.unregister(_live_link_timer)
    if bpy.app.timers.is_registered(_lod_status_timer):
        bpy.app.timers.unregister(_lod_status_timer)
    for handlers, handler in ((bpy.app.handlers.depsgraph_update_post, _on_depsgraph_update),
                              (bpy.app.handlers.save_post, _on_save_post)):
        if handler in handlers:
            handlers.remove(handler)
    del bpy.types.Scene.bridge_export
    for cls in reversed(_CLASSES):
        bpy.utils.unregister_class(cls)
