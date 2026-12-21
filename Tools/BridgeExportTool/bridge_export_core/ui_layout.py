# Copyright 2026 Mazabodo. Custom addition to CRYENGINE 5.7.1, shared with the CRYENGINE community.
# Anyone interested is welcome to use and improve it.

"""Window layout shared by the 3ds Max window and the Blender sidebar, so both tools look and read the same.

The 3ds Max window is the reference. LAYOUT lists, per tab, the groups in order and the controls of each group in
order; LABELS and TOOLTIPS hold the wording of every control that exists in both tools. The Blender sidebar draws the
same tabs, groups (collapsible boxes) and fields in this order; group titles without a box ("") are loose rows.
Python 3.7 compatible, standard library only.
"""

# Seconds without further edits before Live Link sends: a drag or a sculpt stroke becomes one update instead of one
# per change event.
LIVE_LINK_DELAY_SECONDS = 0.3

TABS = ("Props", "Characters", "Animations", "Settings")

LAYOUT = (
    ("header", (("Sandbox connection", ("connection_status", "connect")),)),
    ("Props", (("", ("send_to_scene", "distance", "existing", "live_link", "destination_label")),
               ("LODs", ("lods_enabled", "lods_preset", "lods_count", "lods_lod_ratio", "lod_rows", "lods_offline",
                         "add_lods", "lods_status")),
               ("", ("export_selected", "export_all")))),
    ("Characters", (("", ("character_destination_label",)),
                    ("Skeleton", ("skeleton", "skeleton_info")),
                    ("Options", ("character_name", "max_influences", "face_plus_y", "rename_profile", "reference_chr")),
                    ("Character Scene Fix", ("fix_rotate", "fix_axis_angle", "fix_add_root", "fix_move_root",
                                             "fix_bake", "fix_run")),
                    ("", ("export_chr", "export_skin", "export_character", "character_debug_package",
                          "character_report")))),
    ("Animations", (("", ("not_implemented",)),)),
    ("Settings", (("Engine and project", ("project_file", "engine_root", "destination_folder", "target_status")),
                  ("Find & link textures", ("texture_folder", "find_textures")),
                  ("Texture & material options", ("convert_textures", "move_sources", "always_replace_texture_paths",
                                                   "always_replace_material", "update_on_save",
                                                   "write_debug_package")),
                  ("Level organization", ("organize_layers", "batch_layer_override")),
                  ("Collision", ("collision_mode", "collision_quality", "collision_fields", "include_children")))),
)

LABELS = {
    "connect": "Connect",
    "send_to_scene": "Send to level",
    "distance": "Distance from camera (m)",
    "existing": "Already placed",
    "existing_replace": "Replace",
    "existing_place_new": "Place another",
    "live_link": "Bridge Export Tool Link (live)",
    "lods_enabled": "Generate LODs",
    "lods_preset": "Preset",
    "lods_count": "LOD count",
    "lods_lod_ratio": "Instance LodRatio",
    "add_lods": "Add LODs to sent model",
    "export_selected": "Export selected",
    "export_all": "Export all",
    "skeleton_refresh": "Refresh",
    "character_name": "Character name",
    "max_influences": "Max influences",
    "face_plus_y": "Face +Y (rotate 180° around Z)",
    "rename_profile": "Rename profile",
    "reference_chr": "Reference .chr",
    "export_chr": "Export .chr (skeleton)",
    "export_skin": "Export .skin (+ bone report)",
    "export_character": "Export character (.chr + .skin + .cdf)",
    "write_debug_package": "Write .bridgeexport package",
    "character_report": "Result",
    "project_file": "Project (.cryproject)",
    "project_auto": "Auto (the open Sandbox's project)",
    "project_add": "Add...",
    "project_remove": "Remove",
    "engine_root": "Engine root",
    "destination_folder": "Destination folder",
    "browse": "Browse...",
    "texture_folder": "Texture folder",
    "find_textures": "Find textures (selected)",
    "convert_textures": "Convert textures (Texture Toolkit)",
    "move_sources": "Move originals to _SourceTextures",
    "always_replace_texture_paths": "Always replace texture paths",
    "always_replace_material": "Always replace material settings",
    "update_on_save": "Update on scene save",
    "organize_layers": "Organize sent props into layers",
    "batch_layer_override": "Batch layer name",
    "collision_quality": "Quality",
    "include_children": "Include children",
}

TOOLTIPS = {
    "live_link": "While a Sandbox is open for the chosen project, objects sent in this session are sent again "
                 "automatically after you edit their mesh or materials (once you pause editing). The placed instance "
                 "is replaced, never duplicated.",
    "update_on_save": "Saving the scene sends again every object sent in this session (the placed instances are "
                      "replaced). The backup copy saved by Character Scene Fix does not count as a save.",
    "character_name": "Name of the .chr / .cdf and of their folder. Empty: the scene file name, else the skeleton "
                      "root name. Letters, digits and underscores only (anything else becomes _).",
    "max_influences": "Bone influences kept per vertex; the smallest are dropped and the rest renormalized",
    "rename_profile": "Renames bones to the engine's Bip01 names; the scene is not changed",
    "reference_chr": "Game path of an existing .chr; the bone report lists skin bones it lacks",
    "texture_folder": "Folder searched (with its subfolders) for the textures of the selected objects' materials",
    "find_textures": "Looks in the texture folder for the textures named after each material of the selected objects "
                     "(M_Name -> T_Name_BaseColor, _Normal, _Roughness...) and links them to the material's slots",
    "project_file": "The .cryproject that receives the exports. Auto: the project of the open Sandbox. The list holds "
                    "the projects you used and the projects the engine already knows; picking one restores its engine "
                    "root and destination folder.",
    "project_add": "Pick a .cryproject and add it to the list",
    "project_remove": "Remove the chosen project from the list (projects the engine knows come back from the engine)",
    "engine_root": "Engine folder whose Sandbox and Resource Compiler build the exports. Empty: the engine the project "
                   "requires (CRYENGINE Launcher registry).",
    "destination_folder": "Folder inside the project assets for the exported models, created if missing. Relative "
                          "(Objects/_temp) or an absolute folder inside the assets.",
    "organize_layers": "Bridge Export Tool > <source folder>_<date>_<time> > props",
    "batch_layer_override": "Optional; empty uses <source folder>_DD-MM-YYYY_HH-MM",
    "collision_quality": "Preset that fills the fields below; Custom keeps the values set by hand",
    "include_children": "Send mesh children with their top object; each child gets its own collision",
}


def group_title(title, qt=False):
    """Group titles as written above; Qt shows a single '&' only when doubled ('&' alone marks a shortcut)."""
    return title.replace("&", "&&") if qt else title
