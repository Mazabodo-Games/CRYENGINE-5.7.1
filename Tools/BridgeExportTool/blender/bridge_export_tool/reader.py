# Copyright 2026 Mazabodo. Custom addition to CRYENGINE 5.7.1, shared with the CRYENGINE community.
# Anyone interested is welcome to use and improve it.

"""Reads evaluated Blender objects into Bridge Export Tool payloads.

Everything is read in bulk with foreach_get into numpy buffers (numpy ships with Blender);
there is no Python loop per vertex or per corner. Modifiers are evaluated through the
depsgraph without being applied to the scene, so custom normals, Weighted Normal and sharp
edges arrive exactly as the viewport shows them.
"""

import os
import time

import bpy
import numpy as np

from bridge_export_core import PropObject

GUID_PROPERTY = "bridge_export_guid"


def object_guid(obj):
    """Stable id stored on the object, so a second export updates the same asset."""
    import uuid
    guid = obj.get(GUID_PROPERTY)
    if not guid:
        guid = str(uuid.uuid4())
        obj[GUID_PROPERTY] = guid
    return guid


def _active_color_attribute(mesh):
    attributes = mesh.color_attributes
    if not len(attributes):
        return None
    name = attributes.render_color_name if hasattr(attributes, "render_color_name") else ""
    return attributes.get(name) if name else attributes.active_color


def read_mesh_object(obj, depsgraph, unit_scale=1.0, root=None, space=None, on_mesh=None):
    """Returns (PropObject without materials, stats). Positions keep the object pivot at the
    origin; rotation and scale of the object are baked so the asset looks as in Blender.
    For a child, positions are relative to the pivot of its top object (root) instead.
    space (characters): a 4x4 world-to-skeleton matrix, already in metres; positions then use the full object
    transform in that space and stats["corner_vertex"] holds the mesh vertex of every corner. on_mesh(mesh) runs
    on the evaluated mesh before it is freed; its return value is stats["on_mesh"]."""
    started = time.perf_counter()
    evaluated = obj.evaluated_get(depsgraph)
    mesh = evaluated.to_mesh(preserve_all_data_layers=True, depsgraph=depsgraph)
    try:
        mesh.calc_loop_triangles()
        triangle_count = len(mesh.loop_triangles)
        if triangle_count == 0:
            raise ValueError("%s has no faces." % obj.name)

        corner_loops = np.empty(triangle_count * 3, dtype=np.int32)
        mesh.loop_triangles.foreach_get("loops", corner_loops)
        material_ids = np.empty(triangle_count, dtype=np.uint32)
        mesh.loop_triangles.foreach_get("material_index", material_ids)

        loop_vertex = np.empty(len(mesh.loops), dtype=np.int32)
        mesh.loops.foreach_get("vertex_index", loop_vertex)
        coordinates = np.empty(len(mesh.vertices) * 3, dtype=np.float32)
        mesh.vertices.foreach_get("co", coordinates)
        loop_normals = np.empty(len(mesh.loops) * 3, dtype=np.float32)
        if hasattr(mesh, "corner_normals"):
            mesh.corner_normals.foreach_get("vector", loop_normals)
        else:
            mesh.calc_normals_split()
            mesh.loops.foreach_get("normal", loop_normals)

        positions = coordinates.reshape(-1, 3)[loop_vertex[corner_loops]]
        normals = loop_normals.reshape(-1, 3)[corner_loops]

        if space is not None:
            # Skinned meshes share the skeleton's frame, so the object location is kept (relative to the skeleton).
            full = np.array(space @ obj.matrix_world, dtype=np.float64)
            basis = full[:3, :3]
            positions = positions.astype(np.float64) @ basis.T + full[:3, 3]
        else:
            # Object rotation and scale (not location) in metres; the pivot stays at the origin.
            basis = np.array(obj.matrix_world.to_3x3(), dtype=np.float64) * unit_scale
            positions = positions.astype(np.float64) @ basis.T
        if space is None and root is not None and root is not obj:
            offset = np.array(obj.matrix_world.translation - root.matrix_world.translation, dtype=np.float64) * unit_scale
            positions = positions + offset
        positions = positions.astype(np.float32)
        normal_basis = np.linalg.inv(basis).T
        normals = normals.astype(np.float64) @ normal_basis.T
        lengths = np.linalg.norm(normals, axis=1, keepdims=True)
        normals = (normals / np.maximum(lengths, 1e-12)).astype(np.float32)
        if np.linalg.det(basis) < 0.0:
            # A mirrored transform flips the winding; swap two corners to keep faces outward.
            order = np.arange(triangle_count * 3).reshape(-1, 3)[:, [0, 2, 1]].reshape(-1)
            positions = positions[order]
            normals = normals[order]
            corner_loops = corner_loops[order]

        uvs = None
        uv_layer = None
        for layer in mesh.uv_layers:
            if layer.active_render:
                uv_layer = layer
        uv_layer = uv_layer or mesh.uv_layers.active
        if uv_layer is not None:
            loop_uvs = np.empty(len(mesh.loops) * 2, dtype=np.float32)
            uv_layer.uv.foreach_get("vector", loop_uvs)
            uvs = np.ascontiguousarray(loop_uvs.reshape(-1, 2)[corner_loops])

        colors = None
        color_attribute = _active_color_attribute(mesh)
        if color_attribute is not None:
            count = len(color_attribute.data)
            values = np.empty(count * 4, dtype=np.float32)
            # Vertex paint is authored in sRGB; the engine stores 8 bit values as painted.
            key = "color_srgb" if hasattr(color_attribute.data[0], "color_srgb") else "color"
            color_attribute.data.foreach_get(key, values)
            values = values.reshape(-1, 4)
            if color_attribute.domain == "POINT":
                values = values[loop_vertex[corner_loops]]
            else:
                values = values[corner_loops]
            colors = np.ascontiguousarray(np.clip(values * 255.0 + 0.5, 0, 255).astype(np.uint8))

        prop = PropObject(
            name=obj.name,
            guid=object_guid(obj),
            triangles=triangle_count,
            positions=np.ascontiguousarray(positions),
            normals=np.ascontiguousarray(normals),
            uvs=uvs,
            colors=colors,
            material_ids=np.ascontiguousarray(material_ids),
            parent=object_guid(root) if root is not None and root is not obj else None,
        )
        stats = {"read_ms": (time.perf_counter() - started) * 1000.0, "triangles": triangle_count}
        if space is not None:
            # Lets the engine weld corners back into the DCC vertices and look their weights up.
            stats["corner_vertex"] = np.ascontiguousarray(loop_vertex[corner_loops].astype(np.uint32))
            stats["vertex_count"] = len(mesh.vertices)
        if on_mesh is not None:
            stats["on_mesh"] = on_mesh(mesh)
        return prop, stats
    finally:
        evaluated.to_mesh_clear()


# ---------------------------------------------------------------------------------------------
# Materials: only texture paths and their role travel; the engine side converts and links them.

def _image_path(image, unpack_folder):
    if image is None:
        return None
    if image.packed_file is not None:
        # Packed images have no file the converter could read; write the original bytes once.
        os.makedirs(unpack_folder, exist_ok=True)
        name = bpy.path.basename(image.filepath) or (image.name + ".png")
        target = os.path.join(unpack_folder, name)
        if not os.path.exists(target) or os.path.getsize(target) != image.packed_file.size:
            with open(target, "wb") as handle:
                handle.write(image.packed_file.data)
        return target
    path = bpy.path.abspath(image.filepath, library=image.library)
    path = os.path.normpath(path)
    return path if os.path.isfile(path) else None


def _upstream_images(socket, visited=None):
    """(image node, path of node types walked) for every image feeding a socket."""
    visited = visited if visited is not None else set()
    found = []
    for link in socket.links:
        node = link.from_node
        if node in visited:
            continue
        visited.add(node)
        if node.type == "TEX_IMAGE":
            found.append((node, link.from_socket.name))
            continue
        for input_socket in node.inputs:
            for image_node, via in _upstream_images(input_socket, visited):
                found.append((image_node, node.type + ">" + via))
    return found


_SOCKET_ROLES = {
    "Base Color": "BaseColor",
    "Roughness": "Roughness",
    "Metallic": "Metallic",
    "Normal": "Normal",
    "Emission Color": "Emissive",
    "Emission": "Emissive",
    "Alpha": "Opacity",
    "Specular IOR Level": "Specular",
    "Subsurface Weight": "SSS",
}


def read_material(material, unpack_folder, warnings):
    result = {
        "name": material.name if material else "Default",
        "base_color": [0.8, 0.8, 0.8, 1.0],
        "roughness": 0.5,
        "metallic": 0.0,
        "emissive": [0.0, 0.0, 0.0],
        "opacity_mode": "opaque",
        "two_sided": False,
        "textures": [],
    }
    if material is None or not material.use_nodes or material.node_tree is None:
        if material is not None:
            result["base_color"] = list(material.diffuse_color)
        return result

    tree = material.node_tree
    principled = next((node for node in tree.nodes if node.type == "BSDF_PRINCIPLED"), None)
    seen_paths = set()

    def add_texture(image_node, role, confirmed):
        path = _image_path(image_node.image, unpack_folder)
        if not path:
            if image_node.image is not None:
                warnings.append("%s: image '%s' has no file on disk." % (material.name, image_node.image.name))
            return
        key = os.path.normcase(path)
        if key in seen_paths:
            return
        seen_paths.add(key)
        entry = {"path": path, "role": role, "confirmed": confirmed}
        # Code Modification - Bridge Export Tool Character Materials: Images packed by the FBX import are written to
        # the unpack folder; the folder they were imported from (a Character Creator ".fbm") tells the character
        # material step where the description of the remaining maps is.
        source = os.path.normpath(bpy.path.abspath(image_node.image.filepath, library=image_node.image.library)) \
            if image_node.image.packed_file is not None and image_node.image.filepath else ""
        if source and os.path.normcase(source) != key:
            entry["source"] = source
        # End of Code Modification - Bridge Export Tool Character Materials
        result["textures"].append(entry)

    if principled is not None:
        inputs = principled.inputs
        if "Base Color" in inputs and not inputs["Base Color"].is_linked:
            result["base_color"] = list(inputs["Base Color"].default_value)
        if "Roughness" in inputs and not inputs["Roughness"].is_linked:
            result["roughness"] = float(inputs["Roughness"].default_value)
        if "Metallic" in inputs and not inputs["Metallic"].is_linked:
            result["metallic"] = float(inputs["Metallic"].default_value)
        emission = inputs.get("Emission Color") or inputs.get("Emission")
        strength = inputs.get("Emission Strength")
        if emission is not None and not emission.is_linked and strength is not None:
            result["emissive"] = [c * float(strength.default_value) for c in list(emission.default_value)[:3]]
        for socket_name, role in _SOCKET_ROLES.items():
            socket = inputs.get(socket_name)
            if socket is None:
                continue
            for image_node, via in _upstream_images(socket):
                node_role = role
                if role == "Roughness" and ("INVERT" in via or "MATH" in via):
                    # Gloss maps reach Roughness through an Invert (or 1 - x) node.
                    node_role = "Glossiness"
                if role == "BaseColor" and ("MIX" in via) and len(_upstream_images(socket)) > 1 and image_node.image \
                        and "ao" in image_node.image.name.lower():
                    node_role = "AmbientOcclusion"
                # A channel split only means a packed map on scalar inputs; normal maps are split for green flips.
                if role in ("Roughness", "Metallic", "Glossiness") and \
                        ("SEPRGB" in via or "SEPARATE_COLOR" in via or "SEPARATE_RGB" in via):
                    node_role = "Packed"
                add_texture(image_node, node_role, True)
                if role == "Opacity":
                    result["opacity_mode"] = "alpha_test"

    # Code Modification - Bridge Export Tool Find Textures: roles found by "Find textures (selected)" that have no
    # Principled input (ORM, AO, Specular...) travel with their role, like the 3ds Max tool's extra textures.
    for item in _extra_textures.get(material.name, []):
        key = os.path.normcase(item["path"])
        if key not in seen_paths and os.path.isfile(item["path"]):
            seen_paths.add(key)
            result["textures"].append({"path": item["path"], "role": item["role"], "confirmed": False})
    # End of Code Modification - Bridge Export Tool Find Textures

    # Images present in the tree but not connected to a Principled input (height, unused AO...)
    # still travel: the Texture Toolkit classifies them by name.
    for node in tree.nodes:
        if node.type == "TEX_IMAGE":
            add_texture(node, "Unclassified", False)

    method = getattr(material, "surface_render_method", "") or getattr(material, "blend_method", "")
    if method in ("CLIP", "HASHED", "DITHERED") and result["opacity_mode"] == "alpha_test":
        result["two_sided"] = True
    return result


# Code Modification - Bridge Export Tool Find Textures: "Find textures (selected)", the 3ds Max button. The matcher and
# the loop are shared (bridge_export_core.texlink.link_selected); this part wires the files found into the Principled
# BSDF, the slots the 3ds Max tool fills on a Physical material (texlink.SLOT_ROLES).
_extra_textures = {}  # material name -> every texture found for it, with its role
FIND_NODE_PREFIX = "BridgeFind_"  # nodes made by Find textures; a new run replaces them instead of piling up


def link_textures_to_objects(objects, folder, log):
    from bridge_export_core import texlink
    items = [(obj.name, slot.material.name, slot.material) for obj in objects for slot in obj.material_slots
             if slot.material is not None]
    return texlink.link_selected(items, folder, _apply_to_material, log)


def _apply_to_material(material, found):
    from bridge_export_core import texlink
    _extra_textures[material.name] = [{"path": item["path"], "role": role, "confirmed": False}
                                      for role, item in found.items()]
    if not found:
        return 0
    material.use_nodes = True
    tree = material.node_tree
    for node in [node for node in tree.nodes if node.name.startswith(FIND_NODE_PREFIX)]:
        tree.nodes.remove(node)
    output = next((node for node in tree.nodes if node.type == "OUTPUT_MATERIAL"), None) or \
        tree.nodes.new("ShaderNodeOutputMaterial")
    principled = next((node for node in tree.nodes if node.type == "BSDF_PRINCIPLED"), None)
    if principled is None:
        principled = tree.nodes.new("ShaderNodeBsdfPrincipled")
        tree.links.new(principled.outputs["BSDF"], output.inputs["Surface"])

    def new(kind, role, offset):
        node = tree.nodes.new(kind)
        node.name = node.label = FIND_NODE_PREFIX + role
        node.location = (principled.location.x - 320.0 * offset, principled.location.y - (60.0 * len(tree.nodes)) % 900.0)
        return node

    count = 0
    for role, item in found.items():
        if role not in texlink.SLOT_ROLES:
            continue
        image_node = new("ShaderNodeTexImage", role, 2 if role in ("Normal", "Glossiness", "Height") else 1)
        image_node.image = bpy.data.images.load(item["path"], check_existing=True)
        if role not in ("BaseColor", "Emissive"):
            # Data maps must not be colour managed.
            image_node.image.colorspace_settings.name = "Non-Color"
        color = image_node.outputs["Color"]
        if role == "BaseColor":
            tree.links.new(color, principled.inputs["Base Color"])
        elif role == "Normal":
            normal_map = new("ShaderNodeNormalMap", role + "_Map", 1)
            tree.links.new(color, normal_map.inputs["Color"])
            tree.links.new(normal_map.outputs["Normal"], principled.inputs["Normal"])
        elif role == "Roughness":
            tree.links.new(color, principled.inputs["Roughness"])
        elif role == "Glossiness":
            # Gloss is inverted roughness; the reader recognises the Invert and sends it as Glossiness.
            invert = new("ShaderNodeInvert", role + "_Invert", 1)
            tree.links.new(color, invert.inputs["Color"])
            tree.links.new(invert.outputs["Color"], principled.inputs["Roughness"])
        elif role == "Metallic":
            tree.links.new(color, principled.inputs["Metallic"])
        elif role == "Emissive":
            emission = principled.inputs.get("Emission Color") or principled.inputs.get("Emission")
            tree.links.new(color, emission)
            strength = principled.inputs.get("Emission Strength")
            if strength is not None and strength.default_value <= 0.0:
                strength.default_value = 1.0
        elif role == "Opacity":
            tree.links.new(color, principled.inputs["Alpha"])
        elif role == "Height":
            displacement = new("ShaderNodeDisplacement", role + "_Displacement", 1)
            tree.links.new(color, displacement.inputs["Height"])
            tree.links.new(displacement.outputs["Displacement"], output.inputs["Displacement"])
        count += 1
    return count
# End of Code Modification - Bridge Export Tool Find Textures


def top_objects(objects):
    """Mesh objects with no ancestor among the given ones: each becomes one asset."""
    chosen = set(o for o in objects if o.type == "MESH")
    tops = []
    for obj in objects:
        if obj not in chosen:
            continue
        parent = obj.parent
        while parent is not None and parent not in chosen:
            parent = parent.parent
        if parent is None:
            tops.append(obj)
    return tops


def expand_hierarchy(objects, include_children=True):
    """[(object, top object)]: each top object followed by its mesh children (any depth), so a model with
    children is sent as one asset whose parts each get their own collision."""
    pairs = []
    for top in top_objects(objects):
        pairs.append((top, top))
        if include_children:
            pairs.extend((child, top) for child in top.children_recursive if child.type == "MESH")
    return pairs


def read_objects(objects, context, unpack_folder, include_children=True):
    """Reads mesh objects and their mesh children; returns (list of PropObject, timings dict, warnings)."""
    started = time.perf_counter()
    depsgraph = context.evaluated_depsgraph_get()
    unit_scale = context.scene.unit_settings.scale_length or 1.0
    props = []
    warnings = []
    for obj, root in expand_hierarchy(objects, include_children):
        prop, _stats = read_mesh_object(obj, depsgraph, unit_scale, root)
        slots = [slot.material for slot in obj.material_slots] or [None]
        prop.materials = [read_material(material, unpack_folder, warnings) for material in slots]
        props.append(prop)
    timings = {"read_ms": (time.perf_counter() - started) * 1000.0, "objects": len(props)}
    return props, timings, warnings


# ---------------------------------------------------------------------------------------------
# Characters: one armature (the skeleton) and the meshes it deforms, read in the bind (rest) pose.
# Skeleton space is the world with the armature's location removed, in metres, optionally turned to face +Y; the
# armature object's rotation and scale stay in, so an imported rig (rotated, centimetre scale) arrives Z-up in metres.

ROOT_NAME = "Bip01"
MIN_WEIGHT = 0.01
# The engine rejects a root bone turned more than 0.14 rad from identity; a clearly smaller tolerance keeps the
# decision away from that edge.
ROOT_ANGLE_TOLERANCE = 0.01
ROOT_OFFSET_TOLERANCE = 0.001

RENAME_PROFILES = (
    ("NONE", "None", "Keep the bone names"),
    ("BIP001", "Bip001 -> Bip01", "Rename the Bip001 prefix to Bip01"),
    ("MIXAMO", "Mixamo -> Bip01", "Rename the Mixamo bones (Hips, LeftArm...) to the Bip01 names"),
)
_RENAMED_PREFIX = {"NONE": "", "BIP001": "Bip001->Bip01", "MIXAMO": "Mixamo->Bip01"}


def _mixamo_names():
    """Mixamo base name (prefix removed) -> Bip01 name; the same table CE_Mixamo_To_Bip01_FULL.py applies."""
    names = {"Hips": "Pelvis", "Spine": "Spine", "Spine1": "Spine1", "Spine2": "Spine2", "Neck": "Neck",
             "Head": "Head", "HeadTop_End": "HeadNub"}
    for side, letter in (("Left", "L"), ("Right", "R")):
        names.update({side + "Shoulder": letter + " Clavicle", side + "Arm": letter + " UpperArm",
                      side + "ForeArm": letter + " Forearm", side + "Hand": letter + " Hand",
                      side + "UpLeg": letter + " Thigh", side + "Leg": letter + " Calf", side + "Foot": letter + " Foot",
                      side + "ToeBase": letter + " Toe0", side + "Toe_End": letter + " Toe0Nub"})
        for number, finger in enumerate(("Thumb", "Index", "Middle", "Ring", "Pinky")):
            for segment, suffix in ((1, ""), (2, "1"), (3, "2"), (4, "Nub")):
                names["%sHand%s%d" % (side, finger, segment)] = "%s Finger%d%s" % (letter, number, suffix)
    return {key: ROOT_NAME + " " + value for key, value in names.items()}


_MIXAMO_NAMES = _mixamo_names()


def rename_bone(name, profile):
    """Engine name of a Blender bone under a rename profile; names the profile does not know are kept."""
    if profile == "BIP001" and name.startswith("Bip001"):
        return ROOT_NAME + name[len("Bip001"):]
    if profile == "MIXAMO":
        import re
        base = re.sub(r"^mixamorig\d*[:_|]", "", name)
        return _MIXAMO_NAMES.get(base, name)
    return name


def find_armature(objects):
    """The armature among the objects, or the armature deforming the first skinned mesh among them."""
    for obj in objects:
        if obj is not None and obj.type == "ARMATURE":
            return obj
    for obj in objects:
        if obj is not None and obj.type == "MESH" and obj.find_armature() is not None:
            return obj.find_armature()
    return None


def skinned_meshes(armature, scene):
    """Mesh objects of the scene deformed by the armature (Armature modifier or armature parent)."""
    return [obj for obj in scene.objects if obj.type == "MESH" and obj.find_armature() == armature]


def skeleton_space(armature, unit_scale, face_plus_y):
    """World -> skeleton space (4x4): armature location removed, metres, turned 180 degrees about Z when asked."""
    from mathutils import Matrix
    space = Matrix.Scale(unit_scale, 4) @ Matrix.Translation(-armature.matrix_world.translation)
    if face_plus_y:
        # Blender characters face -Y; the engine expects +Y forward. Bones and meshes get the same turn.
        import math
        space = Matrix.Rotation(math.pi, 4, "Z") @ space
    return space


def _orthonormal(matrix):
    """(3x3 rotation without scale or shear, True when the source axes were mirrored). The engine requires
    orthonormal right-handed bone matrices; a scaled armature (an imported rig in centimetres) has scaled ones."""
    m = np.array(matrix, dtype=np.float64)
    x = m[:, 0] / max(np.linalg.norm(m[:, 0]), 1e-12)
    y = m[:, 1] - x * np.dot(x, m[:, 1])
    y = y / max(np.linalg.norm(y), 1e-12)
    z = np.cross(x, y)
    return np.stack([x, y, z], axis=1), bool(np.linalg.det(m) < 0.0)


def _b2w(rotation, translation):
    """12 floats, row-major 3x4 [r00, r01, r02, tx, r10, ...]: the protocol's bone-to-world layout."""
    return [float(v) for row in range(3) for v in (rotation[row, 0], rotation[row, 1], rotation[row, 2], translation[row])]


def _rotation_angle(rotation):
    return float(np.arccos(np.clip((np.trace(rotation) - 1.0) * 0.5, -1.0, 1.0)))


def read_skeleton(armature, space, rename_profile="NONE"):
    """Returns (skeleton dict for the protocol, {Blender bone name: bone index}, warnings). Bones are parent-first.
    A synthetic identity root named Bip01 is added unless the rig already has a single root bone named Bip01."""
    warnings = []
    world = space @ armature.matrix_world
    data_bones = list(armature.data.bones)
    if not data_bones:
        raise ValueError("%s has no bones." % armature.name)
    # Depth-first from the roots keeps every parent before its children (the protocol's order).
    ordered = []
    stack = [bone for bone in reversed(data_bones) if bone.parent is None]
    while stack:
        bone = stack.pop()
        ordered.append(bone)
        stack.extend(reversed(list(bone.children)))

    bones = []
    lookup = {}
    names = {}
    for bone in ordered:
        matrix = np.array(world @ bone.matrix_local, dtype=np.float64)
        rotation, mirrored = _orthonormal(matrix[:3, :3])
        if mirrored:
            warnings.append("Bone %s has mirrored axes; it was made right-handed (the engine rejects mirrored bones)."
                            % bone.name)
        name = rename_bone(bone.name, rename_profile)
        if name in names:
            raise ValueError("Two bones are named %s after the rename (%s and %s)." % (name, names[name], bone.name))
        names[name] = bone.name
        lookup[bone.name] = len(bones)
        bones.append({"name": name, "parent": lookup[bone.parent.name] if bone.parent is not None else -1,
                      "rotation": rotation, "translation": matrix[:3, 3], "deform": bool(bone.use_deform)})

    roots = [bone for bone in bones if bone["parent"] < 0]
    first = roots[0]
    keep_root = len(roots) == 1 and first["name"] == ROOT_NAME
    if keep_root:
        angle = _rotation_angle(first["rotation"])
        offset = float(np.linalg.norm(first["translation"]))
        if angle > ROOT_ANGLE_TOLERANCE or offset > ROOT_OFFSET_TOLERANCE:
            # The engine forces a root named Bip01 to identity at load; sending identity keeps the bind pose consistent.
            warnings.append("Root bone %s is turned %.1f degrees and %.3f m off the origin; it is sent at the identity "
                            "(the engine forces a Bip01 root there)." % (ROOT_NAME, np.degrees(angle), offset))
            first["rotation"] = np.identity(3)
            first["translation"] = np.zeros(3)
    else:
        if ROOT_NAME in names:
            raise ValueError("A bone named %s exists but is not the only root; rename it or parent the other roots "
                             "under it." % ROOT_NAME)
        # Imported rigs (Mixamo Hips, rotated roots) and rigs with several roots need one identity root at the origin.
        for bone in bones:
            bone["parent"] = bone["parent"] + 1 if bone["parent"] >= 0 else 0
        bones.insert(0, {"name": ROOT_NAME, "parent": -1, "rotation": np.identity(3), "translation": np.zeros(3),
                         "deform": False})
        lookup = {key: index + 1 for key, index in lookup.items()}

    skeleton = {"root": ROOT_NAME,
                "bones": [{"name": bone["name"], "parent": bone["parent"], "b2w": _b2w(bone["rotation"], bone["translation"]),
                           "deform": bone["deform"]} for bone in bones],
                "renamed_prefix": _RENAMED_PREFIX.get(rename_profile, "")}
    if len(bones) >= 1024:
        warnings.append("%d bones: the engine loads at most 1023." % len(bones))
    return skeleton, lookup, warnings


def _collect_weights(obj, group_to_bone):
    """Reads the vertex groups of the evaluated mesh: (vertex, bone, weight) arrays and the names of groups with
    weights that map to no deform bone. One pass over the vertices; the packing runs in numpy."""
    def collect(mesh):
        vertices, bones, weights = [], [], []
        dropped = set()
        count = len(group_to_bone)
        for vertex in mesh.vertices:
            index = vertex.index
            for element in vertex.groups:
                weight = element.weight
                if weight <= 0.0:
                    continue
                group = element.group
                bone = group_to_bone[group] if group < count else -1
                if bone < 0:
                    dropped.add(group)
                    continue
                vertices.append(index)
                bones.append(bone)
                weights.append(weight)
        names = sorted(obj.vertex_groups[g].name for g in dropped if g < len(obj.vertex_groups))
        return (np.array(vertices, dtype=np.int64), np.array(bones, dtype=np.int64),
                np.array(weights, dtype=np.float64), names)
    return collect


def pack_weights(vertex_count, vertices, bones, weights, max_influences, root_index=0):
    """Per-vertex bone indices (uint16) and weights (uint8) with max_influences slots. Keeps the largest
    influences, drops those under 1%, renormalises and quantises to a sum of 255 with the rounding remainder on the
    largest weight. Vertices without weight go fully to the root. Returns (indices, weights, stats)."""
    influences = int(max_influences)
    order = np.lexsort((-weights, vertices))
    vertices, bones, weights = vertices[order], bones[order], weights[order]
    counts = np.bincount(vertices, minlength=vertex_count)
    starts = np.concatenate(([0], np.cumsum(counts)[:-1])).astype(np.int64)
    rank = np.arange(len(vertices), dtype=np.int64) - starts[vertices] if len(vertices) else np.zeros(0, np.int64)
    truncated = int(np.count_nonzero(counts > influences))

    keep = rank < influences
    vertices, bones, weights, rank = vertices[keep], bones[keep], weights[keep], rank[keep]
    totals = np.bincount(vertices, weights=weights, minlength=vertex_count)
    weights = weights / totals[vertices]
    # Sorted largest first, so dropping small weights only removes the tail and the remaining ranks stay 0..n-1.
    keep = weights >= MIN_WEIGHT
    vertices, bones, weights, rank = vertices[keep], bones[keep], weights[keep], rank[keep]
    totals = np.bincount(vertices, weights=weights, minlength=vertex_count)
    weights = weights / totals[vertices]

    quantised = np.floor(weights * 255.0 + 0.5).astype(np.int64)
    sums = np.bincount(vertices, weights=quantised, minlength=vertex_count).astype(np.int64)
    largest = rank == 0
    quantised[largest] += 255 - sums[vertices[largest]]

    out_indices = np.zeros((vertex_count, influences), dtype=np.uint16)
    out_weights = np.zeros((vertex_count, influences), dtype=np.uint8)
    out_indices[vertices, rank] = bones
    out_weights[vertices, rank] = quantised
    used = np.bincount(vertices, minlength=vertex_count)
    unweighted = used == 0
    out_indices[unweighted, 0] = root_index
    out_weights[unweighted, 0] = 255
    bones_used = set(np.unique(bones).tolist())
    if np.any(unweighted):
        bones_used.add(root_index)
    stats = {"max_influences": int(used.max()) if vertex_count and len(vertices) else (1 if vertex_count else 0),
             "bones_used": len(bones_used), "unweighted_vertices": int(np.count_nonzero(unweighted)),
             "truncated_vertices": truncated}
    return out_indices, out_weights, stats


def read_character(armature, context, unpack_folder, max_influences=4, face_plus_y=True, rename_profile="NONE",
                   meshes=None):
    """Reads the armature and its skinned meshes in the rest pose. Returns (objects, skeleton, timings, warnings):
    objects are PropObjects with the character streams and the 'skin' half of the bone report."""
    started = time.perf_counter()
    if armature is None or armature.type != "ARMATURE":
        raise ValueError("Pick an armature (the skeleton) first.")
    meshes = skinned_meshes(armature, context.scene) if meshes is None else meshes
    unit_scale = context.scene.unit_settings.scale_length or 1.0
    space = skeleton_space(armature, unit_scale, face_plus_y)
    warnings = []
    objects = []
    data = armature.data
    previous_pose = data.pose_position
    try:
        # The bind pose is the rest pose; switch only for the read and always put the user's choice back.
        data.pose_position = "REST"
        context.view_layer.update()
        depsgraph = context.evaluated_depsgraph_get()
        skeleton, lookup, skeleton_warnings = read_skeleton(armature, space, rename_profile)
        warnings.extend(skeleton_warnings)
        deform = {name: index for name, index in lookup.items() if data.bones[name].use_deform}
        for obj in meshes:
            group_to_bone = [deform.get(group.name, -1) for group in obj.vertex_groups]
            prop, stats = read_mesh_object(obj, depsgraph, space=space, on_mesh=_collect_weights(obj, group_to_bone))
            vertices, bones, weights, dropped = stats["on_mesh"]
            vertex_count = stats["vertex_count"]
            indices, packed, skin = pack_weights(vertex_count, vertices, bones, weights, max_influences)
            extra = {"corner_vertex": stats["corner_vertex"],
                     "bone_indices": np.ascontiguousarray(indices[:, :4]),
                     "bone_weights": np.ascontiguousarray(packed[:, :4])}
            if int(max_influences) == 8:
                extra["bone_indices_extra"] = np.ascontiguousarray(indices[:, 4:8])
                extra["bone_weights_extra"] = np.ascontiguousarray(packed[:, 4:8])
            prop.streams.update(extra)
            keys = obj.data.shape_keys
            shape_keys = max(0, len(keys.key_blocks) - 1) if keys is not None else 0
            if keys is not None and any(block.value != 0.0 for block in list(keys.key_blocks)[1:]):
                warnings.append("%s: shape keys are not exported and some are active; the bind mesh includes them." % obj.name)
            skin.update({"dropped_groups": dropped, "shape_keys": shape_keys})
            prop.skin = skin
            for modifier in obj.modifiers:
                if modifier.type == "ARMATURE" and getattr(modifier, "use_deform_preserve_volume", False):
                    warnings.append("%s: Preserve Volume is on; the engine blends linearly, so joints can look thinner."
                                    % obj.name)
            if vertex_count > 65536:
                warnings.append("%s has %d vertices; one .skin holds at most 65536." % (obj.name, vertex_count))
            slots = [slot.material for slot in obj.material_slots] or [None]
            prop.materials = [read_material(material, unpack_folder, warnings) for material in slots]
            objects.append(prop)
    finally:
        data.pose_position = previous_pose
        context.view_layer.update()
    timings = {"read_ms": (time.perf_counter() - started) * 1000.0, "objects": len(objects),
               "bones": len(skeleton["bones"])}
    return objects, skeleton, timings, warnings
