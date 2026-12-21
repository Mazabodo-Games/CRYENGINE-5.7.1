# Copyright 2026 Mazabodo. Custom addition to CRYENGINE 5.7.1, shared with the CRYENGINE community.
# Anyone interested is welcome to use and improve it.

"""Unified texture matcher for "Find Textures" / "Link Textures to Selected" (Blender and 3ds Max).

Port of the user's "Materials - Find textures on selected path v2.ms" workflow (selection based,
one recursive index per run, M_ -> T_, Multi/Sub walk, first match wins per slot) with the
TexturePacker v4 alias tables and its "cut the last _Segment" fallback. Fixes of the old script:
Glossiness and Specular are separate roles, Physical/Principled materials are supported, and a
material variant (M_ToolBox_Red) also finds the textures shared by the asset (T_ToolBox_Normal).

This is the offline fallback; with Sandbox connected the engine side classifies with the Texture
Toolkit classifier, so there is still only one rule set that converts textures.
Python 3.7 compatible, standard library only.
"""

import os
import re

EXTENSIONS = (".tif", ".tiff", ".tga", ".png", ".jpg", ".jpeg", ".exr", ".psd")
SKIP_FOLDERS = ("_sourcetextures",)

# Suffix (lower case, separators removed) -> role. Longest suffix wins.
ROLE_ALIASES = {
    "BaseColor": ("basecolor", "albedo", "diffuse", "diff", "color", "colour", "col", "bc", "d"),
    "Normal": ("normal", "normalmap", "nrm", "nor", "n", "ddn", "ddna", "normalgl", "normaldx", "nrmgl", "nrmdx"),
    "Roughness": ("roughness", "rough", "rgh", "r"),
    "Metallic": ("metallic", "metalness", "metal", "mtl", "m"),
    "Glossiness": ("glossiness", "gloss", "smoothness", "gls"),
    "Specular": ("specular", "spec", "spc", "s"),
    "AmbientOcclusion": ("ambientocclusion", "occlusion", "ao"),
    "Packed": ("orm", "occlusionroughnessmetallic", "mra", "arm", "rma"),
    "Height": ("height", "displacement", "displ", "disp", "h", "bump"),
    "Emissive": ("emissive", "emission", "emit", "em", "e", "glow"),
    "Opacity": ("opacity", "alpha", "mask", "cutout", "transparency", "o"),
    "SSS": ("sss", "subsurface", "scattering"),
    "Translucency": ("translucency", "trans", "thickness"),
}
_SUFFIX_TO_ROLE = {}
for _role, _aliases in ROLE_ALIASES.items():
    for _alias in _aliases:
        _SUFFIX_TO_ROLE[_alias] = _role

NAMING_PROFILES = ("CRYENGINE", "Unreal", "Generic PBR", "Character Creator")


def _compact(text):
    return re.sub(r"[\s_\-.]+", "", text.lower())


def index_folder(folder):
    """{lower stem: path}, recursive, built once per run; the first extension in EXTENSIONS wins."""
    index = {}
    for root, folders, files in os.walk(folder):
        folders[:] = [name for name in folders if name.lower() not in SKIP_FOLDERS]
        for name in files:
            stem, ext = os.path.splitext(name)
            ext = ext.lower()
            if ext not in EXTENSIONS:
                continue
            key = stem.lower()
            current = index.get(key)
            if current is None or EXTENSIONS.index(ext) < EXTENSIONS.index(os.path.splitext(current)[1].lower()):
                index[key] = os.path.join(root, name)
    return index


def base_candidates(material_name, object_name=""):
    """Prefixes to look for, most specific first."""
    names = []

    def add(name):
        name = name.strip().lower()
        if name and name not in names:
            names.append(name)

    material = material_name or ""
    lower = material.lower()
    swapped = "t_" + material[2:] if lower.startswith("m_") else material
    add(swapped)
    # Variant materials share the asset's textures: M_ToolBox_Red -> T_ToolBox.
    parts = swapped.split("_")
    for cut in range(len(parts) - 1, 1, -1):
        add("_".join(parts[:cut]))
    if object_name:
        obj = object_name[3:] if object_name.lower().startswith("sm_") else object_name
        add("t_" + obj)
        add(obj)
    add(material)
    return names


def classify_suffix(suffix):
    """Role of a name suffix such as 'BaseColor', 'Normal_GL' or 'ddna'; None when unknown."""
    compact = _compact(suffix)
    if compact in _SUFFIX_TO_ROLE:
        return _SUFFIX_TO_ROLE[compact]
    # Fuzzy rule from TexturePacker v4: drop the last segment and try again (T_X_Normal_4k).
    segments = [s for s in re.split(r"[_\-.\s]+", suffix) if s]
    while len(segments) > 1:
        segments = segments[:-1]
        compact = _compact("".join(segments))
        if compact in _SUFFIX_TO_ROLE:
            return _SUFFIX_TO_ROLE[compact]
    for segment in reversed(re.split(r"[_\-.\s]+", suffix)):
        role = _SUFFIX_TO_ROLE.get(_compact(segment))
        if role:
            return role
    return None


def find_textures(material_name, object_name, index):
    """{role: {"path", "base", "confirmed": False}} for one material; first match wins per role and a
    variant-specific file beats the shared one (more specific bases are tried first)."""
    found = {}
    for base in base_candidates(material_name, object_name):
        prefix = base + "_"
        for stem, path in sorted(index.items()):
            if not stem.startswith(prefix):
                continue
            role = classify_suffix(stem[len(prefix):])
            if role and role not in found:
                found[role] = {"path": path, "base": base, "confirmed": False,
                               "green_up": bool(re.search(r"(^|_)(gl|normalgl|nrmgl)$", stem))}
    return found


# Roles that get a material slot in "Find textures (selected)", in both DCCs (3ds Max Physical material, Blender
# Principled BSDF). The other roles found (ORM, AO, Specular...) still reach the engine with the export, which packs
# them with the Texture Toolkit.
SLOT_ROLES = ("BaseColor", "Normal", "Roughness", "Glossiness", "Metallic", "Emissive", "Opacity", "Height")


def link_selected(items, folder, apply, log):
    """Find textures (selected), shared by both DCCs. items: [(object name, material name, material)] for the
    selected objects' materials; apply(material, found) links the found files to the material and returns the slot
    count. One recursive folder index for the whole run. Returns the number of slots linked."""
    if not folder or not os.path.isdir(folder):
        raise RuntimeError("Pick a texture folder that exists (Find & link textures).")
    index = index_folder(folder)
    linked = 0
    for object_name, material_name, material in items:
        found = find_textures(material_name, object_name, index)
        log(report_line(material_name, found))
        linked += apply(material, found)
    return linked


def report_line(material_name, found):
    if not found:
        return "%s: nothing found (warning)" % material_name
    return "%s: %s" % (material_name, ", ".join("%s=%s" % (role, os.path.basename(item["path"]))
                                               for role, item in sorted(found.items())))
