# Copyright 2026 Mazabodo. Custom addition to CRYENGINE 5.7.1, shared with the CRYENGINE community.
# Anyone interested is welcome to use and improve it.

"""Level organization shared by the Blender and 3ds Max tools.

Sent props go to 'Bridge Export Tool' > '<source>_DD-MM-YYYY_HH-MM' > props in the Sandbox. The source is the folder
the scene file lives in (the model pack) or, for an unsaved scene, the scene/project name. One batch name is kept per
source for the whole DCC session, so many sends from the same folder land in the same layer.
The Level organization and Collision options are stored per user so both DCCs and later sessions share them.
"""

import datetime
import json
import os
import re

DEFAULTS = {"organize_layers": True, "batch_layer_override": "",
            "collision_mode": "convex", "collision_mode_chosen": False, "collision_resolution": 50, "collision_max_boxes": 32, "collision_quality": "medium",
            "include_children": True, "max_window_geometry": "",
            "project_file": "", "engine_root": "", "destination_folder": "Objects/_temp",
            # Remembered export projects (projects.py): [{cryproject, engine_root, destination}], most recent first.
            "projects": [],
            # LODs (see lods.py): off by default; lods_levels holds the rows edited by hand under the Custom preset.
            "lods_enabled": False, "lods_preset": "prop", "lods_count": 3, "lods_levels": [], "lods_lod_ratio": 100}

# Collision modes, in UI order: (key, label, description). The Sandbox plugin builds the proxies from the
# mesh it receives, so both DCCs only send the choice.
COLLISION_MODES = (
    ("render_mesh", "Use model as collision", "The render mesh itself; simplified only when over e_PhysProxyTriLimit"),
    ("voxel", "Voxel + decimation", "Closed mesh rebuilt from the voxelized volume and simplified (keeps bowls and holes)"),
    ("boxes", "Boxes, spheres and capsules", "Primitives fitted to the voxelized volume; small ones merged, up to Max pieces"),
    ("convex", "Convex hulls", "Convex pieces, split where the model is hollow or concave, up to Max pieces"),
    ("bounding_box", "Bounding box", "One box around each object"),
    ("none", "No collision", "Render only; nothing collides"),
)

COLLISION_QUALITIES = (("low", "Low", "Fewest pieces and triangles, loosest fit"),
                       ("medium", "Medium", "Balanced"),
                       ("high", "High", "Tightest fit, more pieces and triangles"),
                       ("custom", "Custom", "Use the values set by hand below"))

_VOXEL_MODES = ("voxel", "boxes", "convex")
# Hand-set collision fields, in UI order: (stored key, label, kind, min, max, tooltip, modes it applies to, key sent to
# the Sandbox plugin). A Quality preset fills them all; editing any of them switches Quality to Custom.
COLLISION_FIELDS = (
    ("collision_resolution", "Voxel resolution", "int", 10, 200,
     "Voxels along the longest side of each object. Ignored when Voxel size is above 0.", _VOXEL_MODES, "resolution"),
    ("collision_voxel_size", "Voxel size (m)", "float", 0.0, 5.0,
     "Size of one voxel in metres. 0 uses Voxel resolution instead.", _VOXEL_MODES, "voxel_size"),
    ("collision_target_triangles", "Target triangles", "int", 20, 10000,
     "Triangles of the simplified collision mesh after voxelizing (also capped by e_PhysProxyTriLimit).", ("voxel",), "target_triangles"),
    ("collision_keep_percent", "Keep percent", "float", 0.0, 100.0,
     "Above 0: keep this percent of the voxel mesh triangles (the lower of this and Target triangles wins).", ("voxel",), "keep_percent"),
    ("collision_box_fill", "Box fill tolerance", "float", 0.3, 1.0,
     "A box grows over a new layer only when at least this share of the layer is solid. Lower gives bigger, looser boxes.", ("boxes",), "box_fill"),
    ("collision_box_coverage", "Coverage target", "float", 0.3, 1.0,
     "Stop adding pieces once this share of the model volume is covered.", ("boxes",), "box_coverage"),
    ("collision_box_min_piece", "Min piece size (%)", "float", 0.0, 50.0,
     "A new piece must add at least this percent of the model volume; smaller details are left out.", ("boxes",), "box_min_piece"),
    ("collision_box_merge", "Merge boxes", "bool", 0, 1,
     "Merge two boxes when the box around both is still as solid as Box fill tolerance.", ("boxes",), "box_merge"),
    ("collision_box_round_shapes", "Use spheres and capsules", "bool", 0, 1,
     "Also try a sphere or a capsule for each region and keep whichever fits best.", ("boxes",), "box_round_shapes"),
    ("collision_max_boxes", "Max pieces", "int", 1, 128,
     "Most boxes, spheres and capsules per object.", ("boxes",), "max_boxes"),
    ("collision_convex_max_hulls", "Max hulls", "int", 1, 128,
     "Most convex hulls per object.", ("convex",), "convex_max_hulls"),
    ("collision_convex_concavity", "Concavity tolerance", "float", 0.01, 0.95,
     "Keep splitting a hull while more than this share of it is empty space. Lower gives a tighter fit with more hulls.", ("convex",), "convex_concavity"),
    ("collision_convex_min_hull", "Min hull size (%)", "float", 0.0, 50.0,
     "Never split off a hull that holds less than this percent of the model volume.", ("convex",), "convex_min_hull"),
)

QUALITY_PRESETS = {
    "low": {"collision_resolution": 30, "collision_voxel_size": 0.0, "collision_target_triangles": 400, "collision_keep_percent": 0.0,
            "collision_box_fill": 0.80, "collision_box_coverage": 0.85, "collision_box_min_piece": 1.0, "collision_box_merge": True,
            "collision_box_round_shapes": True, "collision_max_boxes": 16, "collision_convex_max_hulls": 8,
            "collision_convex_concavity": 0.30, "collision_convex_min_hull": 2.0},
    "medium": {"collision_resolution": 50, "collision_voxel_size": 0.0, "collision_target_triangles": 1200, "collision_keep_percent": 0.0,
               "collision_box_fill": 0.88, "collision_box_coverage": 0.92, "collision_box_min_piece": 0.2, "collision_box_merge": True,
               "collision_box_round_shapes": True, "collision_max_boxes": 32, "collision_convex_max_hulls": 32,
               "collision_convex_concavity": 0.15, "collision_convex_min_hull": 0.5},
    "high": {"collision_resolution": 80, "collision_voxel_size": 0.0, "collision_target_triangles": 3000, "collision_keep_percent": 0.0,
             "collision_box_fill": 0.94, "collision_box_coverage": 0.96, "collision_box_min_piece": 0.1, "collision_box_merge": True,
             "collision_box_round_shapes": True, "collision_max_boxes": 64, "collision_convex_max_hulls": 64,
             "collision_convex_concavity": 0.08, "collision_convex_min_hull": 0.2},
}
DEFAULTS.update(QUALITY_PRESETS["medium"])


def collision_values(settings=None):
    """Effective hand-set fields: the preset's values, or the stored ones under Custom."""
    settings = settings or load_settings()
    quality = settings.get("collision_quality", "medium")
    if quality in QUALITY_PRESETS:
        return dict(QUALITY_PRESETS[quality])
    return {field[0]: settings.get(field[0], DEFAULTS[field[0]]) for field in COLLISION_FIELDS}


def set_collision_quality(quality):
    settings = load_settings()
    settings["collision_quality"] = quality
    if quality in QUALITY_PRESETS:
        settings.update(QUALITY_PRESETS[quality])
    save_settings(settings)


def set_collision_field(key, value):
    """Editing a field keeps the other values as shown and switches Quality to Custom."""
    settings = load_settings()
    settings.update(collision_values(settings))
    settings["collision_quality"] = "custom"
    settings[key] = value
    save_settings(settings)

_batches = {}


def _settings_path():
    return os.path.join(os.environ.get("APPDATA", os.path.expanduser("~")), "BridgeExportTool", "settings.json")


def load_settings():
    settings = dict(DEFAULTS)
    try:
        with open(_settings_path(), "r", encoding="utf-8") as handle:
            stored = json.load(handle)
        settings.update({key: stored[key] for key in DEFAULTS if key in stored})
    except (OSError, ValueError):
        pass
    # Convex hulls became the default collision (user, 2026-12-16). Earlier versions saved the old default with every
    # other setting, so a stored mode counts only once the user picked it (collision_mode_chosen).
    if not settings.get("collision_mode_chosen"):
        settings["collision_mode"] = DEFAULTS["collision_mode"]
    return settings


def set_collision_mode(mode):
    settings = load_settings()
    settings["collision_mode"] = mode
    settings["collision_mode_chosen"] = True
    save_settings(settings)


def save_settings(settings):
    # The selected project's list entry follows its Engine root and Destination fields, whichever UI changed them.
    from . import projects
    projects.sync_current(settings)
    path = _settings_path()
    os.makedirs(os.path.dirname(path), exist_ok=True)
    with open(path, "w", encoding="utf-8") as handle:
        json.dump({key: settings.get(key, DEFAULTS[key]) for key in DEFAULTS}, handle, indent=1)


def sanitize(name):
    """Letters, digits, '_' and '-' only: layer names end up in file names and layer paths."""
    name = re.sub(r"[^A-Za-z0-9_\-]+", "_", name.strip())
    return re.sub(r"_+", "_", name).strip("_") or "Untitled"


def character_file_name(text):
    """Character name as used for the .chr / .cdf and their folder, same in both DCCs: ASCII letters, digits and
    underscores only (accented and other non-Latin letters are not handled reliably by the engine's file paths and
    the .cdf references). Empty when nothing usable is left."""
    return re.sub(r"_+", "_", re.sub(r"[^A-Za-z0-9_]", "_", (text or "").strip())).strip("_")


def source_name(scene_path, scene_name):
    """Folder holding the scene file, or the scene/project name when the scene was never saved."""
    if scene_path:
        folder = os.path.basename(os.path.dirname(os.path.abspath(scene_path)))
        if folder:
            return folder
        return os.path.splitext(os.path.basename(scene_path))[0]
    return scene_name or "Untitled"


def batch_layer(scene_path, scene_name, override="", now=None):
    """Name of the batch layer for this send: the override when given, else '<source>_DD-MM-YYYY_HH-MM'."""
    if override and override.strip():
        return sanitize(override)
    source = sanitize(source_name(scene_path, scene_name))
    if source not in _batches:
        stamp = (now or datetime.datetime.now()).strftime("%d-%m-%Y_%H-%M")
        _batches[source] = "%s_%s" % (source, stamp)
    return _batches[source]


def layer_options(scene_path, scene_name, settings=None):
    """The two option keys the Sandbox plugin reads."""
    settings = settings or load_settings()
    if not settings.get("organize_layers", True):
        return {"organize_layers": False, "batch_layer": ""}
    return {"organize_layers": True,
            "batch_layer": batch_layer(scene_path, scene_name, settings.get("batch_layer_override", ""))}


def collision_options(settings=None):
    """The collision keys the Sandbox plugin reads; every object and every child gets its own collision."""
    settings = settings or load_settings()
    mode = settings.get("collision_mode", DEFAULTS["collision_mode"])
    if mode not in [key for key, _label, _description in COLLISION_MODES]:
        mode = DEFAULTS["collision_mode"]
    collision = {"mode": mode, "quality": settings.get("collision_quality", "medium")}
    values = collision_values(settings)
    for key, _label, kind, low, high, _tooltip, _modes, sent in COLLISION_FIELDS:
        value = values[key]
        collision[sent] = bool(value) if kind == "bool" else int(max(low, min(high, value))) if kind == "int" else float(max(low, min(high, value)))
    return {"collision": collision}