# Copyright 2026 Mazabodo. Custom addition to CRYENGINE 5.7.1, shared with the CRYENGINE community.
# Anyone interested is welcome to use and improve it.

"""Completes the materials of a character before the Resource Compiler writes its .mtl files (Blender and 3ds Max).

Why this exists:
- A Character Creator FBX links only the colour, normal and opacity maps. The roughness, metallic, occlusion,
  subsurface and transmission maps are listed in the <fbx name>.json written beside it (textures/<fbx name>/...).
  They are added here so the Texture Toolkit builds the full engine set from them: albedo with opacity in alpha, ddna
  with gloss from roughness, specular from metallic, sss and trans.
- Each part gets a shader the engine has for it (the compiler accepts HumanSkin, Hair, Eye, else Illum): skin, hair
  strands (lashes, brows, beard) with alpha test, the visible eye surface with its iris mask, eye overlays blended.
- The Texture Toolkit pairs a sub-material with the maps whose file names start with its name. A map named otherwise
  (the iris mask of the eye) is staged under "<material>_<map>" so it is paired with the right part.

Props never pass through here. Python 3.7 compatible, standard library only.
"""

import json
import os
import re
import shutil
import tempfile

# Character Creator json texture keys -> roles; keys not listed (Specular level, Displacement) are left out on
# purpose: they would turn on engine features the character does not need.
_CC_TEXTURE_ROLES = {"Base Color": "BaseColor", "Normal": "Normal", "Metallic": "Metallic", "Roughness": "Roughness",
                     "AO": "AmbientOcclusion", "Opacity": "Opacity", "Glow": "Emissive"}
_CC_CUSTOM_ROLES = {"SSS Map": "SSS", "Transmission Map": "Translucency", "Inner Iris Mask": "IrisMask"}
# Suffix the staged copy gets, chosen so the Texture Toolkit name tables classify it.
_STAGED_SUFFIX = {"BaseColor": "Diffuse", "Normal": "Normal", "Metallic": "Metallic", "Roughness": "Roughness",
                  "AmbientOcclusion": "AO", "Opacity": "Opacity", "Emissive": "Emissive", "SSS": "SSSMap",
                  "Translucency": "TransMap", "IrisMask": "Opacity"}

_HAIR_WORDS = ("hair", "brow", "eyebrow", "lash", "eyelash", "eyelashes", "beard", "mustache", "moustache", "scalp",
               "fur", "stubble")
_SKIN_WORDS = ("skin", "nails")


def _words(name):
    """Lower-case words of a material name: "Ga_Skin_Body" -> ["ga", "skin", "body"], "EyeLash" -> ["eye", "lash"]."""
    spaced = re.sub(r"([a-z0-9])([A-Z])", r"\1 \2", name or "")
    return [word for word in re.split(r"[^a-z0-9]+", spaced.lower()) if word]


def base_name(name):
    """Material name without the ".001" Blender adds to duplicates."""
    return re.sub(r"\.\d{3,}$", "", name or "")


def choose_shader(name, character_creator_shader=""):
    """(shader, opacity_mode or None to keep the reader's) for one part."""
    words = _words(base_name(name))
    joined = "".join(words)
    cc = (character_creator_shader or "").lower()
    if cc == "rleye" or "cornea" in words:
        # The visible eye surface: the eye shader reads the iris mask from the albedo alpha, so no alpha test.
        return "Eye", "opaque"
    if cc in ("rleyeocclusion", "rleyetearline") or "tearline" in joined or "eyeocclusion" in joined:
        return "Illum", "blend"
    if cc == "rlhair" or any(word in _HAIR_WORDS for word in words):
        return "Hair", "alpha_test"
    if cc in ("rlskin", "rlhead") or any(word in _SKIN_WORDS for word in words):
        return "HumanSkin", "opaque"
    return "Illum", None


def _material_entries(data):
    """{material name: material dict} from a Character Creator json, first occurrence wins."""
    found = {}

    def walk(node):
        if isinstance(node, dict):
            for key, value in node.items():
                if key == "Materials" and isinstance(value, dict):
                    for name, material in value.items():
                        if isinstance(material, dict) and name not in found:
                            found[name] = material
                walk(value)

    walk(data)
    return found


class _CharacterCreatorIndex(object):
    """Character Creator description found beside the FBX the textures came from (<name>.fbm -> <name>.json)."""

    def __init__(self):
        self._cache = {}

    def for_texture_folder(self, folder):
        if not folder.lower().endswith(".fbm"):
            return None
        json_path = folder[:-4] + ".json"
        key = os.path.normcase(json_path)
        if key not in self._cache:
            entry = None
            if os.path.isfile(json_path):
                try:
                    with open(json_path, "r", encoding="utf-8-sig") as handle:
                        entry = {"json": json_path, "fbm": folder, "materials": _material_entries(json.load(handle))}
                except (OSError, ValueError):
                    entry = None
            self._cache[key] = entry
        return self._cache[key]


def _resolve(path, entry):
    """A json texture path: relative to the json folder ("./textures/...") or a bare name inside the .fbm folder."""
    if not path:
        return None
    candidates = [path] if os.path.isabs(path) else [os.path.join(os.path.dirname(entry["json"]), path),
                                                     os.path.join(entry["fbm"], path)]
    for candidate in candidates:
        candidate = os.path.normpath(candidate)
        if os.path.isfile(candidate):
            return candidate
    return None


def _stage(path, material_name, role, folder):
    """Copy named "<material>_<map>.<ext>" so the Texture Toolkit pairs it with this part. Same-size copies are reused."""
    target = os.path.join(folder, "%s_%s%s" % (material_name, _STAGED_SUFFIX[role], os.path.splitext(path)[1].lower()))
    os.makedirs(folder, exist_ok=True)
    if not os.path.isfile(target) or os.path.getsize(target) != os.path.getsize(path):
        shutil.copyfile(path, target)
    return target


def staging_folder():
    return os.path.join(tempfile.gettempdir(), "BridgeExportTool", "character_textures")


def complete(objects, log=None):
    """Adds the missing maps and the shader of every part, in place. Returns one report line per changed material."""
    index = _CharacterCreatorIndex()
    stage_root = staging_folder()
    report = []
    for prop in objects:
        bases = [base_name(material.get("name", "")) for material in prop.materials]
        for material in prop.materials:
            name = base_name(material.get("name", ""))
            # "Ga_Skin_Body.001" would become a sub-material the maps named "Ga_Skin_Body_*" never pair with; the
            # suffix is dropped unless another slot of the same mesh has that name.
            if name and name != material.get("name") and bases.count(name) == 1:
                material["name"] = name
            textures = material.setdefault("textures", [])
            entry = None
            for texture in textures:
                # "source" is where a packed image came from (Blender writes packed images to an unpack folder).
                entry = index.for_texture_folder(os.path.dirname(texture.get("source") or texture.get("path", "")))
                if entry and name in entry["materials"]:
                    break
                entry = None
            cc_material = entry["materials"][name] if entry else {}
            cc_shader = (cc_material.get("Custom Shader") or {}).get("Shader Name", "") if cc_material else ""
            shader, opacity_mode = choose_shader(name, cc_shader)

            added = []
            if cc_material:
                wanted = [(role, (item or {}).get("Texture Path", ""))
                          for key, role in _CC_TEXTURE_ROLES.items()
                          for item in [(cc_material.get("Textures") or {}).get(key)] if item]
                custom = (cc_material.get("Custom Shader") or {}).get("Image") or {}
                wanted += [(role, (custom.get(key) or {}).get("Texture Path", "")) for key, role in _CC_CUSTOM_ROLES.items()
                           if key in custom]
                iris = [path for role, path in wanted if role == "IrisMask" and _resolve(path, entry)]
                if shader == "Eye" and iris:
                    # The opacity map linked in the DCC is plain white for the eye surface; the iris mask replaces it.
                    textures[:] = [t for t in textures if t.get("role") != "Opacity"]
                # Compared by file name: the files land side by side in one folder, and a packed image unpacked by the
                # DCC is the same map as the one the description names.
                known = set(os.path.basename(t.get("path", "")).lower() for t in textures)
                for role, json_path in wanted:
                    path = _resolve(json_path, entry)
                    if not path:
                        continue
                    if role == "IrisMask" and shader != "Eye":
                        continue
                    if role == "Opacity" and shader == "Eye" and iris:
                        continue  # the eye surface carries the iris mask in its alpha instead
                    stem = os.path.splitext(os.path.basename(path))[0]
                    if role == "IrisMask" or not stem.lower().startswith(name.lower() + "_"):
                        path = _stage(path, name, role, stage_root)
                    if os.path.basename(path).lower() in known:
                        continue
                    known.add(os.path.basename(path).lower())
                    textures.append({"path": path, "role": "Opacity" if role == "IrisMask" else role, "confirmed": True})
                    added.append(os.path.basename(path))

            material["shader"] = shader
            if any(t.get("role") == "BaseColor" for t in textures):
                # The colour map carries the colour: the reader's 0.8 default tint would darken it by a fifth.
                material["base_color"] = [1.0, 1.0, 1.0, 1.0]
            if opacity_mode:
                material["opacity_mode"] = opacity_mode
                material["two_sided"] = opacity_mode == "alpha_test" or (opacity_mode != "opaque" and material.get("two_sided", False))
            line = "%s: %s%s, %d map(s)%s" % (
                name, shader, " (%s)" % material.get("opacity_mode") if material.get("opacity_mode") != "opaque" else "",
                len(textures), "; added " + ", ".join(added) if added else "")
            report.append(line)
    if log:
        for line in report:
            log("Material " + line)
    return report
