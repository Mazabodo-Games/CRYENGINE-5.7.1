# Copyright 2026 Mazabodo. Custom addition to CRYENGINE 5.7.1, shared with the CRYENGINE community.
# Anyone interested is welcome to use and improve it.

"""Reads 3ds Max objects into Bridge Export Tool payloads (pymxs, 3ds Max 2022+).

One MAXScript call per object builds every per-corner array inside MAXScript, so Python never
calls into Max per vertex. The 3ds Max 2022 Python has no numpy; arrays become array.array buffers
that go straight into the shared memory block.
"""

import array
import math
import os
import time
import uuid

from pymxs import runtime as rt

from bridge_export_core import PropObject
from bridge_export_core import texlink

GUID_KEY = "bridge_export_guid"

_MAXSCRIPT = r'''
global bridgeReadMesh
global bridgeUnitToMetres
global bridgeSpecifiedNormals
fn bridgeUnitToMetres = (
    local table = #(#(#inches, 0.0254), #(#feet, 0.3048), #(#miles, 1609.344), #(#millimeters, 0.001),
                    #(#centimeters, 0.01), #(#meters, 1.0), #(#kilometers, 1000.0))
    local factor = 1.0
    for entry in table where entry[1] == units.SystemType do factor = entry[2]
    factor * units.SystemScale
)
-- The normals the viewport and renderer show, one per face corner (face order of snapshotAsMesh), or undefined.
-- getFaceRNormals only rebuilds normals from smoothing groups and ignores explicit (specified) normals, so an FBX
-- import that carries explicit normals and no smoothing groups came out faceted: every corner got its own normal and
-- nothing welded (a 34k-triangle character became 103k engine vertices, over the 16-bit index limit). MAXScript has
-- no direct access to a mesh's specified normals; the Edit_Normals modifier is the only reader, and it only answers
-- while it is the current object of the Modify panel. So a temporary snapshot node gets the modifier, is shown in the
-- panel, read once per corner inside MAXScript, and deleted. Selection, panel mode and the save-required flag are put
-- back so the user's scene is left as it was; undo is off so nothing lands in the undo stack.
fn bridgeSpecifiedNormals o nf = (
    local result = undefined
    local savedSelection = selection as array
    local savedMode = getCommandPanelTaskMode()
    local wasDirty = getSaveRequired()
    local tmp = undefined
    disableSceneRedraw()
    with undo off (
        try (
            -- The snapshot node holds the evaluated mesh with its specified normals (same faces and vertices as
            -- snapshotAsMesh), but in object space under the source's object transform.
            tmp = snapshot o
            -- Normals go to world space through the inverse transpose of that transform: its rows are the cross
            -- products of the transform's rows over the determinant, which also keeps them correct under
            -- non-uniform scale and mirroring.
            local tm = tmp.objectTransform
            local det = dot (cross tm.row1 tm.row2) tm.row3
            local n1 = (cross tm.row2 tm.row3) / det
            local n2 = (cross tm.row3 tm.row1) / det
            local n3 = (cross tm.row1 tm.row2) / det
            local en = Edit_Normals()
            addModifier tmp en
            -- Selection is emptied before the panel switch: opening the Modify panel on the user's selection
            -- (a biped, say) builds its whole rollout set and costs seconds per object.
            clearSelection()
            if getCommandPanelTaskMode() != #modify do setCommandPanelTaskMode #modify
            select tmp
            modPanel.setCurrentObject en
            local count = en.GetNumNormals node:tmp
            if count > 0 and (en.GetNumFaces node:tmp) == nf do (
                -- Interface methods held in locals: looking them up on the modifier for every call made the corner
                -- loop about 8 times slower (1 s instead of 0.13 s for 100k corners).
                local getNormal = en.GetNormal
                local getNormalID = en.GetNormalID
                local normals = for i = 1 to count collect (
                    local n = getNormal i node:tmp
                    normalize (n.x * n1 + n.y * n2 + n.z * n3)
                )
                result = #()
                result.count = nf * 3
                for f = 1 to nf do for c = 1 to 3 do result[(f - 1) * 3 + c] = normals[getNormalID f c node:tmp]
            )
        ) catch (result = undefined)
        if tmp != undefined and not (isDeleted tmp) do delete tmp
        -- Panel first, selection last, for the same reason as above.
        clearSelection()
        if getCommandPanelTaskMode() != savedMode do setCommandPanelTaskMode savedMode
        if savedSelection.count > 0 do select savedSelection
    )
    enableSceneRedraw()
    setSaveRequired wasDirty
    result
)
global bridgeMaxGlobal
global bridgeHasSpecifiedNormals
-- True when the evaluated mesh of o carries specified (explicit) normals, false when it has none, undefined when the
-- check cannot run. Smoothing groups alone cannot tell: a Weighted Normals modifier, or explicit normals collapsed
-- into an Editable Poly / Editable Mesh, leave a smoothing group on every face while the viewport shows the
-- specified normals. MAXScript has no direct query for them, so the evaluated object is read through the .NET SDK
-- wrapper: the normal spec of its TriObject or PolyObject, which is what the viewport draws. It is a pointer check
-- with no per-corner work (under 1 ms per object), so props without specified normals keep the fast
-- smoothing-group reader. Parametric objects without modifiers evaluate to their own class and never carry them.
fn bridgeHasSpecifiedNormals o = (
    try (
        if bridgeMaxGlobal == undefined do bridgeMaxGlobal = (dotNetClass "Autodesk.Max.GlobalInterface").Instance
        local g = bridgeMaxGlobal
        local inode = g.COREInterface7.GetINodeByHandle o.inode.handle
        local obj = (inode.EvalWorldState g.COREInterface.Time true).Obj
        local spec = case ((obj.GetType()).Name) of (
            "TriObject": obj.Mesh_.SpecifiedNormals
            "PolyObject": obj.Mesh.SpecifiedNormals
            default: undefined
        )
        -- A spec with no normals is left behind by modifiers such as Smooth and holds nothing to read.
        spec != undefined and spec.NumNormals > 0
    ) catch undefined
)
-- Per-corner arrays of one node: world rotation/scale baked, positions relative to the pivot of top
-- (the node itself, or the top node of its hierarchy for a child).
-- skeletonSpace (characters): positions stay in world space (the skeleton's space) and the corner's mesh vertex
-- index is returned too, because the Skin weights are stored per mesh vertex. faceY turns the result 180 degrees
-- around Z (the engine expects characters facing +Y; Max characters face -Y).
fn bridgeReadMesh o top skeletonSpace:false faceY:false = (
    local m = snapshotAsMesh o
    local nf = m.numfaces
    local nv = m.numverts
    local scaleToMetres = bridgeUnitToMetres()
    local origin = if skeletonSpace then [0, 0, 0] else top.transform.pos
    local pos = #(), nrm = #(), uvs = #(), col = #(), mid = #(), cv = #()
    pos.count = nf * 9; nrm.count = nf * 9; mid.count = nf
    if skeletonSpace do cv.count = nf * 3
    local hasUV = meshop.getMapSupport m 1
    local hasColor = meshop.getMapSupport m 0
    local hasAlpha = meshop.getMapSupport m -2
    if hasUV do uvs.count = nf * 6
    if hasColor or hasAlpha do col.count = nf * 12
    local mirrored = (dot (cross o.transform.row1 o.transform.row2) o.transform.row3) < 0
    -- Explicit normals when the mesh may have them (see bridgeSpecifiedNormals); smoothing-group normals otherwise.
    -- The Modify panel round trip costs 0.1-0.5 s per object, so it only runs where getFaceRNormals can be wrong:
    -- faces without a smoothing group (explicit normals from an FBX import, or flat faces, where both readers agree)
    -- or an evaluated mesh that carries specified normals (Edit Normals, Weighted Normals, or explicit normals
    -- collapsed into the object; see bridgeHasSpecifiedNormals).
    local useSpecified = false
    for f = 1 to nf while not useSpecified where (getFaceSmoothGroup m f) == 0 do useSpecified = true
    if not useSpecified do (
        local hasSpecified = bridgeHasSpecifiedNormals o
        -- When the SDK check cannot run, fall back to the modifiers known to write specified normals.
        if hasSpecified == undefined then (
            for modifier in o.modifiers while not useSpecified where (classOf modifier == Edit_Normals or classOf modifier == Weighted_Normals) do useSpecified = true
        ) else useSpecified = hasSpecified
    )
    local specified = if useSpecified then bridgeSpecifiedNormals o nf else undefined
    local normalSource = if specified != undefined then #specified else #smoothing
    for f = 1 to nf do (
        local face = getFace m f
        local normals = if specified != undefined then #(specified[f * 3 - 2], specified[f * 3 - 1], specified[f * 3]) else meshop.getFaceRNormals m f
        local corners = if mirrored then #(1, 3, 2) else #(1, 2, 3)
        local uvFace = if hasUV then meshop.getMapFace m 1 f else undefined
        local colorFace = if hasColor then meshop.getMapFace m 0 f else undefined
        local alphaFace = if hasAlpha then meshop.getMapFace m -2 f else undefined
        for k = 1 to 3 do (
            local c = corners[k]
            local base = (f - 1) * 3 + k
            local p = ((getVert m face[c]) - origin) * scaleToMetres
            local n = normals[c]
            -- Smoothing-group normals of a mirrored node come out inward (the winding is swapped above, the normals
            -- are not); explicit normals are already transformed to world space and stay as they are.
            if mirrored and specified == undefined do n = -n
            if faceY do (p = [-p.x, -p.y, p.z]; n = [-n.x, -n.y, n.z])
            pos[base * 3 - 2] = p.x; pos[base * 3 - 1] = p.y; pos[base * 3] = p.z
            nrm[base * 3 - 2] = n.x; nrm[base * 3 - 1] = n.y; nrm[base * 3] = n.z
            if skeletonSpace do cv[base] = (face[c] as integer) - 1
            if hasUV do (
                local t = meshop.getMapVert m 1 uvFace[c]
                uvs[base * 2 - 1] = t.x; uvs[base * 2] = t.y
            )
            if hasColor or hasAlpha do (
                local rgb = if hasColor then meshop.getMapVert m 0 colorFace[c] else [1, 1, 1]
                local a = if hasAlpha then (meshop.getMapVert m -2 alphaFace[c]).x else 1.0
                col[base * 4 - 3] = rgb.x; col[base * 4 - 2] = rgb.y; col[base * 4 - 1] = rgb.z; col[base * 4] = a
            )
        )
        mid[f] = getFaceMatID m f
    )
    delete m
    #(nf, pos, nrm, uvs, col, mid, cv, nv, normalSource)
)

global bridgeReadSkin
global bridgeShapeKeyCount
-- Every Skin influence of a node in one call, as flat arrays: per vertex its influence count, then the 0-based
-- index into the Skin's bone list and the weight of each influence. Bone nodes come back as nodes so Python maps
-- them by handle, not by name (names are not unique in Max).
fn bridgeReadSkin o sk = (
    -- 3ds Max 2024 answers skinOps for any Skin; older versions may only answer for the Skin shown in the Modify
    -- panel, so the panel is switched only when the first call gets nothing.
    local nv = try (skinOps.GetNumberVertices sk) catch 0
    if nv == 0 do (
        if getCommandPanelTaskMode() != #modify do setCommandPanelTaskMode #modify
        select o
        modPanel.setCurrentObject sk
        nv = skinOps.GetNumberVertices sk
    )
    local nb = skinOps.GetNumberBones sk
    local boneNodes = for i = 1 to nb collect (
        local found = try (skinOps.GetBoneNode sk i) catch undefined
        if found == undefined do found = getNodeByName (skinOps.GetBoneName sk i 0)
        found
    )
    local boneNames = for i = 1 to nb collect (skinOps.GetBoneName sk i 0)
    local counts = #(), ids = #(), ws = #()
    counts.count = nv
    for v = 1 to nv do (
        local k = skinOps.GetVertexWeightCount sk v
        counts[v] = k
        for j = 1 to k do (
            append ids ((skinOps.GetVertexWeightBoneID sk v j) - 1)
            append ws (skinOps.GetVertexWeight sk v j)
        )
    )
    #(nv, boneNodes, boneNames, counts, ids, ws)
)
-- Morph channels that hold a target: reported only, the first character version sends no morphs.
fn bridgeShapeKeyCount o = (
    local count = 0
    for m in o.modifiers where classOf m == Morpher do
        for i = 1 to 100 do if (WM3_MC_HasData m i) do count += 1
    count
)
'''

_defined = [False]


def _ensure_maxscript():
    if not _defined[0]:
        rt.execute(_MAXSCRIPT)
        _defined[0] = True


def object_guid(node):
    guid = rt.getUserProp(node, GUID_KEY)
    if not guid:
        guid = str(uuid.uuid4())
        rt.setUserProp(node, GUID_KEY, guid)
    return str(guid)


def _sub_materials(material):
    if material is None:
        return [None]
    if rt.classOf(material) == rt.Multimaterial:
        return [material[i] for i in range(int(material.numsubs))] or [None]
    return [material]


def read_mesh_node(node, top=None):
    _ensure_maxscript()
    started = time.perf_counter()
    top = top if top is not None else node
    result = rt.bridgeReadMesh(node, top)
    faces = int(result[0])
    positions = array.array("f", result[1])
    normals = array.array("f", result[2])
    uvs = array.array("f", result[3]) if len(result[3]) else None
    colors = None
    if len(result[4]):
        colors = array.array("B", (min(255, max(0, int(value * 255.0 + 0.5))) for value in result[4]))
    materials = _sub_materials(node.material)
    count = len(materials)
    # Max material ids are 1-based and wrap around the Multi/Sub list.
    material_ids = array.array("I", ((int(value) - 1) % count for value in result[5]))
    parent = object_guid(top) if top != node else None
    prop = PropObject(node.name, object_guid(node), faces, positions, normals, uvs, colors, material_ids, parent=parent)
    return prop, materials, (time.perf_counter() - started) * 1000.0


# ---------------------------------------------------------------------------------------------
# Materials

_PHYSICAL_SLOTS = (
    ("base_color_map", "BaseColor"), ("roughness_map", "Roughness"), ("metalness_map", "Metallic"),
    ("bump_map", "Normal"), ("emit_color_map", "Emissive"), ("cutout_map", "Opacity"),
    ("displacement_map", "Height"), ("reflectivity_map", "Specular"),
)
_STANDARD_SLOTS = (
    ("diffuseMap", "BaseColor"), ("specularMap", "Specular"), ("glossinessMap", "Glossiness"),
    ("bumpMap", "Normal"), ("opacityMap", "Opacity"), ("selfIllumMap", "Emissive"), ("displacementMap", "Height"),
)


def _bitmap_path(texture):
    if texture is None:
        return None
    if rt.classOf(texture) == rt.Normal_Bump:
        texture = texture.normal_map
    if texture is None or rt.classOf(texture) != rt.Bitmaptexture:
        return None
    path = texture.filename
    if path and not os.path.isfile(path):
        found = rt.mapPaths.getFullFilePath(rt.filenameFromPath(path))
        path = found if found else path
    return path if path and os.path.isfile(path) else None


def _color_list(color, alpha=1.0):
    return [color.r / 255.0, color.g / 255.0, color.b / 255.0, alpha]


def read_material(material):
    result = {"name": str(material.name) if material else "Default", "base_color": [0.8, 0.8, 0.8, 1.0],
              "roughness": 0.5, "metallic": 0.0, "emissive": [0.0, 0.0, 0.0],
              "opacity_mode": "opaque", "two_sided": False, "textures": []}
    if material is None:
        return result
    cls = rt.classOf(material)
    seen = set()

    def add(path, role, confirmed):
        if path and os.path.normcase(path) not in seen:
            seen.add(os.path.normcase(path))
            result["textures"].append({"path": path, "role": role, "confirmed": confirmed})

    if cls == rt.PhysicalMaterial:
        result["base_color"] = _color_list(material.base_color)
        result["roughness"] = float(material.roughness)
        if material.roughness_inv:
            result["roughness"] = 1.0 - result["roughness"]
        result["metallic"] = float(material.metalness)
        for prop, role in _PHYSICAL_SLOTS:
            texture = rt.getProperty(material, prop)
            if role == "Roughness" and material.roughness_inv:
                role = "Glossiness"
            add(_bitmap_path(texture), role, True)
            if role == "Opacity" and texture is not None:
                result["opacity_mode"] = "alpha_test"
    elif cls == rt.StandardMaterial:
        result["base_color"] = _color_list(material.diffuse)
        result["roughness"] = 1.0 - float(material.glossiness) / 100.0
        for prop, role in _STANDARD_SLOTS:
            texture = rt.getProperty(material, prop)
            add(_bitmap_path(texture), role, True)
            if role == "Opacity" and texture is not None:
                result["opacity_mode"] = "alpha_test"
        result["two_sided"] = bool(material.twoSided)
    # Any other bitmap under the material (Arnold, OSL...) still travels; the engine side classifies it.
    for texture in rt.getClassInstances(rt.Bitmaptexture, target=material):
        add(_bitmap_path(texture), "Unclassified", False)
    for item in extra_textures(result["name"]):
        add(item["path"], item["role"], False)
    if result["opacity_mode"] == "alpha_test":
        result["two_sided"] = True
    return result


# Rig nodes: Biped parts, Bone objects, CAT bones and helpers. Biped and Bone objects convert to meshes, so without
# this list Props exported the skeleton's display geometry and a character pick took bones for skins.
_RIG_CLASSES = frozenset(("Biped_Object", "BoneGeometry", "CATBone", "HubObject", "CATParent", "Dummy", "Point"))


def _class_name(node):
    return str(rt.classOf(node))


def _is_mesh(node):
    return (_class_name(node) not in _RIG_CLASSES and rt.canConvertTo(node, rt.TriMeshGeometry)
            and not rt.isKindOf(node, rt.Shape))


def _descendants(node):
    for child in node.children:
        yield child
        for grandchild in _descendants(child):
            yield grandchild


def expand_hierarchy(nodes, include_children=True):
    """[(node, top node)]: mesh nodes with no ancestor among the given ones, each followed by its mesh
    children (any depth), so a model with children is sent as one asset whose parts get their own collision."""
    chosen = [node for node in nodes if _is_mesh(node)]
    handles = set(rt.getHandleByAnim(node) for node in chosen)
    pairs = []
    for node in chosen:
        parent = node.parent
        while parent is not None and rt.getHandleByAnim(parent) not in handles:
            parent = parent.parent
        if parent is not None:
            continue
        pairs.append((node, node))
        if include_children:
            pairs.extend((child, node) for child in _descendants(node) if _is_mesh(child))
    return pairs


def read_nodes(nodes, include_children=True):
    started = time.perf_counter()
    props = []
    for node, top in expand_hierarchy(nodes, include_children):
        prop, materials, _ms = read_mesh_node(node, top)
        prop.materials = [read_material(material) for material in materials]
        props.append(prop)
    return props, {"read_ms": (time.perf_counter() - started) * 1000.0, "objects": len(props)}


# ---------------------------------------------------------------------------------------------
# Characters: one skeleton plus its skinned meshes (cmd "send_character", see bridge_export_core.protocol).

# Rename profiles shown in the Characters tab: (key, label). The engine's character code looks bones up by the
# "Bip01 ..." names (pelvis, spine, IK), and only snaps a root named Bip01 to the identity orientation.
RENAME_PROFILES = (("none", "None"), ("bip001", "Bip001 -> Bip01"), ("mixamo", "Mixamo -> Bip01"))

# Mixamo joint names (after the "mixamorig:" namespace) to the engine's biped names.
MIXAMO_TO_BIP01 = {
    "Hips": "Bip01 Pelvis", "Spine": "Bip01 Spine", "Spine1": "Bip01 Spine1", "Spine2": "Bip01 Spine2",
    "Neck": "Bip01 Neck", "Head": "Bip01 Head", "HeadTop_End": "Bip01 HeadNub",
    "LeftShoulder": "Bip01 L Clavicle", "LeftArm": "Bip01 L UpperArm", "LeftForeArm": "Bip01 L Forearm",
    "LeftHand": "Bip01 L Hand", "RightShoulder": "Bip01 R Clavicle", "RightArm": "Bip01 R UpperArm",
    "RightForeArm": "Bip01 R Forearm", "RightHand": "Bip01 R Hand",
    "LeftUpLeg": "Bip01 L Thigh", "LeftLeg": "Bip01 L Calf", "LeftFoot": "Bip01 L Foot",
    "LeftToeBase": "Bip01 L Toe0", "LeftToe_End": "Bip01 L Toe0Nub",
    "RightUpLeg": "Bip01 R Thigh", "RightLeg": "Bip01 R Calf", "RightFoot": "Bip01 R Foot",
    "RightToeBase": "Bip01 R Toe0", "RightToe_End": "Bip01 R Toe0Nub",
}
for _side, _prefix in (("Left", "L"), ("Right", "R")):
    for _finger, _digit in (("Thumb", "0"), ("Index", "1"), ("Middle", "2"), ("Ring", "3"), ("Pinky", "4")):
        MIXAMO_TO_BIP01["%sHand%s1" % (_side, _finger)] = "Bip01 %s Finger%s" % (_prefix, _digit)
        MIXAMO_TO_BIP01["%sHand%s2" % (_side, _finger)] = "Bip01 %s Finger%s1" % (_prefix, _digit)
        MIXAMO_TO_BIP01["%sHand%s3" % (_side, _finger)] = "Bip01 %s Finger%s2" % (_prefix, _digit)
        MIXAMO_TO_BIP01["%sHand%s4" % (_side, _finger)] = "Bip01 %s Finger%sNub" % (_prefix, _digit)

# Below this a rotation counts as identity, the same tolerance the engine's skeleton loader uses (0.14 rad).
_ROOT_ANGLE_TOLERANCE = 0.14


def _handle(node):
    return int(rt.getHandleByAnim(node))


def _skin_modifiers(node):
    return [modifier for modifier in node.modifiers if str(rt.classOf(modifier)) == "Skin"]


def _is_footsteps(node):
    # Biped's footstep track: a node in the hierarchy that is no joint (the engine reference rigs exclude it too).
    return str(rt.classOf(node.controller)) == "Footsteps" or (
        _class_name(node) == "Biped_Object" and str(node.name).lower().endswith(" footsteps"))


def _is_rig_node(node):
    return _class_name(node) in _RIG_CLASSES and not _is_footsteps(node)


def _rig_descendants(node):
    for child in node.children:
        if _is_rig_node(child):
            yield child
            for grandchild in _rig_descendants(child):
                yield grandchild


def _top_node(node):
    while node.parent is not None:
        node = node.parent
    return node


def skeleton_roots():
    """Skeleton candidates for the Characters tab: top nodes of a rig (Biped root, bone chain or helper with rig
    children). [(node, bone count)], largest first."""
    roots = []
    for node in rt.objects:
        if node.parent is not None or not _is_rig_node(node):
            continue
        count = 1 + sum(1 for _bone in _rig_descendants(node))
        if count > 1:
            roots.append((node, count))
    roots.sort(key=lambda item: -item[1])
    return roots


def root_of(nodes):
    """Skeleton root of the selection: a selected rig node's top node, or the rig a selected skinned mesh uses."""
    for node in nodes:
        if _is_rig_node(node):
            return _top_node(node)
    for node in nodes:
        for skin in _skin_modifiers(node):
            data = _read_skin(node, skin, weights=False)
            for bone in data["bones"]:
                if bone is not None:
                    return _top_node(bone)
    return None


def skinned_nodes(root, nodes=None):
    """Mesh nodes whose Skin uses a bone of this skeleton. nodes limits the search (the selection)."""
    rig = set(_handle(bone) for bone in _rig_descendants(root))
    rig.add(_handle(root))
    found = []
    for node in (nodes if nodes else rt.objects):
        if not _is_mesh(node) or not _skin_modifiers(node):
            continue
        data = _read_skin(node, _skin_modifiers(node)[0], weights=False)
        if any(bone is not None and (_handle(bone) in rig or _handle(_top_node(bone)) == _handle(root))
               for bone in data["bones"]):
            found.append(node)
    return found


def _read_skin(node, skin, weights=True):
    """Skin bone nodes and, with weights, the flat influence arrays of bridgeReadSkin."""
    _ensure_maxscript()
    if not weights:
        count = int(rt.skinOps.GetNumberBones(skin))
        bones = []
        for index in range(1, count + 1):
            try:
                bones.append(rt.skinOps.GetBoneNode(skin, index))
            except Exception:  # older Max without GetBoneNode: by name
                bones.append(rt.getNodeByName(rt.skinOps.GetBoneName(skin, index, 0)))
        return {"bones": bones}
    # skinOps answer without the Modify panel in 3ds Max 2024; bridgeReadSkin only switches to it when needed,
    # and the user's selection and panel are put back afterwards.
    selection = list(rt.selection)
    handles = [_handle(item) for item in selection]
    panel = rt.getCommandPanelTaskMode()
    try:
        result = rt.bridgeReadSkin(node, skin)
    finally:
        if [_handle(item) for item in rt.selection] != handles:
            rt.clearSelection()
            if selection:
                rt.select(selection)
        if str(rt.getCommandPanelTaskMode()) != str(panel):
            rt.setCommandPanelTaskMode(panel)
    return {"vertices": int(result[0]), "bones": list(result[1]), "bone_names": [str(name) for name in result[2]],
            "counts": list(result[3]), "ids": list(result[4]), "weights": list(result[5])}


def _rename(name, profile):
    if profile == "bip001":
        if name == "Bip001" or name.startswith("Bip001 "):
            return "Bip01" + name[len("Bip001"):]
        return name
    if profile == "mixamo":
        short = name.split(":")[-1]
        return MIXAMO_TO_BIP01.get(short, short)
    return name


def _orthonormal_b2w(transform, scale, face_y):
    """12 floats, row-major 3x4: rotation columns are the bone's X, Y, Z axes, translation in metres.
    Scale (Biped figure scale, scaled bones) is removed: the engine needs orthonormal bone matrices."""
    def normalized(v):
        length = (v[0] * v[0] + v[1] * v[1] + v[2] * v[2]) ** 0.5 or 1.0
        return [v[0] / length, v[1] / length, v[2] / length]

    def cross(a, b):
        return [a[1] * b[2] - a[2] * b[1], a[2] * b[0] - a[0] * b[2], a[0] * b[1] - a[1] * b[0]]

    row1 = [transform.row1.x, transform.row1.y, transform.row1.z]
    row2 = [transform.row2.x, transform.row2.y, transform.row2.z]
    row3 = [transform.row3.x, transform.row3.y, transform.row3.z]
    mirrored = sum(a * b for a, b in zip(cross(row1, row2), row3)) < 0.0
    x_axis = normalized(row1)
    dot = sum(a * b for a, b in zip(row2, x_axis))
    y_axis = normalized([row2[i] - dot * x_axis[i] for i in range(3)])
    # Z from X and Y keeps the matrix right-handed; a mirrored bone is reported, the engine rejects mirroring.
    z_axis = cross(x_axis, y_axis)
    position = [transform.row4.x * scale, transform.row4.y * scale, transform.row4.z * scale]
    if face_y:
        # 180 degrees around Z on the skeleton side: x and y of every axis and position change sign.
        x_axis = [-x_axis[0], -x_axis[1], x_axis[2]]
        y_axis = [-y_axis[0], -y_axis[1], y_axis[2]]
        z_axis = [-z_axis[0], -z_axis[1], z_axis[2]]
        position = [-position[0], -position[1], position[2]]
    b2w = [x_axis[0], y_axis[0], z_axis[0], position[0],
           x_axis[1], y_axis[1], z_axis[1], position[1],
           x_axis[2], y_axis[2], z_axis[2], position[2]]
    return b2w, mirrored


def _rotation_angle(b2w):
    trace = b2w[0] + b2w[5] + b2w[10]
    return math.acos(max(-1.0, min(1.0, (trace - 1.0) * 0.5)))


def _bind_transform(mesh_node, bone, has_bind_tm):
    """Bone matrix at Skin bind time when Max knows it; the bone's current one otherwise."""
    if has_bind_tm:
        try:
            return rt.skinUtils.GetBoneBindTM(mesh_node, bone), True
        except Exception:
            pass
    return bone.transform, False


def _quantize(influences, limit):
    """Top `limit` influences of one vertex as (bone, 0-255) pairs summing 255, largest first; also whether some
    were cut. The rounding remainder goes on the largest weight so every vertex sums exactly 255."""
    influences.sort(key=lambda item: -item[1])
    truncated = len(influences) > limit
    kept = influences[:limit]
    total = sum(weight for _bone, weight in kept)
    quantized = [[bone, int(weight / total * 255.0 + 0.5)] for bone, weight in kept]
    quantized[0][1] += 255 - sum(weight for _bone, weight in quantized)
    return [(bone, weight) for bone, weight in quantized if weight > 0], truncated


def read_character(root, nodes=None, max_influences=4, face_plus_y=True, rename_profile="none", log=None):
    """Skeleton under root plus the given skinned mesh nodes (default: every mesh skinned to it), in bind pose.
    Returns (objects, skeleton, timings, warnings). objects are PropObjects with the character streams."""
    _ensure_maxscript()
    started = time.perf_counter()
    warnings = []
    max_influences = 8 if int(max_influences) > 4 else 4
    # Selected skinned meshes of this rig when there are any, else every mesh skinned to it.
    meshes = (skinned_nodes(root, nodes) if nodes else []) or skinned_nodes(root)
    scale = float(rt.bridgeUnitToMetres())
    has_bind_tm = bool(rt.execute("try (skinUtils.GetBoneBindTM != undefined) catch false"))
    detail = {"find_meshes_ms": (time.perf_counter() - started) * 1000.0}

    # Weights first: they do not depend on the pose, and Skin answers only while it is enabled.
    skins = []
    for node in meshes:
        modifiers = _skin_modifiers(node)
        if len(modifiers) > 1:
            warnings.append("%s: %d Skin modifiers; only the top one is read." % (node.name, len(modifiers)))
        skin = modifiers[0]
        skin_started = time.perf_counter()
        skins.append((node, skin, _read_skin(node, skin)))
        detail[str(node.name) + " skin_ms"] = (time.perf_counter() - skin_started) * 1000.0

    # Bones: the rig under root, every Skin bone and their ancestors (several tops get a shared synthetic root).
    bone_nodes = {}
    order_tops = []

    def add_with_ancestors(node):
        chain = []
        while node is not None and _handle(node) not in bone_nodes:
            if _is_footsteps(node):
                return
            chain.append(node)
            node = node.parent
        for item in chain:
            bone_nodes[_handle(item)] = item
        if chain and chain[-1].parent is None and _handle(chain[-1]) not in [_handle(top) for top in order_tops]:
            order_tops.append(chain[-1])

    add_with_ancestors(root)
    for bone in _rig_descendants(root):
        add_with_ancestors(bone)
    deform = set()
    for node, _skin, data in skins:
        for bone in data["bones"]:
            if bone is not None and not _is_footsteps(bone):
                add_with_ancestors(bone)
                deform.add(_handle(bone))

    # Bind pose: Biped roots go to figure mode (the pose a Biped is skinned in); restored in finally.
    bipeds = []
    for top in order_tops:
        controller = top.controller
        if str(rt.classOf(controller)) == "Vertical_Horizontal_Turn":
            bipeds.append((controller, bool(controller.figureMode)))
    transforms = {}
    bind_differs = []
    objects = []
    disabled = []
    try:
        for controller, _was in bipeds:
            controller.figureMode = True
        for handle, node in bone_nodes.items():
            transforms[handle] = node.transform
        # A Skin bone's own bind matrix wins over its current transform: the weights were painted against it.
        for mesh_node, _skin, data in skins:
            for bone in data["bones"]:
                if bone is None or _handle(bone) not in bone_nodes:
                    continue
                bind, known = _bind_transform(mesh_node, bone, has_bind_tm)
                if known:
                    current = transforms[_handle(bone)]
                    offset = rt.distance(bind.row4, current.row4) * scale
                    if offset > 0.001:
                        bind_differs.append("%s (%.1f mm)" % (bone.name, offset * 1000.0))
                    transforms[_handle(bone)] = bind

        # Meshes with Skin switched off: the mesh as it was bound, below the Skin.
        for mesh_node, skin, data in skins:
            mesh_started = time.perf_counter()
            disabled.append((skin, bool(skin.enabled)))
            skin.enabled = False
            result = rt.bridgeReadMesh(mesh_node, mesh_node, skeletonSpace=True, faceY=bool(face_plus_y))
            skin.enabled = disabled[-1][1]
            disabled.pop()
            if int(result[7]) != data["vertices"]:
                above = []
                for modifier in mesh_node.modifiers:
                    if modifier == skin:
                        break
                    above.append(str(modifier.name))
                raise RuntimeError("%s: the Skin has %d vertices but the mesh has %d; a modifier above the Skin changes "
                                   "the topology (%s). Move it below the Skin or collapse it." % (
                                       mesh_node.name, data["vertices"], int(result[7]), ", ".join(above) or "none"))
            objects.append((mesh_node, skin, data, result, (time.perf_counter() - mesh_started) * 1000.0))
            detail[str(mesh_node.name) + " mesh_ms"] = objects[-1][4]
    finally:
        for skin, enabled in disabled:
            skin.enabled = enabled
        for controller, was in bipeds:
            controller.figureMode = was
    if bind_differs:
        warnings.append("The rig is not in its Skin bind pose; bind matrices were used for: %s." % ", ".join(bind_differs[:8]))

    # Parent-first order: depth first from each top, children by name (the order the engine sorts to anyway).
    def children_of(node):
        return sorted((child for child in node.children if _handle(child) in bone_nodes), key=lambda item: str(item.name))

    ordered = []

    def visit(node):
        ordered.append(node)
        for child in children_of(node):
            visit(child)

    for top in sorted(order_tops, key=lambda item: (_handle(item) != _handle(root), str(item.name))):
        visit(top)

    renamed = [_rename(str(node.name), rename_profile) for node in ordered]
    mirrored_bones = []
    bones = []
    index_of = {}
    for position, node in enumerate(ordered):
        b2w, mirrored = _orthonormal_b2w(transforms[_handle(node)], scale, face_plus_y)
        if mirrored:
            mirrored_bones.append(str(node.name))
        parent = node.parent
        index_of[_handle(node)] = position
        bones.append({"name": renamed[position],
                      "parent": index_of[_handle(parent)] if parent is not None and _handle(parent) in index_of else -1,
                      "b2w": b2w, "deform": _handle(node) in deform, "source_class": _class_name(node)})

    if mirrored_bones:
        # The engine rejects mirrored bone matrices; Z is rebuilt from X and Y, which keeps the bone's position and
        # its X (length) axis. Biped nubs on one side come mirrored this way and carry no weights.
        warnings.append("Mirrored bone transforms were sent unmirrored (Z axis flipped): %s." % ", ".join(mirrored_bones))

    # One root, near the identity: several tops, or a rotated root the engine does not snap (only a root named
    # Bip01 is snapped), get a synthetic identity root at the origin.
    tops = [bone for bone in bones if bone["parent"] < 0]
    # The loader snaps any root whose name starts with "Bip01" to identity at the origin, translation included. That is
    # right for a Biped root, which carries no weights, but a weighted root (a Mixamo Hips renamed "Bip01 Pelvis", or a
    # plain bone rig named Bip01) would lose its bind position, so it gets the synthetic root above it as well.
    snapped = bones[0]["name"].startswith("Bip01")
    root_weighted = False
    for _node, _skin, data in skins:
        root_slots = set(slot for slot, bone in enumerate(data["bones"])
                         if bone is not None and _handle(bone) == _handle(ordered[0]))
        if root_slots and any(int(index) in root_slots and float(weight) > 0.0
                              for index, weight in zip(data["ids"], data["weights"])):
            root_weighted = True
            break
    needs_root = len(tops) > 1 or (snapped and root_weighted) or (
        not snapped and _rotation_angle(bones[0]["b2w"]) > _ROOT_ANGLE_TOLERANCE)
    if needs_root:
        names = set(bone["name"].lower() for bone in bones)
        root_name = "Bip01" if "bip01" not in names else "Root"
        for bone in bones:
            bone["parent"] = 0 if bone["parent"] < 0 else bone["parent"] + 1
        bones.insert(0, {"name": root_name, "parent": -1, "b2w": [1.0, 0.0, 0.0, 0.0, 0.0, 1.0, 0.0, 0.0, 0.0, 0.0, 1.0, 0.0],
                         "deform": False, "source_class": "synthetic"})
        warnings.append("Added the identity root %s (%s)." % (
            root_name, "several top bones" if len(tops) > 1 else (
                "the weighted root %s would be snapped to the origin" % tops[0]["name"] if snapped
                else "the root %s is rotated" % tops[0]["name"])))
    lowered = {}
    for bone in bones:
        key = bone["name"].lower()
        if key in lowered:
            raise RuntimeError("Two bones are named %s after renaming; bone names must be unique." % bone["name"])
        lowered[key] = True
    bone_index = {}
    offset = 1 if needs_root else 0
    for position, node in enumerate(ordered):
        bone_index[_handle(node)] = position + offset
    profile_labels = {"bip001": "Bip001->Bip01", "mixamo": "Mixamo->Bip01"}
    skeleton = {"root": bones[0]["name"], "unit": "m", "bone_axis": "x", "bones": bones,
                "renamed_prefix": profile_labels.get(rename_profile, "") if any(
                    new != str(node.name) for new, node in zip(renamed, ordered)) else ""}

    # Per-vertex weights in skeleton indices, top N, 255 in total.
    props = []
    for mesh_node, skin, data, result, mesh_ms in objects:
        weight_started = time.perf_counter()
        skin_to_skeleton = []
        dropped = []
        for slot, bone in enumerate(data["bones"]):
            index = bone_index.get(_handle(bone)) if bone is not None else None
            skin_to_skeleton.append(index)
            if index is None:
                dropped.append(data["bone_names"][slot])
        vertices = data["vertices"]
        indices = array.array("H", bytes(2 * 4 * vertices))
        weights = array.array("B", bytes(4 * vertices))
        indices_extra = array.array("H", bytes(2 * 4 * vertices)) if max_influences == 8 else None
        weights_extra = array.array("B", bytes(4 * vertices)) if max_influences == 8 else None
        counts, ids, values = data["counts"], data["ids"], data["weights"]
        cursor = 0
        unweighted = truncated = 0
        used = set()
        for vertex in range(vertices):
            merged = {}
            for _k in range(int(counts[vertex])):
                bone = skin_to_skeleton[int(ids[cursor])]
                weight = float(values[cursor])
                cursor += 1
                if bone is not None and weight > 0.0:
                    merged[bone] = merged.get(bone, 0.0) + weight
            if not merged:
                # No weight (or only on dropped bones): bound rigidly to the root so it still follows the character.
                unweighted += 1
                pairs = [(0, 255)]
            else:
                pairs, cut = _quantize(list(merged.items()), max_influences)
                truncated += 1 if cut else 0
            for slot, (bone, weight) in enumerate(pairs):
                used.add(bone)
                if slot < 4:
                    indices[vertex * 4 + slot] = bone
                    weights[vertex * 4 + slot] = weight
                else:
                    indices_extra[vertex * 4 + slot - 4] = bone
                    weights_extra[vertex * 4 + slot - 4] = weight
        if unweighted:
            warnings.append("%s: %d vertices without weights are bound to the root." % (mesh_node.name, unweighted))
        if truncated:
            warnings.append("%s: %d vertices had more than %d influences; the smallest were dropped." % (
                mesh_node.name, truncated, max_influences))
        if dropped:
            warnings.append("%s: weights on %s were left out (not part of the skeleton)." % (mesh_node.name, ", ".join(dropped)))
        above = []
        for modifier in mesh_node.modifiers:
            if modifier == skin:
                break
            above.append(str(modifier.name))
        if above:
            warnings.append("%s: modifiers above the Skin (%s) are exported in their current state." % (
                mesh_node.name, ", ".join(above)))

        detail[str(mesh_node.name) + " weights_ms"] = (time.perf_counter() - weight_started) * 1000.0
        convert_started = time.perf_counter()
        faces = int(result[0])
        uvs = array.array("f", result[3]) if len(result[3]) else None
        colors = None
        if len(result[4]):
            colors = array.array("B", (min(255, max(0, int(value * 255.0 + 0.5))) for value in result[4]))
        materials = _sub_materials(mesh_node.material)
        count = len(materials)
        # Max material ids are 1-based and wrap around the Multi/Sub list (same as props).
        material_ids = array.array("I", ((int(value) - 1) % count for value in result[5]))
        extra = {"corner_vertex": array.array("I", (int(value) for value in result[6])),
                 "bone_indices": indices, "bone_weights": weights}
        if max_influences == 8:
            extra["bone_indices_extra"] = indices_extra
            extra["bone_weights_extra"] = weights_extra
        skin_report = {"max_influences": max_influences, "bones_used": sorted(used), "unweighted_vertices": unweighted,
                       "truncated_vertices": truncated, "dropped_groups": dropped,
                       "shape_keys": int(rt.bridgeShapeKeyCount(mesh_node))}
        if skin_report["shape_keys"]:
            warnings.append("%s: %d morph targets are not exported yet." % (mesh_node.name, skin_report["shape_keys"]))
        prop = PropObject(mesh_node.name, object_guid(mesh_node), faces, array.array("f", result[1]),
                          array.array("f", result[2]), uvs, colors, material_ids, extra_streams=extra, skin=skin_report)
        prop.materials = [read_material(material) for material in materials]
        # Copying the MAXScript arrays into buffers costs about as much as building them (one pymxs access each).
        detail[str(mesh_node.name) + " convert_ms"] = (time.perf_counter() - convert_started) * 1000.0
        prop.read_ms = mesh_ms + (time.perf_counter() - weight_started) * 1000.0
        props.append(prop)

    timings = {"read_ms": (time.perf_counter() - started) * 1000.0, "objects": len(props), "bones": len(bones),
               "per_object_ms": {prop.name: prop.read_ms for prop in props}, "detail_ms": detail}
    return props, skeleton, timings, warnings


# ---------------------------------------------------------------------------------------------
# Find Textures: link files from a folder to the selected objects' materials (Physical or Standard).

def link_textures_to_nodes(nodes, folder, log):
    # The matching loop is shared with Blender (texlink.link_selected); only the slot assignment is Max specific.
    items = [(str(node.name), str(material.name), material) for node in nodes
             for material in _sub_materials(node.material) if material is not None]
    return texlink.link_selected(items, folder, _apply_to_material, log)


def _bitmap(path):
    texture = rt.Bitmaptexture(filename=path)
    texture.name = os.path.splitext(os.path.basename(path))[0]
    return texture


def _apply_to_material(material, found):
    cls = rt.classOf(material)
    count = 0
    if cls == rt.PhysicalMaterial:
        mapping = {"BaseColor": "base_color_map", "Roughness": "roughness_map", "Glossiness": "roughness_map",
                   "Metallic": "metalness_map", "Emissive": "emit_color_map", "Opacity": "cutout_map",
                   "Height": "displacement_map"}
        for role, item in found.items():
            if role == "Normal":
                bump = rt.Normal_Bump()
                bump.normal_map = _bitmap(item["path"])
                material.bump_map = bump
                material.bump_map_amt = 1.0
                count += 1
            elif role in mapping:
                rt.setProperty(material, mapping[role], _bitmap(item["path"]))
                if role == "Glossiness":
                    material.roughness_inv = True
                count += 1
    elif cls == rt.StandardMaterial:
        mapping = {"BaseColor": "diffuseMap", "Specular": "specularMap", "Glossiness": "glossinessMap",
                   "Opacity": "opacityMap", "Emissive": "selfIllumMap", "Height": "displacementMap"}
        for role, item in found.items():
            if role == "Normal":
                bump = rt.Normal_Bump()
                bump.normal_map = _bitmap(item["path"])
                material.bumpMap = bump
                material.bumpMapAmount = 100
                count += 1
            elif role in mapping:
                rt.setProperty(material, mapping[role], _bitmap(item["path"]))
                count += 1
    # Roles the material has no slot for (ORM, AO, Specular on Physical) still reach the engine: the
    # exporter sends every file found, and the Texture Toolkit packs them.
    material_key = str(material.name)
    _extra_textures[material_key] = [{"path": item["path"], "role": role, "confirmed": False}
                                     for role, item in found.items()]
    return count


_extra_textures = {}


def extra_textures(material_name):
    return _extra_textures.get(material_name, [])
