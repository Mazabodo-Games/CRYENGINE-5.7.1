# Copyright 2026 Mazabodo. Custom addition to CRYENGINE 5.7.1, shared with the CRYENGINE community.
# Anyone interested is welcome to use and improve it.

"""Character Scene Fix for 3ds Max: turns the whole character, gives it a root at the origin and makes the current pose
the bind pose, so the Characters export gets an upright character with its root at 0,0,0.

Unlike the export, this changes the scene. A copy of the scene file is saved before anything changes
(bridge_export_core.character_fix.backup_name); the current file name stays the same.

Bind pose, per skinned mesh:
- Pose equal to the bind pose (the usual case, also right after a pure turn or move): the mesh node gets an identity
  transform and an XForm modifier directly below the Skin carries its old object transform. Base mesh, Morpher, its
  channels and every other modifier stay untouched; the morph deltas are applied in the old object space and then
  turned by the XForm, so they follow the rotation. The Skin itself is kept (weights, envelopes and settings intact)
  and re-reads its bind matrices through the Always Deform off/on reset.
- Pose different from the bind pose: the shown (skinned) shape becomes the new base mesh, each morph target is rebuilt
  from the skinned shape with only its channel at 100 (so the deltas follow the per-vertex skinning), the Morpher
  modifier and channel names stay, and a new Skin gets the same bones and the weights saved per vertex before the
  change. Unlike a plain collapse (which bakes the Morpher away), the morphs keep working.
"""

import datetime
import os

import pymxs
from pymxs import runtime as rt

from bridge_export_core import character_fix

from . import reader_max

# Largest distance (metres) between the skinned and the unskinned mesh that still counts as "pose equals bind pose".
_POSE_TOLERANCE_M = 0.0005

_MAXSCRIPT = r'''
global bridgeFixRecord
global bridgeFixSkinIndex
global bridgeFixMorphers
global bridgeFixChannels
global bridgeFixGetValues
global bridgeFixSetValues
global bridgeFixCapture
global bridgeFixWeights
global bridgeFixPoseDelta
global bridgeFixRebind
global bridgeFixRigid
global bridgeFixRebake
global bridgeFixSetBiped
global bridgeFixKeepChildren
global bridgeFixBoneWeighted
global bridgeFixRestoreChildren
global bridgeFixAboveOff
global bridgeFixAboveRestore

struct bridgeFixRecord (node, skinIndex = 0, vertexCount = 0, bones = #(), slots = #(), weights = #(), settings = #(),
                        enabled = true, enabledInViews = true, captured = false, reason = "")

fn bridgeFixSkinIndex o = (
    local found = 0
    for i = 1 to o.modifiers.count while found == 0 where classOf o.modifiers[i] == Skin do found = i
    found
)
-- Morphers below the Skin (all of them when there is no Skin): they feed the Skin, so they bake with it.
fn bridgeFixMorphers o skinIndex = (
    for i = (skinIndex + 1) to o.modifiers.count where classOf o.modifiers[i] == Morpher collect o.modifiers[i]
)
fn bridgeFixChannels m = (for i = 1 to 100 where (WM3_MC_HasData m i) collect i)
fn bridgeFixGetValues morphs = (
    for m in morphs collect (for i in (bridgeFixChannels m) collect #(i, WM3_MC_GetValue m i))
)
fn bridgeFixSetValues morphs values zero:false = (
    for k = 1 to morphs.count do for pair in values[k] do WM3_MC_SetValue morphs[k] pair[1] (if zero then 0.0 else pair[2])
)

-- Skin bones and the influences of every vertex, saved before the scene changes. skinOps only answers reliably for an
-- evaluated Skin, so a disabled or viewport-hidden Skin is switched on for the read; the old state is kept for the
-- summary. Bones are kept as nodes (names are not unique in Max), influences as indices into that bone list.
fn bridgeFixCapture o = (
    local rec = bridgeFixRecord node:o
    rec.skinIndex = bridgeFixSkinIndex o
    if rec.skinIndex == 0 do (rec.reason = "no Skin modifier"; return rec)
    local sk = o.modifiers[rec.skinIndex]
    rec.enabled = sk.enabled
    rec.enabledInViews = sk.enabledInViews
    sk.enabled = true
    sk.enabledInViews = true
    local nv = try (skinOps.GetNumberVertices sk) catch 0
    if nv == 0 do (
        -- Older builds answer only for the Skin shown in the Modify panel.
        if getCommandPanelTaskMode() != #modify do setCommandPanelTaskMode #modify
        select o
        modPanel.setCurrentObject sk
        nv = try (skinOps.GetNumberVertices sk) catch 0
    )
    local nb = skinOps.GetNumberBones sk
    rec.bones = for i = 1 to nb collect (
        local found = try (skinOps.GetBoneNode sk i) catch undefined
        if found == undefined do found = getNodeByName (skinOps.GetBoneName sk i 0)
        found
    )
    rec.vertexCount = nv
    rec.slots.count = nv
    rec.weights.count = nv
    for v = 1 to nv do (
        local k = skinOps.GetVertexWeightCount sk v
        rec.slots[v] = for j = 1 to k collect (skinOps.GetVertexWeightBoneID sk v j)
        rec.weights[v] = for j = 1 to k collect (skinOps.GetVertexWeight sk v j)
    )
    local names = #(#bone_Limit, #rigid_vertices, #rigid_handles, #ignoreBoneScale, #enableDQ, #clearZeroLimit,
                    #backTransform, #weightAllVertices)
    rec.settings = for n in names where isProperty sk n collect #(n, getProperty sk n)
    rec.captured = true
    rec
)

-- Influences as (bone name, weight) per vertex, for the before/after comparison of the test and the summary.
fn bridgeFixWeights o = (
    local i = bridgeFixSkinIndex o
    if i == 0 do return undefined
    local rec = bridgeFixCapture o
    local sk = o.modifiers[i]
    sk.enabled = rec.enabled
    sk.enabledInViews = rec.enabledInViews
    for v = 1 to rec.vertexCount collect (
        for j = 1 to rec.slots[v].count collect #(rec.bones[rec.slots[v][j]].name, rec.weights[v][j])
    )
)

-- Modifiers above the Skin (TurboSmooth, Symmetry...) switched off while the Skin output is snapshotted: the snapshot
-- must have the Skin's vertex count and must not hold their effect, which they add again on top of the rebuilt mesh.
fn bridgeFixAboveOff o skinIndex = (
    local kept = for k = 1 to (skinIndex - 1) collect #(o.modifiers[k], o.modifiers[k].enabled)
    for item in kept do item[1].enabled = false
    kept
)
fn bridgeFixAboveRestore kept = (for item in kept do item[1].enabled = item[2])

-- Largest distance between the skinned and the unskinned mesh (world, system units): 0 when the pose is the bind pose.
fn bridgeFixPoseDelta o skinIndex = (
    if skinIndex == 0 do return 0.0
    local sk = o.modifiers[skinIndex]
    local wasEnabled = sk.enabled
    local aboveState = bridgeFixAboveOff o skinIndex
    sk.enabled = true
    local a = snapshotAsMesh o
    sk.enabled = false
    local b = snapshotAsMesh o
    sk.enabled = wasEnabled
    bridgeFixAboveRestore aboveState
    local d = 0.0
    if a.numverts != b.numverts then d = 1e9 else for v = 1 to a.numverts do d = amax d (distance (getVert a v) (getVert b v))
    delete a; delete b
    d
)

-- True when some vertex of the record has weight on this bone (a weighted top bone is a pelvis, not a root).
fn bridgeFixBoneWeighted rec b = (
    local slot = findItem rec.bones b
    local found = false
    if slot > 0 do
        for v = 1 to rec.vertexCount while not found do
            for j = 1 to rec.slots[v].count where rec.slots[v][j] == slot and rec.weights[v][j] > 0.0 do found = true
    found
)

fn bridgeFixKeepChildren o = (for c in o.children collect #(c, c.transform))
fn bridgeFixRestoreChildren kept = (for item in kept where isValidNode item[1] do item[1].transform = item[2])

-- Skin reads the bone and mesh matrices again: Always Deform off, evaluate, on, evaluate. This is the documented way
-- to make the current pose the reference pose without touching the weights.
fn bridgeFixRebind o sk = (
    sk.enabled = true
    sk.enabledInViews = true
    sk.always_deform = false
    local m = snapshotAsMesh o
    delete m
    sk.always_deform = true
    m = snapshotAsMesh o
    delete m
    ok
)

-- Pose equals bind pose: identity node transform, old object transform in an XForm right below the Skin (on top when
-- there is no Skin), Skin rebound in place.
fn bridgeFixRigid o skinIndex = (
    local kept = bridgeFixKeepChildren o
    local otm = o.objectTransform
    local xf = XForm()
    xf.name = "Scene Fix XForm"
    if skinIndex > 0 then addModifier o xf before:skinIndex else addModifier o xf
    -- A fresh XForm has an identity mod context, so its gizmo matrix maps object space straight to the new object
    -- space, which is world space once the node is at identity.
    xf.center = [0, 0, 0]
    xf.gizmo.transform = otm
    o.objectOffsetPos = [0, 0, 0]
    o.objectOffsetRot = quat 0 0 0 1
    o.objectOffsetScale = [1, 1, 1]
    o.transform = matrix3 1
    bridgeFixRestoreChildren kept
    -- The XForm went in below the Skin, so the Skin keeps its index.
    if skinIndex > 0 do bridgeFixRebind o o.modifiers[skinIndex]
    xf
)

-- Pose differs from the bind pose: the skinned shape becomes the base mesh, morph targets are rebuilt in that pose and
-- a new Skin gets the saved weights. Returns a list of notes for the summary.
fn bridgeFixRebake o rec = (
    local notes = #()
    local sk = o.modifiers[rec.skinIndex]
    sk.enabled = true
    sk.enabledInViews = true
    local morphs = bridgeFixMorphers o rec.skinIndex
    local values = bridgeFixGetValues morphs
    bridgeFixSetValues morphs values zero:true
    local aboveState = bridgeFixAboveOff o rec.skinIndex
    local base = snapshotAsMesh o
    -- Weights are restored by vertex index, so the new base must have exactly the Skin's vertices.
    local baseCount = base.numverts
    if baseCount != rec.vertexCount do (
        delete base
        bridgeFixAboveRestore aboveState
        bridgeFixSetValues morphs values
        throw ("the skinned mesh has " + (baseCount as string) + " vertices but its Skin has " + (rec.vertexCount as string) + "; nothing was rebuilt")
    )
    -- One skinned snapshot per channel at 100: Skin is linear per vertex, so target - base is the morph delta carried
    -- through the same skinning, which is what the channel must add in the new base space.
    local shapes = #()
    for k = 1 to morphs.count do (
        local m = morphs[k]
        shapes[k] = for pair in values[k] collect (
            local i = pair[1]
            if (WM3_NumberOfProgressiveMorphs m i) > 1 do
                append notes ("channel " + (WM3_MC_GetName m i) + ": in-between targets were rebuilt as one target")
            WM3_MC_SetValue m i 100.0
            local shape = snapshotAsMesh o
            WM3_MC_SetValue m i 0.0
            #(i, WM3_MC_GetName m i, shape, WM3_MC_GetUseLimits m i, WM3_MC_GetLimitMIN m i, WM3_MC_GetLimitMAX m i)
        )
    )
    bridgeFixAboveRestore aboveState
    local above = for k = 1 to (rec.skinIndex - 1) collect o.modifiers[k]
    local removed = #()
    -- Everything below the Skin except the Morphers is part of the skinned shape now, so it goes.
    for k = o.modifiers.count to rec.skinIndex by -1 do (
        local m = o.modifiers[k]
        if k == rec.skinIndex or classOf m != Morpher do (
            if k != rec.skinIndex do append removed m.name
            deleteModifier o k
        )
    )
    if removed.count > 0 do append notes ("baked into the base mesh: " + (removed as string))
    local kept = bridgeFixKeepChildren o
    local polyBase = classOf o.baseObject == Editable_Poly
    o.objectOffsetPos = [0, 0, 0]
    o.objectOffsetRot = quat 0 0 0 1
    o.objectOffsetScale = [1, 1, 1]
    o.transform = matrix3 1
    local holder = mesh mesh:base
    if polyBase do convertToPoly holder
    o.baseObject = holder.baseObject
    delete holder
    delete base
    bridgeFixRestoreChildren kept
    for m in morphs do try (WM3_RebuildInternalCache m) catch ()
    for k = 1 to morphs.count do (
        local m = morphs[k]
        for item in shapes[k] do (
            local target = mesh mesh:item[3]
            target.name = item[2]
            WM3_MC_BuildFromNode m item[1] target
            WM3_MC_SetName m item[1] item[2]
            WM3_MC_SetUseLimits m item[1] item[4]
            WM3_MC_SetLimitMIN m item[1] item[5]
            WM3_MC_SetLimitMAX m item[1] item[6]
            -- The channel keeps the shape; the helper target is not left in the scene.
            delete target
            delete item[3]
        )
    )
    local newSkin = Skin()
    newSkin.name = sk.name
    if above.count > 0 then addModifier o newSkin before:above.count else addModifier o newSkin
    if getCommandPanelTaskMode() != #modify do setCommandPanelTaskMode #modify
    select o
    modPanel.setCurrentObject newSkin
    newSkin.always_deform = false
    newSkin.weightAllVertices = false
    for i = 1 to rec.bones.count do skinOps.addBone newSkin rec.bones[i] (if i == rec.bones.count then 1 else 0)
    -- Bone ids follow the order they were added in, which is the saved bone list order.
    for v = 1 to rec.vertexCount do
        if rec.slots[v].count > 0 do skinOps.ReplaceVertexWeights newSkin v rec.slots[v] rec.weights[v]
    for s in rec.settings do try (setProperty newSkin s[1] s[2]) catch ()
    bridgeFixRebind o newSkin
    bridgeFixSetValues morphs values
    notes
)

-- Biped parts cannot be set through .transform; in figure mode the centre of mass carries the whole figure.
fn bridgeFixSetBiped com tm = (
    biped.setTransform com #rotation tm.rotationpart false
    biped.setTransform com #pos tm.pos false
    com.transform
)

-- Lowest z of the mesh as shown (modifier stack evaluated, world space) after the matrix tm; undefined when empty.
-- The ground placement of a pelvis-top rig needs the deformed shape: the bones alone do not say where the feet are.
fn bridgeFixLowestZ o tm = (
    local m = snapshotAsMesh o
    local lowest = undefined
    for v = 1 to m.numverts do (
        local z = ((getVert m v) * tm).z
        if lowest == undefined or z < lowest do lowest = z
    )
    delete m
    lowest
)
'''

_defined = [False]


def _ensure_maxscript():
    reader_max._ensure_maxscript()
    if not _defined[0]:
        rt.execute(_MAXSCRIPT)
        _defined[0] = True


def _handle(node):
    return int(rt.getHandleByAnim(node))


def _is_biped_root(node):
    return str(rt.classOf(node.controller)) == "Vertical_Horizontal_Turn"


def save_backup(now=None):
    """Saves a copy of the scene before any change; the open file keeps its name and its unsaved-changes flag.
    An unsaved scene goes to the tool's SceneFixBackups folder. Returns the backup path."""
    now = now or datetime.datetime.now()
    if rt.maxFileName:
        path = character_fix.backup_name(os.path.join(rt.maxFilePath, rt.maxFileName), now)
    else:
        folder = character_fix.unsaved_backup_folder()
        if not os.path.isdir(folder):
            os.makedirs(folder)
        path = character_fix.backup_name(os.path.join(folder, "Untitled.max"), now)
    dirty = bool(rt.getSaveRequired())
    # Code Modification - Bridge Export Tool Update On Save: the backup copy fires #filePostSave like a user save; the
    # flag tells "Update on scene save" to ignore it (same guard as the Blender add-on).
    global SAVING_BACKUP
    SAVING_BACKUP = True
    try:
        saved = rt.saveMaxFile(path, useNewFile=False, clearNeedSaveFlag=False, quiet=True)
    finally:
        SAVING_BACKUP = False
    # End of Code Modification - Bridge Export Tool Update On Save
    if not saved or not os.path.isfile(path):
        raise RuntimeError("The backup copy could not be saved to %s; the scene was not changed." % path)
    rt.setSaveRequired(dirty)
    return path


# Code Modification - Bridge Export Tool Update On Save: True only while save_backup writes its copy.
SAVING_BACKUP = False
# End of Code Modification - Bridge Export Tool Update On Save


def _rotation_matrix3(axis, degrees):
    """Max matrices act on row vectors (p * M), so their rows are the columns of the shared column-vector rotation."""
    r = character_fix.rotation_matrix(axis, degrees)
    return rt.Matrix3(rt.Point3(r[0][0], r[1][0], r[2][0]), rt.Point3(r[0][1], r[1][1], r[2][1]),
                      rt.Point3(r[0][2], r[1][2], r[2][2]), rt.Point3(0, 0, 0))


def _tops(root, meshes, records, extra):
    """Top nodes that carry the whole character: the rig top, the tops of the meshes and of every Skin bone."""
    found = {}
    for node in [root] + list(meshes) + list(extra):
        top = reader_max._top_node(node)
        found[_handle(top)] = top
    for record in records.values():
        for bone in (record.bones if record.captured else []):
            if bone is not None:
                top = reader_max._top_node(bone)
                found[_handle(top)] = top
    return [node for node in found.values() if not reader_max._is_footsteps(node)]


def _root_weighted(root, records):
    return any(record.captured and rt.bridgeFixBoneWeighted(record, root) for record in records.values())


def _is_identity_rotation(tm, tolerance=1e-4):
    rows = (tm.row1, tm.row2, tm.row3)
    expected = ((1, 0, 0), (0, 1, 0), (0, 0, 1))
    return all(abs(float(getattr(row, axis)) - value) <= tolerance
               for row, values in zip(rows, expected) for axis, value in zip("xyz", values))


def _create_root(name, scale):
    """Bone at the origin with identity orientation (its X axis, the bone axis, along world X), 10 cm long."""
    length = 0.1 / scale
    bone = rt.BoneSys.createBone(rt.Point3(0, 0, 0), rt.Point3(length, 0, 0), rt.Point3(0, 0, 1))
    bone.name = name
    bone.width = bone.height = length * 0.25
    bone.transform = rt.Matrix3(1)
    return bone


def facing(root):
    """Facing of the rig in its bind pose, from the world positions of its left/right bone pairs."""
    bones = [(str(node.name), (float(node.transform.pos.x), float(node.transform.pos.y), float(node.transform.pos.z)))
             for node in [root] + list(reader_max._rig_descendants(root))]
    return character_fix.detect_facing(bones)


def fix_character_scene(root, nodes=None, options=None, rename_profile="none", now=None, log=None):
    """Runs the checked fixes on the character of `root` (a Biped centre of mass or the top bone of a rig).
    nodes: the selection; its skinned meshes are used when it has some, and selected meshes without a Skin are turned
    with the character. Returns {backup, changes, warnings, summary, facing, face_plus_y, root}."""
    if root is None:
        raise RuntimeError("Pick a skeleton (Biped or bone root) first.")
    _ensure_maxscript()
    options = character_fix.options_from(options)
    say = log or (lambda _message: None)
    changes, warnings = [], []
    backup = save_backup(now)
    say("Backup saved: " + backup)

    meshes = (reader_max.skinned_nodes(root, nodes) if nodes else []) or reader_max.skinned_nodes(root)
    mesh_handles = set(_handle(node) for node in meshes)
    rig_handles = set(_handle(node) for node in [root] + list(reader_max._rig_descendants(root)))
    # Selected meshes that are not skinned to this rig (a mesh whose Skin was deleted) turn and move with it.
    extra = [node for node in (nodes or []) if reader_max._is_mesh(node) and _handle(node) not in mesh_handles
             and _handle(node) not in rig_handles and not reader_max._skin_modifiers(node)]
    scale = float(rt.bridgeUnitToMetres())
    biped = _is_biped_root(root)
    figure_was = bool(root.controller.figureMode) if biped else None
    angle = float(options["rotate_angle"]) if options["rotate"] else 0.0
    turned = abs(angle % 360.0) > 1e-9

    # Undo is off: rebuilding Skins and morph channels through the undo system is slow and fragile; the backup copy is
    # the way back.
    undo = pymxs.undo(False)
    undo.__enter__()
    rt.disableSceneRedraw()
    try:
        if biped:
            # The Biped's Skin was bound in figure mode, and the export reads figure mode: every step works there.
            root.controller.figureMode = True
        # 1. Weights and pose state of every skinned mesh, before anything changes.
        records = {}
        for node in meshes + extra:
            record = rt.bridgeFixCapture(node)
            records[_handle(node)] = record
            if record.captured:
                skin = node.modifiers[record.skinIndex - 1]
                # Restored for now; the bake switches it on for good.
                skin.enabled = record.enabled
                skin.enabledInViews = record.enabledInViews
        pose_delta = {}
        for node in meshes:
            record = records[_handle(node)]
            pose_delta[_handle(node)] = float(rt.bridgeFixPoseDelta(node, record.skinIndex)) * scale
        for node in extra:
            warnings.append("%s has no Skin modifier: no weights to keep; it is only turned and moved with the "
                            "character." % node.name)

        # 2. One matrix for the whole character: the turn about the world origin, then the move to the origin.
        tops = _tops(root, meshes, records, extra)
        rotation = _rotation_matrix3(options["rotate_axis"], angle)
        weighted_top = not biped and _root_weighted(root, records)
        pelvis_top = biped or weighted_top or character_fix.is_pelvis_name(str(root.name))
        turned_root = root.transform * rotation
        offset = rt.Point3(0, 0, 0)
        if options["move_root_to_origin"]:
            # A pelvis or Biped centre of mass carries the character's height, so it cannot go to z = 0 (the character
            # would sink to the waist). Keeping its old height is not right either: a rig authored lying down or off
            # the ground keeps floating after the turn. The whole character is lifted or lowered so the lowest point
            # of its meshes as shown (deformed, after the turn) is on the ground; translation does not change that
            # shape, so the turned points give the height in one matrix.
            ground = 0.0
            if pelvis_top:
                lowest = None
                for node in (meshes or extra):
                    low = rt.bridgeFixLowestZ(node, rotation)
                    if low is not None:
                        lowest = float(low) if lowest is None else min(lowest, float(low))
                if lowest is not None:
                    ground = -lowest
            offset = rt.Point3(-turned_root.pos.x, -turned_root.pos.y, ground if pelvis_top else -turned_root.pos.z)
        moved = float(rt.length(offset)) * scale > 1e-6
        if turned or moved:
            matrix = rt.Matrix3(rotation.row1, rotation.row2, rotation.row3, offset)
            for top in tops:
                if _is_biped_root(top):
                    rt.bridgeFixSetBiped(top, top.transform * matrix)
                else:
                    top.transform = top.transform * matrix
            if turned:
                changes.append("Turned the character %g degrees about world %s (%d top node(s): %s)." % (
                    angle, options["rotate_axis"], len(tops), ", ".join(str(top.name) for top in tops)))
            if moved:
                changes.append("Moved the character by %.4g, %.4g, %.4g m so %s is %s." % (
                    offset.x * scale, offset.y * scale, offset.z * scale, root.name,
                    "over 0,0 with the lowest point on the ground" if pelvis_top else "at 0,0,0"))
            if biped:
                warnings.append("Biped: the figure mode (bind) pose was changed; animation keys were not turned or moved.")
        # A separate root that is still turned (an FBX root lying on its side): identity orientation, children kept.
        if options["move_root_to_origin"] and not pelvis_top and not _is_identity_rotation(root.transform):
            kept = rt.bridgeFixKeepChildren(root)
            root.transform = rt.Matrix3(rt.Point3(1, 0, 0), rt.Point3(0, 1, 0), rt.Point3(0, 0, 1), root.transform.pos)
            rt.bridgeFixRestoreChildren(kept)
            changes.append("Set the root %s to identity orientation (its children kept their place)." % root.name)

        # 3. Root above a pelvis top bone.
        new_root = None
        if options["add_root"]:
            if biped:
                warnings.append("Biped: its centre of mass %s is the root (a Biped cannot be linked under a bone); the "
                                "export adds an identity root above it when needed." % root.name)
            elif pelvis_top:
                name = character_fix.root_name_for(str(root.name), rename_profile)
                if rt.getNodeByName(name) is not None:
                    warnings.append("A node named %s already exists; no root was added above %s." % (name, root.name))
                else:
                    new_root = _create_root(name, scale)
                    root.parent = new_root
                    changes.append("Added the root bone %s at the origin and linked %s under it." % (name, root.name))

        # 4. Current pose as the bind pose.
        if options["bake_bind_pose"]:
            for node in meshes + extra:
                record = records[_handle(node)]
                was = "" if not record.captured or (record.enabled and record.enabledInViews) else (
                    " (its Skin was %s; it is on again)" % ("disabled" if not record.enabled else "hidden in the viewport"))
                # A disabled or viewport-hidden Skin shows the unskinned mesh: that shown shape is kept and bound to
                # the bones where they stand (rigid path), as the shared tooltip and the Blender fix do.
                skin_shown = record.captured and record.enabled and record.enabledInViews
                if skin_shown and pose_delta[_handle(node)] > _POSE_TOLERANCE_M:
                    notes = list(rt.bridgeFixRebake(node, record))
                    changes.append("%s: the shown pose (%.1f mm from the old bind pose) is the new bind pose; base mesh "
                                   "and morph targets rebuilt in it, Skin re-added with the saved weights%s." % (
                                       node.name, pose_delta[_handle(node)] * 1000.0, was))
                    warnings.extend("%s: %s." % (node.name, note) for note in notes)
                else:
                    rt.bridgeFixRigid(node, record.skinIndex)
                    changes.append("%s: identity transform (its old transform is in the Scene Fix XForm %s), %s%s." % (
                        node.name, "below the Skin" if record.captured else "on top",
                        "Skin rebound to the current pose, weights and morphs untouched" if record.captured
                        else "no Skin", was))
                    if record.captured and not skin_shown and pose_delta[_handle(node)] > _POSE_TOLERANCE_M:
                        changes.append("%s: kept the unskinned shape it showed and bound it to the bones where they "
                                       "stand (%.1f mm from the old bind pose)." % (
                                           node.name, pose_delta[_handle(node)] * 1000.0))
        elif (turned or moved) and meshes:
            warnings.append("Bake as new bind pose is off: the Skin still holds the old bind pose, which the export "
                            "reads, so the export does not show the turn or move yet.")
    except Exception as error:
        # Undo is off, so a failure can leave the scene half changed: point at the copy saved before the first change.
        raise RuntimeError("%s\nThe scene may be partly changed; open the backup %s to go back." % (error, backup))
    finally:
        if biped:
            root.controller.figureMode = figure_was
        rt.enableSceneRedraw()
        undo.__exit__(None, None, None)

    top = new_root if new_root is not None else root
    if biped:
        root.controller.figureMode = True
    try:
        found = facing(top)
    finally:
        if biped:
            root.controller.figureMode = figure_was
    face_plus_y = character_fix.face_plus_y_for(found) if found else None
    if found and face_plus_y is None:
        warnings.append("The character faces %s; turn it 90 degrees about Z so it faces -Y or +Y." % found)
    elif found is None:
        note = character_fix.face_plus_y_note(options)
        if note:
            warnings.append(note)
    summary = character_fix.format_summary(changes, backup, warnings)
    for line in summary.split("\n"):
        say(line)
    rt.redrawViews()
    return {"backup": backup, "changes": changes, "warnings": warnings, "summary": summary, "facing": found,
            "face_plus_y": face_plus_y, "root": top}
