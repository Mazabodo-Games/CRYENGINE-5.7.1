# Copyright 2026 Mazabodo. Custom addition to CRYENGINE 5.7.1, shared with the CRYENGINE community.
# Anyone interested is welcome to use and improve it.

"""Character Scene Fix: shared labels, tooltips, defaults and math for the 3ds Max and Blender Characters tabs.

The fix is optional and runs only when the user presses "Fix character scene". Unlike the export (which never
changes the scene), it edits the DCC scene: turns the whole rig, gives it a root at the origin and makes the current
pose the bind pose. A copy of the scene file is saved first, so every change can be undone by opening that copy.

Python 3.7 compatible, standard library only (both DCC Pythons import this file).
"""

import math
import os
import re

ROTATE_AXES = ("X", "Y", "Z")
ROTATE_ANGLES = (0, 90, 180, 270)

# Defaults are the safe choice: nothing turns unless asked. Root and bind pose fixes are on because they only make the
# scene match what the export expects (a root at the origin, a bind pose equal to what is shown).
DEFAULTS = {
    "rotate": False,
    "rotate_axis": "Z",
    "rotate_angle": 180.0,
    "add_root": True,
    "move_root_to_origin": True,
    "bake_bind_pose": True,
}

LABELS = {
    "group": "Character Scene Fix",
    "intro": "Optional. Changes the scene; a backup copy of the scene file is saved first.",
    "rotate": "Rotate character",
    "rotate_axis": "Axis",
    "rotate_angle": "Angle (degrees)",
    "add_root": "Add root bone when the top bone is the pelvis",
    "move_root_to_origin": "Move root to origin",
    "bake_bind_pose": "Bake current pose as new bind pose",
    "run": "Fix character scene",
    "summary_title": "Character Scene Fix",
}

TOOLTIPS = {
    "rotate": "Turns the whole character (root, bones, skinned meshes, helpers) around the world origin.\n"
              "Hierarchy, skin weights and morphs keep working.\n"
              "After turning the scene to face +Y, switch the export option Face +Y off.",
    "rotate_axis": "World axis to turn around",
    "rotate_angle": "0, 90, 180, 270 or any value in degrees",
    "add_root": "When the top bone is the pelvis or hips (no separate root), a root bone is created at the origin\n"
                "with identity orientation and the old top bone is linked under it.\n"
                "Bip01 rigs get a root named Bip01 (Bip001 rigs: Bip001), other rigs a root named Root.\n"
                "A Biped cannot be linked under a bone: its centre of mass stays the root.",
    "move_root_to_origin": "Moves the whole character so the root is at 0,0,0.\n"
                           "A pelvis or Biped centre of mass is moved over 0,0 and the character is put\n"
                           "on the ground (its lowest point at height 0).",
    "bake_bind_pose": "Makes the current pose the bind pose: each skinned mesh gets the shape it shows now,\n"
                      "an identity transform and a new skin binding with the same weights per vertex.\n"
                      "Works when the skin is hidden or disabled; morph targets are rebuilt in the new pose.",
    "run": "Saves a backup copy of the scene file next to it, then applies the options above",
    # Export option, not part of the fix: explains how it combines with a rotated scene.
    "face_plus_y": "Turns the character 180 degrees around Z at export (the engine looks down +Y).\n"
                   "After Fix character scene turned the scene to face +Y, it must be off;\n"
                   "the fix sets it from the facing it finds and lists it in its summary.",
}

# Names that mark a pelvis/hips top bone (a weighted bone at the top of the rig instead of a separate root).
_PELVIS_PATTERN = re.compile(r"(pelvis|hips?)$", re.IGNORECASE)
_BIP_PELVIS_PATTERN = re.compile(r"^(bip0*1)[ _]+pelvis$", re.IGNORECASE)


def options_from(values=None):
    """DEFAULTS updated with the given values; the angle is a float and the axis one of ROTATE_AXES."""
    options = dict(DEFAULTS)
    options.update(values or {})
    options["rotate_axis"] = str(options["rotate_axis"]).upper()
    if options["rotate_axis"] not in ROTATE_AXES:
        options["rotate_axis"] = DEFAULTS["rotate_axis"]
    options["rotate_angle"] = float(options["rotate_angle"])
    return options


def backup_name(path, now):
    """Backup copy next to the scene: <name>_backup_DD-MM-AAAA_HHMMSS<ext>. now is a datetime (or time.struct_time)."""
    folder, file_name = os.path.split(path)
    name, extension = os.path.splitext(file_name)
    stamp = "%02d-%02d-%04d_%02d%02d%02d" % (_part(now, "day"), _part(now, "month"), _part(now, "year"),
                                            _part(now, "hour"), _part(now, "minute"), _part(now, "second"))
    return os.path.join(folder, "%s_backup_%s%s" % (name, stamp, extension))


def _part(now, field):
    # datetime has .day; time.struct_time has .tm_mday and friends.
    if hasattr(now, field):
        return int(getattr(now, field))
    return int(getattr(now, {"day": "tm_mday", "month": "tm_mon", "year": "tm_year", "hour": "tm_hour",
                             "minute": "tm_min", "second": "tm_sec"}[field]))


def unsaved_backup_folder():
    """An unsaved scene has no folder; its backup goes beside the tool settings, where the summary says it is."""
    return os.path.join(os.environ.get("APPDATA", os.path.expanduser("~")), "BridgeExportTool", "SceneFixBackups")


def is_pelvis_name(name):
    """True for a top bone named like a pelvis or hips (Bip01 Pelvis, mixamorig:Hips, pelvis, CC_Base_Hip)."""
    short = re.split(r"[:|]", str(name))[-1].strip()
    return bool(_PELVIS_PATTERN.search(short))


def root_name_for(top_name, rename_profile="none"):
    """Name of the root created above a pelvis top bone. Bip01-style rigs keep their convention (Bip01 Pelvis gets
    Bip01, Bip001 Pelvis gets Bip001, which the Bip001 profile renames to Bip01); Mixamo rigs renamed to Bip01 get
    Bip01; everything else gets Root."""
    match = _BIP_PELVIS_PATTERN.match(str(top_name).strip())
    if match:
        return match.group(1)
    # Blender stores the profile keys in upper case (MIXAMO), 3ds Max in lower case.
    if str(rename_profile).lower() in ("bip001", "mixamo"):
        return "Bip01"
    return "Root"


def rotation_matrix(axis, degrees):
    """3x3 rotation (rows), counter-clockwise looking down the positive axis (right-handed, as both DCCs).
    Exact for multiples of 90 degrees, so a 180 turn leaves no 1e-16 residue in the scene."""
    quarter = float(degrees) / 90.0
    if abs(quarter - round(quarter)) < 1e-9:
        turns = int(round(quarter)) % 4
        c, s = (1.0, 0.0, -1.0, 0.0)[turns], (0.0, 1.0, 0.0, -1.0)[turns]
    else:
        radians = math.radians(float(degrees))
        c, s = math.cos(radians), math.sin(radians)
    axis = str(axis).upper()
    if axis == "X":
        return [[1.0, 0.0, 0.0], [0.0, c, -s], [0.0, s, c]]
    if axis == "Y":
        return [[c, 0.0, s], [0.0, 1.0, 0.0], [-s, 0.0, c]]
    return [[c, -s, 0.0], [s, c, 0.0], [0.0, 0.0, 1.0]]


def rotate_point(matrix, point):
    """Column-vector rotation: matrix * point."""
    return [sum(matrix[row][k] * point[k] for k in range(3)) for row in range(3)]


def face_plus_y_note(options):
    """Line for the summary: how the export option Face +Y relates to the rotation just applied."""
    if not options.get("rotate"):
        return ""
    angle = float(options["rotate_angle"]) % 360.0
    if options["rotate_axis"] == "Z" and abs(angle - 180.0) < 1e-6:
        return ("The character was turned 180 degrees around Z. If it faced -Y before, it now faces +Y: "
                "switch the export option Face +Y off, or it is turned back at export.")
    return ("The export option Face +Y turns the character another 180 degrees around Z at export; "
            "leave it on only if the character still faces -Y.")


def format_summary(changes, backup_path, warnings):
    """Text of the summary dialog and log: backup first, then what changed, then warnings."""
    lines = ["Backup: %s" % backup_path if backup_path else "Backup: not saved"]
    lines.extend("- " + change for change in changes)
    if not changes:
        lines.append("- Nothing needed changing.")
    lines.extend("Warning: " + warning for warning in warnings)
    return "\n".join(lines)


# Words of a bone name, also split at camelCase (mixamorig:LeftUpLeg -> mixamorig Left Up Leg, Bip01 L Thigh,
# CC_Base_L_Thigh, thigh.L), so the side token is found in every common naming style.
_NAME_TOKENS = re.compile(r"[A-Z]?[a-z]+|[A-Z]+(?![a-z])|\d+")
_SIDE_TOKENS = {"left": "L", "l": "L", "right": "R", "r": "R"}


def _side_key(name):
    """(side, name with the side token replaced) so the Left/Right copies of the same bone can be paired."""
    tokens = [token.lower() for token in _NAME_TOKENS.findall(str(name))]
    for index, token in enumerate(tokens):
        side = _SIDE_TOKENS.get(token)
        if side:
            return side, " ".join(tokens[:index] + ["#"] + tokens[index + 1:])
    return None, " ".join(tokens)


def detect_facing(bones):
    """Facing of a Z-up character from its left/right bone pairs: forward = (left - right) x up. Returns "+Y", "-Y",
    "+X", "-X", or None when no pair is found or the result is not close to an axis. bones: [(name, (x, y, z))].
    Used after a fix to decide the export's Face +Y, because only the scene shows which way the character looks."""
    lefts, rights = {}, {}
    for name, position in bones:
        side, key = _side_key(name)
        if side == "L":
            lefts[key] = position
        elif side == "R":
            rights[key] = position
    fx = fy = 0.0
    for key, left in lefts.items():
        right = rights.get(key)
        if right is None:
            continue
        dx, dy = left[0] - right[0], left[1] - right[1]
        # (dx, dy, dz) x (0, 0, 1) = (dy, -dx, 0)
        fx += dy
        fy -= dx
    length = math.hypot(fx, fy)
    if length < 1e-6:
        return None
    fx, fy = fx / length, fy / length
    if abs(fy) >= 0.7:
        return "+Y" if fy > 0 else "-Y"
    if abs(fx) >= 0.7:
        return "+X" if fx > 0 else "-X"
    return None


def face_plus_y_for(facing):
    """The export's Face +Y (a 180 degree turn about Z at export) that makes a character facing `facing` look down
    +Y, the engine's forward. None when Face +Y cannot fix it (a character facing X needs a 90 degree rotation)."""
    if facing == "-Y":
        return True
    if facing == "+Y":
        return False
    return None
