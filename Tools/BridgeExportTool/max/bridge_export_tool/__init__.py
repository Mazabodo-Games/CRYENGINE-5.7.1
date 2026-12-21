# Copyright 2026 Mazabodo. Custom addition to CRYENGINE 5.7.1, shared with the CRYENGINE community.
# Anyone interested is welcome to use and improve it.

"""Bridge Export Tool for 3ds Max 2022+: sends meshes and materials straight to the CRYENGINE
Sandbox (BridgeExportTool plugin) over a named pipe and shared memory. No FBX, no intermediate file."""

import contextlib
import os
import sys
import time

# Development layout: the shared core sits two folders up; an installed package carries its own copy.
_here = os.path.dirname(os.path.abspath(__file__))
for _candidate in (_here, os.path.normpath(os.path.join(_here, "..", ".."))):
    if os.path.isdir(os.path.join(_candidate, "bridge_export_core")) and _candidate not in sys.path:
        sys.path.insert(0, _candidate)

from pymxs import runtime as rt

import bridge_export_core
from bridge_export_core import delivery, write_debug_package
from bridge_export_core import organize
# Code Modification - Bridge Export Tool LODs: LOD labels, presets and the sent block come from the shared core.
from bridge_export_core import lods
# End of Code Modification - Bridge Export Tool LODs

from . import reader_max

_LOG = []

DEFAULT_OPTIONS = {
    "send_to_scene": True,
    "distance": 2.0,
    "existing": "replace",
    "convert_textures": True,
    "move_sources": True,
    "always_replace_texture_paths": False,
    "always_replace_material": False,
    "live_link": False,
    "update_on_save": False,
    "write_debug_package": False,
}


def log(message):
    line = "[%s] %s" % (time.strftime("%H:%M:%S"), message)
    _LOG.append(line)
    del _LOG[:-200]
    print("Bridge Export Tool: " + message)
    for listener in list(_listeners):
        listener(line)


_listeners = []


# Code Modification - Bridge Export Tool Live Link: the tool's own exports and the Character Scene Fix change or read
# the scene; Live Link and Update on scene save must not react to that. While an operation runs, change events are
# ignored, and when the outermost one ends the listeners (Live Link) drop the changes it queued.
_busy = [0]
_after_operation = []


@contextlib.contextmanager
def tool_operation():
    _busy[0] += 1
    try:
        yield
    finally:
        _busy[0] -= 1
        if not _busy[0]:
            for listener in list(_after_operation):
                listener()


def is_busy():
    return _busy[0] > 0


# Anim handle of every node sent in this session (top objects and their children) -> handle of its top object, so
# editing a part sends the asset it belongs to again (same rule as the Blender add-on).
_sent_tops = {}


def _remember_sent_nodes(nodes, include_children):
    for node, top in reader_max.expand_hierarchy(nodes, include_children):
        _sent_tops[int(rt.getHandleByAnim(node))] = int(rt.getHandleByAnim(top))


def _valid_node(handle):
    node = rt.getAnimByHandle(handle)
    return node if node is not None and rt.isValidNode(node) else None


def sent_tops_for(handles):
    """Top nodes of the sent assets that contain any of the given anim handles, each once, in order."""
    tops = []
    for handle in handles:
        top = _sent_tops.get(int(handle))
        if top is not None and top not in tops:
            tops.append(top)
    return [node for node in (_valid_node(handle) for handle in tops) if node is not None]


def sent_top_nodes():
    """Every sent asset that still exists, for Update on scene save."""
    return sent_tops_for(sorted(set(_sent_tops.values())))
# End of Code Modification - Bridge Export Tool Live Link


def export_nodes(nodes, options=None):
    """Exports mesh nodes to the running Sandbox. Returns the server reply (dict)."""
    # Code Modification - Bridge Export Tool Live Link: the export reads the scene; its events must not re-send.
    with tool_operation():
        return _export_nodes(nodes, options)
    # End of Code Modification - Bridge Export Tool Live Link


def _export_nodes(nodes, options=None):
    options = dict(DEFAULT_OPTIONS, **(options or {}))
    clicked = time.perf_counter()
    stored = organize.load_settings()
    props, timings = reader_max.read_nodes(nodes, stored["include_children"])
    if not props:
        raise RuntimeError("Select at least one mesh object.")
    send_options = {key: options[key] for key in ("send_to_scene", "distance", "existing",
                                                   "convert_textures", "move_sources",
                                                   "always_replace_texture_paths", "always_replace_material")}
    scene_file = os.path.join(rt.maxFilePath, rt.maxFileName) if rt.maxFileName else ""
    send_options.update(organize.layer_options(scene_file, os.path.splitext(rt.maxFileName)[0] or "Untitled"))
    send_options.update(organize.collision_options(stored))
    # Code Modification - Bridge Export Tool LODs: the "lods" block is added only when Generate LODs is on, so a send
    # with LODs off carries exactly the options it carried before LODs existed.
    lod_options = lods.to_options(stored)
    if lod_options["lods"]["enabled"]:
        errors = [error for row in lods.validate(lod_options["lods"]["levels"]) for error in row["errors"]]
        if errors:
            raise RuntimeError("LODs: %s" % errors[0])
        send_options.update(lod_options)
    # End of Code Modification - Bridge Export Tool LODs
    if options["write_debug_package"]:
        folder = rt.maxFilePath or os.environ.get("TEMP", ".")
        package = os.path.join(folder, (props[0].name if len(props) == 1 else "export") + ".bridgeexport")
        write_debug_package(package, props, send_options, timings)
        log("Debug package written: " + package)
    # Open Sandbox for the chosen engine and project: live through its pipe; none: the engine's Resource Compiler.
    timings["pack_ms"] = (time.perf_counter() - clicked) * 1000.0 - timings["read_ms"]
    reply = delivery.deliver(props, send_options, timings, log)
    reply["timings"]["click_to_visible_ms"] = (time.perf_counter() - clicked) * 1000.0
    for result in reply.get("results", []):
        for warning in result.get("warnings", []):
            log("%s: %s" % (result.get("name"), warning))
    # Code Modification - Bridge Export Tool LODs: remember where each model was written, for "Add LODs to sent model".
    _remember_sent(props, reply)
    for result in reply.get("results", []):
        if result.get("lods"):
            log("%s: %s" % (result.get("name"), lods.reply_summary(result["lods"])))
    # End of Code Modification - Bridge Export Tool LODs
    if reply.get("ok"):
        # Code Modification - Bridge Export Tool Live Link: only what was sent is watched by Live Link and re-sent on save.
        _remember_sent_nodes(nodes, stored["include_children"])
        # End of Code Modification - Bridge Export Tool Live Link
        if reply.get("route") == "resource_compiler":
            # No Sandbox open for this engine and project: the files are in the project, ready when it opens.
            log("Saved %d object(s) to %s in %.0f ms (no Sandbox open; they are there when Sandbox opens the project)." % (
                len(props), reply.get("target", {}).get("destination_path", ""), reply["timings"]["click_to_visible_ms"]))
        else:
            log("Sent %d object(s) in %.0f ms." % (len(props), reply["timings"]["click_to_visible_ms"]))
    else:
        log("Export failed: %s" % (reply.get("error") or [r.get("error") for r in reply.get("results", []) if not r.get("ok")]))
    return reply


CHARACTER_OUTPUTS = {
    "chr": ["chr"],
    "skin": ["skin"],
    "character": ["chr", "skin", "cdf"],
}

DEFAULT_CHARACTER_OPTIONS = {
    "max_influences": 4,
    "face_plus_y": True,
    "rename_profile": "none",
    "reference_chr": "",
    "character_name": "",
}


def character_name(root, typed=""):
    """Name of the .chr / .cdf and of their folder: the Character name typed in the Characters tab, else the scene
    file name, else the skeleton root's name. Only ASCII letters, digits and underscores (shared rule with Blender,
    organize.character_file_name), so the engine paths need no quoting."""
    # Code Modification - Bridge Export Tool Character Name: the typed name wins, like the Blender Character name field.
    for base in (typed, os.path.splitext(rt.maxFileName)[0] if rt.maxFileName else "",
                 str(root.name) if root is not None else ""):
        name = organize.character_file_name(base)
        if name:
            return name
    return "Character"
    # End of Code Modification - Bridge Export Tool Character Name


def export_character(root, nodes=None, kind="character", options=None, package_path=None, deliver=True):
    """Exports the skeleton under root and its skinned meshes. kind: "chr" (skeleton), "skin" (one .skin per mesh,
    with the bone report) or "character" (.chr + .skin + .cdf). nodes: the selection (its skinned meshes are used when
    it has some). package_path: also write the request there as a .bridgeexport package. deliver=False stops after
    the package (tests). Returns the reply dict, or the package summary when not delivered."""
    # Code Modification - Bridge Export Tool Live Link: reading the skin data must not count as an edit.
    with tool_operation():
        return _export_character(root, nodes, kind, options, package_path, deliver)
    # End of Code Modification - Bridge Export Tool Live Link


def _export_character(root, nodes=None, kind="character", options=None, package_path=None, deliver=True):
    options = dict(DEFAULT_OPTIONS, **dict(DEFAULT_CHARACTER_OPTIONS, **(options or {})))
    if root is None:
        raise RuntimeError("Pick a skeleton (Biped or bone root) first.")
    clicked = time.perf_counter()
    objects, skeleton, timings, warnings = reader_max.read_character(
        root, nodes, options["max_influences"], options["face_plus_y"], options["rename_profile"], log)
    for warning in warnings:
        log(warning)
    if kind != "chr" and not objects:
        raise RuntimeError("No mesh with a Skin modifier uses the skeleton %s." % root.name)
    # Material and texture options are the props ones, so a character's .mtl files are written the same way.
    send_options = {key: options[key] for key in ("convert_textures", "move_sources",
                                                   "always_replace_texture_paths", "always_replace_material")}
    send_options.update({"outputs": list(CHARACTER_OUTPUTS[kind]),
                         "character_name": character_name(root, options["character_name"]),
                         "max_influences": 8 if int(options["max_influences"]) > 4 else 4,
                         "face_plus_y": bool(options["face_plus_y"]),
                         "rename_profile": options["rename_profile"]})
    if options["reference_chr"]:
        send_options["reference_chr"] = options["reference_chr"]
    timings["pack_ms"] = (time.perf_counter() - clicked) * 1000.0 - timings["read_ms"]
    summary = {"ok": True, "character_name": send_options["character_name"], "objects": [prop.name for prop in objects],
               "bones": len(skeleton["bones"]), "warnings": warnings, "skin": {prop.name: prop.skin for prop in objects},
               "timings": timings}
    if options["write_debug_package"] and not package_path:
        folder = rt.maxFilePath or os.environ.get("TEMP", ".")
        package_path = os.path.join(folder, send_options["character_name"] + ".bridgeexport")
    if package_path:
        # A package is replayed by rc.exe directly, so it carries the destination the live route would use.
        from bridge_export_core import targets
        target = targets.resolve()
        package_options = dict(send_options, target_folder=target["destination"] or targets.DEFAULT_DESTINATION)
        if target["assets"]:
            package_options["assets_root"] = target["assets"]
        write_debug_package(package_path, objects, package_options, timings, cmd="send_character",
                            extra={"skeleton": skeleton})
        log("Debug package written: " + package_path)
        summary["package"] = package_path
    if not deliver:
        return summary
    reply = delivery.deliver_character(objects, skeleton, send_options, timings, log)
    reply["timings"]["click_to_visible_ms"] = (time.perf_counter() - clicked) * 1000.0
    reply["dcc"] = summary
    for result in reply.get("results", []):
        for warning in result.get("warnings", []):
            log("%s: %s" % (result.get("name"), warning))
    if reply.get("ok"):
        log("Saved %s in %.0f ms." % (", ".join(os.path.basename(path) for result in reply.get("results", [])
                                               for path in result.get("files", [])) or "nothing",
                                     reply["timings"]["click_to_visible_ms"]))
    else:
        log("Export failed: %s" % (reply.get("errors") or [r.get("error") for r in reply.get("results", []) if not r.get("ok")]))
    return reply


# Code Modification - Bridge Export Tool LODs: "Add LODs to sent model" builds LODs for a model that was already sent,
# so the tool keeps, for this Max session, the .cgf each sent object produced. Keyed by the object's guid user property
# (survives renames) and by its asset name; nothing is written to the scene.
_sent_models = {}


def _asset_key(name):
    return "".join(character if character.isalnum() else "_" for character in str(name).lower())


def _remember_sent(props, reply):
    written = {}
    for result in reply.get("results", []):
        if result.get("ok") and result.get("cgf"):
            written[_asset_key(result.get("name", ""))] = result["cgf"]
    for key, cgf in written.items():
        _sent_models["name:" + key] = cgf
    for prop in props:
        # Only top objects become assets; children are parts inside their parent's .cgf.
        cgf = written.get(_asset_key(prop.name)) if prop.parent is None else None
        if cgf:
            _sent_models["guid:" + prop.guid] = cgf


def sent_model(node):
    """Absolute .cgf of the node's last send in this session, or None."""
    guid = rt.getUserProp(node, reader_max.GUID_KEY)
    if guid and ("guid:%s" % guid) in _sent_models:
        return _sent_models["guid:%s" % guid]
    return _sent_models.get("name:" + _asset_key(node.name))


def add_lods_to_sent(nodes, settings=None):
    """Builds LODs for the last sent model of each selected top object with the LODs group's current levels.
    Live: the open Sandbox queues the job now (follow it with lod_status()). No Sandbox: a pending job is written and
    the LODs are built the next time Sandbox opens the project. Returns [(name, reply)]."""
    from bridge_export_core import offline, targets
    from bridge_export_core.protocol import BridgeClient
    settings = organize.load_settings() if settings is None else settings
    # The button works with Generate LODs off too: that checkbox only decides whether sends carry LODs.
    block = lods.to_options(dict(settings, lods_enabled=True))["lods"]
    errors = [error for row in lods.validate(block["levels"]) for error in row["errors"]]
    if errors:
        raise RuntimeError("LODs: %s" % errors[0])
    tops = [node for node, top in reader_max.expand_hierarchy(nodes, False) if node == top]
    if not tops:
        raise RuntimeError("Select a sent mesh object.")
    target = targets.resolve()
    replies = []
    for node in tops:
        name = str(node.name)
        cgf = sent_model(node)
        if not cgf:
            replies.append((name, {"ok": False, "state": "failed",
                                   "error": "not sent in this session; send it first."}))
            continue
        if target["server"]:
            with BridgeClient(target["server"]["pipe"]) as client:
                reply = client.add_lods(cgf, block)
        else:
            queued = offline._queue_lod_jobs([{"ok": True, "cgf": cgf, "name": name}], {"lods": block}, target["assets"])
            reply = {"ok": bool(queued), "state": "pending" if queued else "failed",
                     "error": "" if queued else "the sent model %s no longer exists." % cgf}
        replies.append((name, reply))
        log("%s: %s" % (name, lods.reply_summary(reply)))
    return replies


def lod_status():
    """The open Sandbox's LOD job state (BridgeClient.lod_status), or None without a Sandbox."""
    from bridge_export_core import targets
    from bridge_export_core.protocol import BridgeClient
    target = targets.resolve()
    if not target["server"]:
        return None
    with BridgeClient(target["server"]["pipe"]) as client:
        return client.lod_status()
# End of Code Modification - Bridge Export Tool LODs


def find_textures(nodes, folder):
    """Links textures from a folder to the materials of the given nodes (Find Textures)."""
    count = reader_max.link_textures_to_nodes(nodes, folder, log)
    log("Find Textures: %d slot(s) linked." % count)
    return count


def show_window():
    from . import ui_max
    return ui_max.show()
