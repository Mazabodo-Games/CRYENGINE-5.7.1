# Copyright 2026 Mazabodo. Custom addition to CRYENGINE 5.7.1, shared with the CRYENGINE community.
# Anyone interested is welcome to use and improve it.

"""LOD settings shared by the Blender and 3ds Max tools, so both show the same labels, ranges, tooltips and presets.

The Sandbox plugin builds the LOD files (<name>_lod1.cgf .. <name>_lod5.cgf next to the sent .cgf) after the model
arrives, with the LOD Generator backends. With no Sandbox open the export writes a pending job
(%LOCALAPPDATA%/BridgeExportTool/pending/*.lodjob.json) and the LODs are built the next time Sandbox opens the project.

API for the DCC UI (Python 3.7, standard library only):

    PRESETS                    {"prop": {...}, "vegetation": {...}}; each {"label", "tooltip", "count", "levels": [level, ...]}
                               (levels for count 5; default_levels() trims them).
    PRESET_ORDER               ("prop", "vegetation", "custom") in UI order; PRESET_LABELS / PRESET_TOOLTIPS by key.
    METHODS                    ((key, label, tooltip), ...) in UI order: reduce, voxel, cross_planes, plane_cloud, impostor.
    METHOD_KEYS                the keys above.
    CARD_METHODS               methods allowed only on the last level.
    METHOD_AVAILABILITY        {key: {"status": "working"|"untested", "note": str}}.
    FIELDS                     {method: ((field, label, kind, min, max, tooltip), ...)}; kind "int", "float", "bool"
                               or "choice" (min holds the choices tuple, max is None).
    TOOLTIPS                   tooltips of the group controls: "group", "enabled", "preset", "count", "lod_ratio",
                               "distance", "add_lods", "replace_existing".
    MIN_COUNT, MAX_COUNT       1 and 5 (the engine stops at the first missing <name>_lodN file).
    default_level(method, lod) one level dict with the method's defaults.
    default_levels(preset, count)
                               level dicts for LOD1..count of a preset ("custom" starts from "prop").
    levels_for(settings)       the effective levels of the stored settings (preset values, or lods_levels under Custom).
    set_level_method(levels, index, method)
                               returns a copy with that row changed to the method's defaults (keeps its lod number).
    to_options(settings)       {"lods": {...}} for options, exactly what the plugin reads; {"lods": {"enabled": False}}
                               when off.
    validate(levels, offline)  one dict per row: {"lod", "method", "disabled_methods": {key: reason}, "warnings": [...],
                               "status": str, "errors": [...]}. A row with errors must not be sent.
    distance_label(lod, est_distance_m=None, lod_ratio=100)
                               the read-only "switches at" text for a row.
    reply_summary(result)      one line describing the "lods" entry of a send reply or of a lod_status job.

Stored settings (organize.DEFAULTS): lods_enabled, lods_preset, lods_count, lods_levels (custom rows), lods_lod_ratio.
Editing any field switches Preset to Custom (store the edited rows in lods_levels), like the collision presets.
"""

import copy

MIN_COUNT = 1
MAX_COUNT = 5

METHODS = (
    ("reduce", "Reduce",
     "Removes triangles from the model and keeps its material. Best for most props and plants."),
    ("voxel", "Voxel remesh",
     "Rebuilds a closed surface from the model's volume, reduces it and bakes its own textures. "
     "Good for messy or overlapping meshes."),
    ("cross_planes", "Cross planes",
     "Two or three textured planes crossing at the centre. Last LOD only. Cheapest; for far plants and poles."),
    ("plane_cloud", "Plane cloud",
     "Textured planes fitted around the model from several sides. Last LOD only. For trees and bushes far away."),
    ("impostor", "Impostor",
     "One camera-facing quad that shows a baked view of the model. Last LOD only. Needs a uniform scale on the "
     "placed object; the LOD Generator preview does not show it correctly, check it in the level."),
)
METHOD_KEYS = tuple(key for key, _label, _tooltip in METHODS)
METHOD_LABELS = dict((key, label) for key, label, _tooltip in METHODS)
METHOD_TOOLTIPS = dict((key, tooltip) for key, _label, tooltip in METHODS)
CARD_METHODS = ("cross_planes", "plane_cloud", "impostor")

# Tested state of each method in this engine build. "untested" methods stay selectable with a warning.
METHOD_AVAILABILITY = {
    "reduce": {"status": "working", "note": ""},
    "voxel": {"status": "working", "note": ""},
    "cross_planes": {"status": "working", "note": ""},
    "plane_cloud": {"status": "working", "note": ""},
    "impostor": {"status": "working", "note": "Needs a uniform scale; the LOD Generator preview is not reliable."},
}
UNTESTED_NOTE = "Untested: sphere coverage and more than one band have no recorded test yet."

SURFACES = ("auto", "solid", "shell")
COVERAGES = ("horizontal", "hemisphere", "sphere")
BANDS = (1, 2, 4, 8, 16)
TEXTURE_SIZES = (256, 512, 1024, 2048)
TARGETS = ("percent", "triangles")

# Per-method fields: (field, label, kind, min, max, tooltip). For kind "choice", min is the choices tuple.
FIELDS = {
    "reduce": (
        ("target", "Target", "choice", TARGETS, None, "Percent of the LOD0 triangles, or a triangle count."),
        ("percent", "Percent", "float", 1.0, 99.0, "Share of the LOD0 triangles to keep."),
        ("triangles", "Triangles", "int", 12, 1000000,
         "Triangles to keep. With e_LodsForceUse 0 the engine ignores LODs under e_LodMinTtris (300) triangles."),
        ("max_error", "Max error", "float", 0.001, 1.0,
         "Largest shape change allowed, relative to the model size. The target is not reached when it would exceed this."),
        ("protect_borders", "Protect borders", "bool", 0, 1,
         "Keep open edges (leaf cards, cloth borders) in place."),
        ("transfer_normals", "Transfer normals from LOD0", "bool", 0, 1,
         "Copy LOD0 shading normals onto the reduced mesh so it lights like the original."),
    ),
    "voxel": (
        ("percent", "Percent", "float", 1.0, 99.0, "Share of the LOD0 triangles to keep after the remesh."),
        ("resolution", "Resolution", "int", 32, 256, "Voxels along the longest side. Higher keeps more detail and takes longer."),
        ("surface", "Surface", "choice", SURFACES, None,
         "Auto picks per model; Solid fills closed volumes; Shell keeps thin open surfaces."),
        ("texture_resolution", "Texture size", "choice", TEXTURE_SIZES, None, "Size of the baked textures."),
    ),
    "cross_planes": (
        ("planes", "Planes", "int", 1, 3, "Number of planes crossing at the centre."),
        ("bands", "Bands", "choice", BANDS, None,
         "Horizontal strips trimmed to the silhouette (less transparent overdraw). More than 1 is untested."),
        ("texture_resolution", "Texture size", "choice", TEXTURE_SIZES, None, "Size of the baked texture atlas."),
    ),
    "plane_cloud": (
        ("planes", "Planes", "int", 3, 18, "Number of outward directions with a plane."),
        ("fidelity", "Fidelity", "float", 0.0, 1.0, "0 puts the planes through the centre, 1 on the visible surface."),
        ("bands", "Bands", "choice", BANDS, None,
         "Horizontal strips trimmed to the silhouette (less transparent overdraw). More than 1 is untested."),
        ("texture_resolution", "Texture size", "choice", TEXTURE_SIZES, None, "Size of the baked texture atlas."),
    ),
    "impostor": (
        ("columns", "Columns", "int", 4, 16, "Baked views per atlas row."),
        ("rows", "Rows", "int", 4, 16, "Rows of baked views (Horizontal coverage only)."),
        ("coverage", "Coverage", "choice", COVERAGES, None,
         "Horizontal: views around the model. Hemisphere: also from above. Sphere: from every side (untested)."),
        ("texture_resolution", "Texture size", "choice", TEXTURE_SIZES, None, "Size of the baked view atlas."),
    ),
}

TOOLTIPS = {
    "group": "Transition uses the global e_LodTransitionTime.",
    "enabled": "Build lower-detail versions (<name>_lod1..5.cgf) next to the sent .cgf. Runs in Sandbox after the model "
               "arrives; never changes the scene file.",
    "preset": "Fills every level below. Changing any value switches to Custom.",
    "count": "Number of extra levels. The engine supports up to 5 and stops at the first missing file.",
    "lod_ratio": "Per-object distance scale written on the placed object (higher = LODs switch farther). Asset files "
                 "cannot store per-level distances in this engine.",
    "distance": "Estimated distance at which the engine switches to this LOD, at the object's LodRatio.",
    "add_lods": "Build the LODs of the selected object's last sent model without sending it again.",
    "replace_existing": "Also replace <name>_lodN.cgf files the Bridge Export Tool did not write.",
    "offline": "Will be generated when Sandbox opens this project.",
}

_REDUCE = {"method": "reduce", "target": "percent", "percent": 50.0, "triangles": 0, "max_error": 0.02,
           "protect_borders": True, "transfer_normals": True}
_METHOD_DEFAULTS = {
    "reduce": _REDUCE,
    "voxel": {"method": "voxel", "percent": 50.0, "resolution": 96, "surface": "auto", "texture_resolution": 512},
    "cross_planes": {"method": "cross_planes", "planes": 2, "bands": 1, "texture_resolution": 512},
    "plane_cloud": {"method": "plane_cloud", "planes": 8, "fidelity": 0.5, "bands": 1, "texture_resolution": 1024},
    "impostor": {"method": "impostor", "columns": 8, "rows": 8, "coverage": "hemisphere", "texture_resolution": 2048},
}


def _reduce(percent, max_error, borders, normals):
    return dict(_REDUCE, percent=float(percent), max_error=max_error, protect_borders=borders, transfer_normals=normals)


PRESETS = {
    "prop": {
        "label": "Prop",
        "tooltip": "Three reductions that keep the material. Levels 4-5: a stronger reduction, then cross planes.",
        "count": 3,
        "levels": [
            _reduce(50, 0.05, True, True),
            _reduce(25, 0.10, True, True),
            _reduce(10, 0.20, True, True),
            _reduce(5, 0.30, False, True),
            {"method": "cross_planes", "planes": 2, "bands": 1, "texture_resolution": 512},
        ],
    },
    "vegetation": {
        "label": "Vegetation",
        "tooltip": "Reductions that keep leaf-card edges, then a plane cloud. With 5 levels: a 7% reduction, then cross planes.",
        "count": 4,
        "levels": [
            _reduce(60, 0.02, True, False),
            _reduce(35, 0.05, True, False),
            _reduce(15, 0.10, True, False),
            {"method": "plane_cloud", "planes": 8, "fidelity": 0.5, "bands": 1, "texture_resolution": 1024},
            {"method": "cross_planes", "planes": 3, "bands": 1, "texture_resolution": 512},
        ],
    },
}
PRESET_ORDER = ("prop", "vegetation", "custom")
PRESET_LABELS = {"prop": "Prop", "vegetation": "Vegetation", "custom": "Custom"}
PRESET_TOOLTIPS = {"prop": PRESETS["prop"]["tooltip"], "vegetation": PRESETS["vegetation"]["tooltip"],
                   "custom": "The values set by hand below."}


def _clamp_count(count):
    try:
        count = int(count)
    except (TypeError, ValueError):
        count = 3
    return max(MIN_COUNT, min(MAX_COUNT, count))


def default_level(method, lod=1):
    """One level with the method's defaults. A Reduce level halves the triangles per LOD by default."""
    level = copy.deepcopy(_METHOD_DEFAULTS.get(method, _REDUCE))
    if level["method"] in ("reduce", "voxel"):
        level["percent"] = round(max(1.0, 100.0 * 0.5 ** max(1, int(lod))), 2)
    return level


def default_levels(preset, count=None):
    """Levels LOD1..count of a preset (the first count rows of its table; "custom" starts from "prop")."""
    key = preset if preset in PRESETS else "prop"
    table = PRESETS[key]["levels"]
    count = _clamp_count(PRESETS[key]["count"] if count is None else count)
    levels = [copy.deepcopy(level) for level in table[:count]]
    if key == "vegetation" and count == 5:
        # Only the last LOD may be a card, so with a fifth level (cross planes) LOD4 becomes one more reduction.
        levels[3] = _reduce(7, 0.15, True, False)
    return levels


def _normalize(level, lod):
    """Fills missing keys with the method defaults and clamps values to the field ranges."""
    # A stored row that is not a dict (hand-edited or damaged settings) falls back to the defaults instead of raising.
    level = level if isinstance(level, dict) else {}
    method = level.get("method", "reduce")
    if method not in METHOD_KEYS:
        method = "reduce"
    result = default_level(method, lod)
    result.update({key: value for key, value in level.items() if key in result or key == "method"})
    result["method"] = method
    for field, _label, kind, low, high, _tooltip in FIELDS[method]:
        value = result.get(field)
        if kind == "choice":
            if value not in low:
                result[field] = default_level(method, lod).get(field, low[0])
        elif kind == "bool":
            result[field] = bool(value)
        elif field == "triangles" and result.get("target") != "triangles":
            # Unused with a percent target; sent as 0, as in the protocol examples.
            result[field] = 0
        elif kind == "int":
            try:
                result[field] = int(max(low, min(high, int(value))))
            except (TypeError, ValueError):
                result[field] = default_level(method, lod).get(field, low)
        else:
            try:
                result[field] = float(max(low, min(high, float(value))))
            except (TypeError, ValueError):
                result[field] = default_level(method, lod).get(field, low)
    if method == "reduce" and result.get("target") == "triangles":
        result["triangles"] = max(12, int(result.get("triangles") or 0))
    return result


def levels_for(settings):
    """The rows the UI shows and sends: the preset's levels, or the stored custom rows (padded with defaults)."""
    settings = settings or {}
    preset = settings.get("lods_preset", "prop")
    count = _clamp_count(settings.get("lods_count", 3))
    if preset in PRESETS:
        return default_levels(preset, count)
    stored = list(settings.get("lods_levels") or [])
    levels = []
    for index in range(count):
        level = stored[index] if index < len(stored) else default_level("reduce", index + 1)
        levels.append(_normalize(level, index + 1))
    return levels


def set_level_method(levels, index, method):
    """Copy of levels with row index switched to method (its defaults)."""
    levels = [copy.deepcopy(level) for level in levels]
    if 0 <= index < len(levels):
        levels[index] = default_level(method, index + 1)
    return levels


def to_options(settings):
    """The options["lods"] block the Sandbox plugin reads (see LodRequest.cpp). Off sends only enabled False, which
    leaves the plugin's output exactly as without LODs."""
    settings = settings or {}
    if not settings.get("lods_enabled", False):
        return {"lods": {"enabled": False}}
    levels = [_normalize(level, index + 1) for index, level in enumerate(levels_for(settings))]
    try:
        ratio = int(settings.get("lods_lod_ratio", 100))
    except (TypeError, ValueError):
        ratio = 100
    preset = settings.get("lods_preset", "prop")
    return {"lods": {
        "enabled": True,
        "preset": preset if preset in PRESET_ORDER else "custom",
        "count": len(levels),
        "lod_ratio": max(1, min(255, ratio)),
        "levels": levels,
    }}


def validate(levels, offline=False):
    """Per-row state for the UI. disabled_methods: methods the row's dropdown must disable, with the reason as tooltip.
    errors: problems that block sending (a card method that is not last). warnings: shown next to the row."""
    rows = []
    count = len(levels)
    previous_triangles = None
    for index, level in enumerate(levels):
        method = level.get("method", "reduce")
        last = index == count - 1
        disabled = {}
        if not last:
            for key in CARD_METHODS:
                disabled[key] = "Only the last LOD can be a card LOD."
        errors = []
        warnings = []
        if method in disabled:
            errors.append(disabled[method])
        if method not in METHOD_KEYS:
            errors.append("Unknown method %r." % method)
        note = METHOD_AVAILABILITY.get(method, {}).get("note", "")
        if note:
            warnings.append(note)
        if method in CARD_METHODS and int(level.get("bands", 1) or 1) > 1:
            warnings.append(UNTESTED_NOTE)
        if method == "impostor" and level.get("coverage") == "sphere":
            warnings.append(UNTESTED_NOTE)
        if method == "reduce" and level.get("target") == "triangles":
            triangles = int(level.get("triangles") or 0)
            if triangles < 300:
                warnings.append("Under 300 triangles the engine skips this LOD unless e_LodsForceUse is 1 (the default).")
            if previous_triangles is not None and triangles >= previous_triangles:
                warnings.append("The triangle target does not decrease from the level before.")
            previous_triangles = triangles
        status = TOOLTIPS["offline"] if offline else ""
        rows.append({"lod": index + 1, "method": method, "disabled_methods": disabled, "warnings": warnings,
                     "errors": errors, "status": status})
    return rows


def distance_label(lod, est_distance_m=None, lod_ratio=100):
    if est_distance_m is None:
        return "Switch distance shown after send"
    return "~ switches at %.0f m (LodRatio %d)" % (float(est_distance_m), int(lod_ratio))


def reply_summary(result):
    """One line for the "lods" entry of a send reply ({"state": "queued", ...}) or a lod_status job."""
    if not result:
        return ""
    state = result.get("state", "")
    if state == "queued":
        return "LODs queued (job %s); Sandbox builds them now." % result.get("job", "?")
    if state == "pending":
        return "LODs queued; they will be generated the next time Sandbox opens this project."
    if state == "done":
        levels = result.get("levels", [])
        return "LODs built: " + ", ".join("LOD%d %s %d tris" % (level.get("lod", 0), level.get("method", ""),
                                                                 level.get("triangles", 0)) for level in levels)
    if state == "skipped":
        return "LOD job skipped: %s" % result.get("error", "")
    return "LODs failed: %s" % result.get("error", "unknown error")
