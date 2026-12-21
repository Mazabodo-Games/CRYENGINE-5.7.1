# Copyright 2026 Mazabodo. Custom addition to CRYENGINE 5.7.1, shared with the CRYENGINE community.
# Anyone interested is welcome to use and improve it.

"""Character Scene Fix for Blender: turns the whole rig, moves its root to the origin, adds a root above a pelvis top
bone and makes the current pose the bind (rest) pose, keeping vertex groups and shape keys working.

Unlike the export, this changes the scene, so a copy of the .blend is saved first (bridge_export_core.character_fix
names it). Labels, tooltips, defaults and the root / facing decisions are shared with 3ds Max through that module.
"""

import datetime
import os

import bpy
import numpy as np
from mathutils import Matrix

from bridge_export_core import character_fix

from . import reader

# True while the backup copy is written: save handlers (Update on Scene Save) must not treat it as a user save.
SAVING_BACKUP = False
FIX_REPORT = []  # lines of the last fix, shown in the Characters tab
MOVE_TOLERANCE = 1e-5
POSE_TOLERANCE = 1e-5


# ---------------------------------------------------------------------------------------------
# Scene backup


def save_backup():
    """Saves a copy of the current .blend (the open file keeps its path and stays unsaved). A never-saved scene is
    copied next to the tool settings folder. Returns the backup path."""
    global SAVING_BACKUP
    now = datetime.datetime.now()
    if bpy.data.filepath:
        path = character_fix.backup_name(bpy.data.filepath, now)
    else:
        folder = character_fix.unsaved_backup_folder()
        os.makedirs(folder, exist_ok=True)
        path = character_fix.backup_name(os.path.join(folder, "untitled.blend"), now)
    SAVING_BACKUP = True
    try:
        bpy.ops.wm.save_as_mainfile(filepath=path, copy=True, check_existing=False)
    finally:
        SAVING_BACKUP = False
    if not os.path.isfile(path):
        raise RuntimeError("The backup copy was not written: %s" % path)
    return path


# ---------------------------------------------------------------------------------------------
# Rig discovery


def _armature_modifiers(obj, armature):
    return [m for m in obj.modifiers if m.type == "ARMATURE" and m.object == armature]


def rig_parts(armature, scene):
    """(skinned meshes, meshes whose Armature modifier was deleted, helpers). A deleted modifier leaves the vertex
    groups (the weights) on the mesh; such meshes are found as children of the armature with groups named after its
    bones. Helpers are every other object below the armature (empties, props on bones, cameras...)."""
    bone_names = set(bone.name for bone in armature.data.bones)
    skinned = [obj for obj in scene.objects if obj.type == "MESH" and _armature_modifiers(obj, armature)]
    descendants = list(armature.children_recursive)
    orphaned = [obj for obj in descendants if obj.type == "MESH" and obj not in skinned
                and any(group.name in bone_names for group in obj.vertex_groups)]
    meshes = skinned + orphaned
    helpers = [obj for obj in descendants if obj not in meshes]
    return skinned, orphaned, helpers


def top_bones(armature):
    return [bone for bone in armature.data.bones if bone.parent is None]


def _depth(obj):
    depth = 0
    while obj.parent is not None:
        depth += 1
        obj = obj.parent
    return depth


# ---------------------------------------------------------------------------------------------
# Whole-rig transform


def _action_curves(action):
    """F-curves of an action: slotted actions keep them in channel bags (layers > strips), older ones on the
    action itself."""
    curves = []
    for layer in getattr(action, "layers", []):
        for strip in layer.strips:
            for bag in getattr(strip, "channelbags", []):
                curves.extend(bag.fcurves)
    if not curves and hasattr(action, "fcurves"):
        curves.extend(action.fcurves)
    return curves


OBJECT_TRANSFORM_PATHS = ("location", "rotation_euler", "rotation_quaternion", "rotation_axis_angle", "scale",
                          "delta_location", "delta_rotation_euler", "delta_rotation_quaternion", "delta_scale")


def _object_transform_curves(obj):
    """(channel bag or action, curves) holding keys on the object's own transform, only in the slot the object uses,
    so other objects sharing the action keep theirs."""
    data = obj.animation_data
    action = data.action if data is not None else None
    if action is None:
        return []
    found = []
    slot = getattr(data, "action_slot", None)
    for layer in getattr(action, "layers", []):
        for strip in layer.strips:
            bag = strip.channelbag(slot) if slot is not None and hasattr(strip, "channelbag") else None
            if bag is not None:
                found.append((bag, [c for c in bag.fcurves if c.data_path in OBJECT_TRANSFORM_PATHS]))
    if not found and hasattr(action, "fcurves"):
        found.append((action, [c for c in action.fcurves if c.data_path in OBJECT_TRANSFORM_PATHS]))
    return found


def _remove_object_transform_keys(obj, warnings):
    """The fix bakes the object transform into the bones / vertices; keys on that transform would put it back at
    the next evaluation and apply it twice (an imported FBX keys the armature's 0.01 scale)."""
    removed, animated = 0, False
    for owner, curves in _object_transform_curves(obj):
        for curve in curves:
            values = set(round(point.co.y, 6) for point in curve.keyframe_points)
            animated = animated or len(values) > 1
            owner.fcurves.remove(curve)
            removed += 1
    if removed:
        warnings.append("%s: removed %d key curve(s) on its object transform (now baked into the rig)%s." % (
            obj.name, removed, "; they were animated, so that object motion is gone" if animated else ""))


def _uniform_scale(matrix):
    scales = matrix.to_scale()
    return (abs(scales[0]) + abs(scales[1]) + abs(scales[2])) / 3.0, max(scales) - min(scales)


def transform_rig(context, armature, meshes, helpers, transform, warnings):
    """Applies `transform` (world 4x4, about the world origin) to the rig and bakes the object transforms into the
    data: the armature and the skinned meshes end with identity transforms (the bones and vertices carry the world
    placement), so the export, the engine and later fixes see one frame. Hierarchy is kept; helpers keep their
    object transforms and are moved with the rig."""
    view_layer = context.view_layer
    view_layer.update()
    worlds = {obj.name: obj.matrix_world.copy() for obj in [armature] + meshes + helpers}

    # Shared data would be changed for other objects too; each rig part gets its own copy first.
    if armature.data.users > 1:
        armature.data = armature.data.copy()
        warnings.append("%s shared its armature data; it now has its own copy." % armature.name)
    for obj in [armature] + meshes:
        _remove_object_transform_keys(obj, warnings)
    for obj in meshes:
        if obj.data.users > 1:
            obj.data = obj.data.copy()
            warnings.append("%s shared its mesh data; it now has its own copy." % obj.name)

    bake = transform @ worlds[armature.name]
    scale, spread = _uniform_scale(bake)
    if spread > 1e-4 * max(scale, 1e-9):
        warnings.append("%s has a non-uniform scale; posed bones may not match exactly after the fix." % armature.name)
    armature.data.transform(bake)
    # Pose locations are in bone units, which the baked scale changes (a centimetre rig becomes metres). The keys
    # of the armature's action are scaled too, else the next frame change puts the old values back (an imported
    # FBX always carries an action, and its hips location keys would throw the character 100 times too far).
    if abs(scale - 1.0) > 1e-6:
        for pose_bone in armature.pose.bones:
            pose_bone.location = pose_bone.location * scale
        action = armature.animation_data.action if armature.animation_data is not None else None
        if action is not None:
            if action.users - (1 if action.use_fake_user else 0) > 1:
                warnings.append("Action %s is shared; its bone location keys were scaled for every user." % action.name)
            for curve in _action_curves(action):
                if curve.data_path.startswith("pose.bones[") and curve.data_path.endswith(".location"):
                    for point in curve.keyframe_points:
                        point.co.y *= scale
                        point.handle_left.y *= scale
                        point.handle_right.y *= scale
                    curve.update()
    armature.matrix_world = Matrix.Identity(4)
    view_layer.update()

    for obj in meshes:
        full = transform @ worlds[obj.name]
        # shape_keys=True moves every shape key with the base mesh, so their deltas turn with the character.
        obj.data.transform(full, shape_keys=True)
        if full.determinant() < 0.0:
            obj.data.flip_normals()
        obj.data.update()
    view_layer.update()
    for obj in sorted(meshes, key=_depth):
        obj.matrix_world = Matrix.Identity(4)
        view_layer.update()
    # Parents first, so each helper's new world matrix is solved against its parent's final placement.
    for obj in sorted(helpers, key=_depth):
        obj.matrix_world = transform @ worlds[obj.name]
        view_layer.update()


# ---------------------------------------------------------------------------------------------
# Mode helpers (the fix runs from the panel in any mode)


def _set_mode(context, obj, mode):
    view_layer = context.view_layer
    if context.mode != "OBJECT" and context.object is not None:
        bpy.ops.object.mode_set(mode="OBJECT")
    for selected in list(context.selected_objects):
        selected.select_set(False)
    view_layer.objects.active = obj
    obj.select_set(True)
    if mode != "OBJECT":
        bpy.ops.object.mode_set(mode=mode)


# ---------------------------------------------------------------------------------------------
# Root


def _root_head(armature, use_pose):
    tops = top_bones(armature)
    if not tops:
        return None, None
    top = tops[0]
    if use_pose:
        head = armature.matrix_world @ armature.pose.bones[top.name].head
    else:
        head = armature.matrix_world @ top.head_local
    return top, head


def create_root(context, armature, rename_profile, changes, warnings):
    """Adds a root bone at the origin (identity orientation: head at 0,0,0, pointing +Y, no roll) above a pelvis top
    bone. The pelvis keeps its rest placement, so skinning and the pose are unchanged."""
    tops = top_bones(armature)
    if len(tops) != 1:
        if len(tops) > 1:
            warnings.append("%d top bones: no root was created; the export adds one identity root above them."
                            % len(tops))
        return
    top = tops[0]
    if not character_fix.is_pelvis_name(top.name):
        return
    name = character_fix.root_name_for(top.name, rename_profile)
    if name in armature.data.bones:
        warnings.append("A bone named %s exists already; no root was created." % name)
        return
    unit = context.scene.unit_settings.scale_length or 1.0
    _set_mode(context, armature, "EDIT")
    try:
        edit_bones = armature.data.edit_bones
        root = edit_bones.new(name)
        root.head = (0.0, 0.0, 0.0)
        root.tail = (0.0, 0.1 / unit, 0.0)
        root.roll = 0.0
        root.use_deform = False
        pelvis = edit_bones[top.name]
        pelvis.use_connect = False
        pelvis.parent = root
    finally:
        bpy.ops.object.mode_set(mode="OBJECT")
    changes.append("Created root bone %s at 0,0,0 (identity) and parented %s under it." % (name, top.name))


def _lowest_shown_z(context, meshes):
    """Lowest world z of the meshes as shown (modifiers and pose evaluated), or None without vertices. The bones alone
    do not say where the feet are: the deformed shape does, and it is what the bind pose bake keeps."""
    context.view_layer.update()
    depsgraph = context.evaluated_depsgraph_get()
    lowest = None
    for obj in meshes:
        evaluated = obj.evaluated_get(depsgraph)
        mesh = evaluated.to_mesh()
        try:
            count = len(mesh.vertices)
            if not count:
                continue
            coordinates = np.empty(count * 3, dtype=np.float32)
            mesh.vertices.foreach_get("co", coordinates)
            world = np.array(evaluated.matrix_world, dtype=np.float64)
            heights = coordinates.reshape(-1, 3).astype(np.float64) @ world[2, :3] + world[2, 3]
            low = float(heights.min())
            lowest = low if lowest is None else min(lowest, low)
        finally:
            evaluated.to_mesh_clear()
    return lowest


def move_root_to_origin(context, armature, meshes, helpers, use_pose, changes, warnings):
    """Moves the whole rig so the root is at the origin. A pelvis top bone cannot go to 0,0,0 (the character would
    sink to the waist), and keeping its old height leaves a rig authored lying down or off the ground floating after
    the turn: it moves over 0,0 and the whole rig goes up or down so the lowest shown point of its meshes is at z = 0."""
    top, head = _root_head(armature, use_pose)
    if top is None:
        return
    pelvis = character_fix.is_pelvis_name(top.name)
    ground = 0.0
    if pelvis:
        # Runs after the turn: the meshes already show the turned shape, and a translation does not change it.
        lowest = _lowest_shown_z(context, meshes)
        if lowest is not None:
            ground = -lowest
    offset = (-head.x, -head.y, ground if pelvis else -head.z)
    if max(abs(value) for value in offset) <= MOVE_TOLERANCE:
        return
    transform_rig(context, armature, meshes, helpers, Matrix.Translation(offset), warnings)
    if pelvis:
        changes.append("Moved the rig by (%.4f, %.4f, %.4f) so the pelvis %s is over 0,0 with the lowest point on "
                       "the ground." % (offset[0], offset[1], offset[2], top.name))
    else:
        changes.append("Moved the rig by (%.4f, %.4f, %.4f) so the root %s is at 0,0,0."
                       % (offset[0], offset[1], offset[2], top.name))


# ---------------------------------------------------------------------------------------------
# Bind pose


def _pose_differs(armature):
    for pose_bone in armature.pose.bones:
        difference = np.abs(np.array(pose_bone.matrix) - np.array(pose_bone.bone.matrix_local)).max()
        if difference > POSE_TOLERANCE:
            return True
    return False


def _deformed_coordinates(context, obj, armature, modifier, sources):
    """Armature deformation of absolute vertex coordinates, computed by Blender itself (linear or dual quaternion,
    envelopes...) on a temporary copy with only that Armature modifier. Each shape key goes through on its own, so
    shape keys are deformed consistently with the base mesh instead of being lost by 'Apply modifier'."""
    mesh = obj.data.copy()
    temp = bpy.data.objects.new("_BridgeSceneFixTemp", mesh)
    context.scene.collection.objects.link(temp)
    try:
        if mesh.shape_keys is not None:
            temp.shape_key_clear()
        # Vertex group weights live in the mesh; the names (in the same order) live on the object.
        for group in obj.vertex_groups:
            temp.vertex_groups.new(name=group.name)
        copy = temp.modifiers.new("Armature", "ARMATURE")
        copy.object = armature
        for attribute in ("use_deform_preserve_volume", "use_vertex_groups", "use_bone_envelopes",
                          "use_multi_modifier", "vertex_group", "invert_vertex_group"):
            setattr(copy, attribute, getattr(modifier, attribute))
        temp.matrix_world = obj.matrix_world
        results = []
        count = len(mesh.vertices)
        for coordinates in sources:
            mesh.vertices.foreach_set("co", coordinates)
            mesh.update()
            context.view_layer.update()
            depsgraph = context.evaluated_depsgraph_get()
            evaluated = temp.evaluated_get(depsgraph)
            result = evaluated.to_mesh()
            try:
                if len(result.vertices) != count:
                    raise RuntimeError("the Armature modifier changed the vertex count")
                out = np.empty(count * 3, dtype=np.float32)
                result.vertices.foreach_get("co", out)
            finally:
                evaluated.to_mesh_clear()
            results.append(out)
        return results
    finally:
        bpy.data.objects.remove(temp, do_unlink=True)
        bpy.data.meshes.remove(mesh)


def bake_bind_pose(context, armature, skinned, orphaned, changes, warnings):
    """Makes the current pose the rest pose. A mesh whose Armature modifier is shown takes the shape it shows now
    (base mesh and every shape key deformed alike); a mesh whose modifier is hidden, disabled or deleted keeps its
    shape and is bound to the bones where they stand. Vertex groups are never touched, so the weights stay equal.
    The modifier is re-enabled (or re-added) at the end, as in the 3ds Max fix."""
    data = armature.data
    rest_shown = data.pose_position == "REST"
    if rest_shown:
        # Nothing to bake, but hidden, disabled or deleted Armature modifiers below are still switched back on.
        warnings.append("%s shows the rest position; the shown pose is already the bind pose, nothing was baked."
                        % armature.name)
    posed = not rest_shown and _pose_differs(armature)
    baked = {}
    if posed:
        for obj in skinned:
            modifiers = _armature_modifiers(obj, armature)
            shown = [m for m in modifiers if m.show_viewport]
            if not shown:
                continue
            mesh = obj.data
            count = len(mesh.vertices)
            sources = []
            base = np.empty(count * 3, dtype=np.float32)
            mesh.vertices.foreach_get("co", base)
            sources.append(base)
            blocks = list(mesh.shape_keys.key_blocks) if mesh.shape_keys is not None else []
            for block in blocks:
                coordinates = np.empty(count * 3, dtype=np.float32)
                block.data.foreach_get("co", coordinates)
                sources.append(coordinates)
            try:
                results = _deformed_coordinates(context, obj, armature, shown[0], sources)
            except RuntimeError as error:
                warnings.append("%s: %s; its shape was not baked." % (obj.name, error))
                continue
            baked[obj.name] = (results, blocks)

        _set_mode(context, armature, "POSE")
        try:
            bpy.ops.pose.armature_apply(selected=False)
        finally:
            bpy.ops.object.mode_set(mode="OBJECT")
        changes.append("Applied the current pose of %s as its rest (bind) pose." % armature.name)
        action = armature.animation_data.action if armature.animation_data is not None else None
        if action is not None:
            # Keys are relative to the rest pose; keys that held the old pose now add to the new rest pose.
            warnings.append("Action %s still holds keys made for the old rest pose: on a frame change they are added "
                            "to the new bind pose. Unlink or re-key it before animating." % action.name)

        for name, (results, blocks) in baked.items():
            mesh = bpy.data.objects[name].data
            mesh.vertices.foreach_set("co", results[0])
            for block, coordinates in zip(blocks, results[1:]):
                block.data.foreach_set("co", coordinates)
            mesh.update()
            changes.append("%s: posed shape baked into the mesh%s." % (
                name, " and its %d shape keys" % (len(blocks) - 1) if len(blocks) > 1 else ""))

    for obj in skinned:
        for modifier in _armature_modifiers(obj, armature):
            if not (modifier.show_viewport and modifier.show_render):
                modifier.show_viewport = True
                modifier.show_render = True
                changes.append("%s: Armature modifier %s re-enabled." % (obj.name, modifier.name))
    for obj in orphaned:
        modifier = obj.modifiers.new("Armature", "ARMATURE")
        modifier.object = armature
        # The deformation comes first, as on an imported or freshly bound mesh.
        index = list(obj.modifiers).index(modifier)
        if index > 0:
            obj.modifiers.move(index, 0)
        changes.append("%s: Armature modifier re-added (its vertex groups kept the weights)." % obj.name)
    if not posed and not rest_shown:
        changes.append("%s: the pose equals the rest pose; the bind pose was already current." % armature.name)


# ---------------------------------------------------------------------------------------------
# Facing


def facing(armature):
    bones = [(bone.name, tuple(armature.matrix_world @ bone.head_local)) for bone in armature.data.bones]
    return character_fix.detect_facing(bones)


# ---------------------------------------------------------------------------------------------
# Entry point


def fix_character_scene(context, armature, options, rename_profile="NONE", settings=None):
    """Runs the checked fixes on the rig of `armature`. options: the character_fix.DEFAULTS keys. When `settings`
    (the add-on settings) is given, its Face +Y is set from the facing found after the fix. Returns a dict with
    backup, changes, warnings and the summary text; FIX_REPORT holds the summary lines."""
    if armature is None or armature.type != "ARMATURE":
        raise ValueError("Pick an armature (the skeleton) first.")
    options = character_fix.options_from(options)
    if context.mode != "OBJECT":
        bpy.ops.object.mode_set(mode="OBJECT")
    backup = save_backup()
    try:
        return _fix_after_backup(context, armature, options, rename_profile, settings, backup)
    except Exception as error:
        # The scene may be half changed. The operator still finishes (see SceneFixError) so Undo has a step to go
        # back to; the backup copy is the other way back.
        try:
            _set_mode(context, armature, "OBJECT")
        except Exception:
            pass
        raise SceneFixError("%s\nThe scene may be partly changed; use Undo or open the backup %s." % (error, backup))


class SceneFixError(RuntimeError):
    """A failure after the backup was saved: the scene may already be changed."""


def _fix_after_backup(context, armature, options, rename_profile, settings, backup):
    changes, warnings = [], []
    scene = context.scene
    skinned, orphaned, helpers = rig_parts(armature, scene)
    meshes = skinned + orphaned
    if orphaned:
        warnings.append("No Armature modifier on: %s." % ", ".join(obj.name for obj in orphaned))
    use_pose = bool(options["bake_bind_pose"]) and armature.data.pose_position == "POSE"

    angle = float(options["rotate_angle"]) if options["rotate"] else 0.0
    # Applying the object transforms first gives every later step one frame (armature at identity, metres).
    rotation = Matrix(character_fix.rotation_matrix(options["rotate_axis"], angle)).to_4x4()
    needs_apply = any(not _is_identity(obj.matrix_world) for obj in [armature] + meshes)
    if abs(angle % 360.0) > 1e-9 or needs_apply:
        transform_rig(context, armature, meshes, helpers, rotation, warnings)
        if abs(angle % 360.0) > 1e-9:
            changes.append("Rotated the rig %g degrees about world %s (bones, %d skinned mesh(es), %d helper(s))."
                           % (angle, options["rotate_axis"], len(meshes), len(helpers)))
        if needs_apply:
            changes.append("Applied the object transforms of %s and its meshes (they now have identity transforms)."
                           % armature.name)
    if options["move_root_to_origin"]:
        move_root_to_origin(context, armature, meshes, helpers, use_pose, changes, warnings)
    if options["add_root"]:
        create_root(context, armature, rename_profile, changes, warnings)
    if options["bake_bind_pose"]:
        bake_bind_pose(context, armature, skinned, orphaned, changes, warnings)
    elif orphaned:
        warnings.append("Bake as new bind pose is off: the meshes without Armature modifier were left unbound.")

    found = facing(armature)
    if found is not None:
        face_plus_y = character_fix.face_plus_y_for(found)
        if face_plus_y is None:
            warnings.append("The character faces %s; rotate it 90 degrees about Z so it faces -Y or +Y." % found)
        elif settings is not None:
            previous = settings.character_face_plus_y
            settings.character_face_plus_y = face_plus_y
            changes.append("The character faces %s: export option Face +Y %s%s." % (
                found, "on" if face_plus_y else "off", "" if previous == face_plus_y else " (was %s)" % (
                    "on" if previous else "off")))
    else:
        note = character_fix.face_plus_y_note(options)
        if note:
            warnings.append(note)

    _set_mode(context, armature, "OBJECT")
    summary = character_fix.format_summary(changes, backup, warnings)
    FIX_REPORT[:] = summary.split("\n")
    return {"backup": backup, "changes": changes, "warnings": warnings, "summary": summary, "facing": found}


def _is_identity(matrix):
    return float(np.abs(np.array(matrix) - np.identity(4)).max()) <= 1e-6
