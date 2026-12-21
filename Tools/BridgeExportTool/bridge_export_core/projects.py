# Copyright 2026 Mazabodo. Custom addition to CRYENGINE 5.7.1, shared with the CRYENGINE community.
# Anyone interested is welcome to use and improve it.

"""Project list of Settings > Engine and project, shared by the Blender and 3ds Max tools.

Two kinds of entries are merged into the Project dropdown:
- Remembered: projects the user picked or added in the tool, stored in the per-user settings file ("projects", most
  recent first) with the engine root and destination folder last used for each, so switching projects restores them.
- Engine-known: projects the chosen engine copy already knows, read (never written) from its GameLauncher picker
  (engine_recent_projects) and its Sandbox Project Manager list (launcher_registry_projects), keeping only the
  projects of that engine (see engine_identity).
  A user who already opened projects with the engine finds them listed without adding them by hand.
Python 3.7 compatible, standard library only; winreg is optional (non-Windows systems just skip that source).
"""

import json
import os

MAX_REMEMBERED = 15
AUTO_LABEL = "Auto (the open Sandbox's project)"
GAME_LAUNCHER_KEY = r"Software\CRYENGINE\GameLauncher57"
GAME_LAUNCHER_VALUE = "RecentProjects"


def normalize(path):
    """Comparable form of a path: absolute, one separator style, case folded (Windows paths)."""
    return os.path.normcase(os.path.normpath(os.path.abspath(path))) if path else ""


def _read_json(path):
    try:
        with open(path, "r", encoding="utf-8-sig") as handle:
            return json.load(handle)
    except (OSError, ValueError):
        return None


def _registry_folder():
    return os.path.join(os.environ.get("PROGRAMDATA", r"C:\ProgramData"), "Crytek", "CRYENGINE")


def project_name(path):
    """Name shown in the dropdown: the .cryproject's info/name, else its file name."""
    data = _read_json(path) if path else None
    name = data.get("info", {}).get("name") if isinstance(data, dict) and isinstance(data.get("info"), dict) else ""
    return name or os.path.splitext(os.path.basename(path or ""))[0]


def _required_engine_key(path):
    data = _read_json(path)
    if isinstance(data, dict) and isinstance(data.get("require"), dict):
        return data["require"].get("engine", "") or ""
    return ""


# ---------------------------------------------------------------------------------------------
# Engine-known projects. The sources are listed in SOURCES so tests can replace them with fakes.

def _engine_roots_by_key():
    roots = {}
    for key, entry in (_read_json(os.path.join(_registry_folder(), "cryengine.json")) or {}).items():
        uri = entry.get("uri", "") if isinstance(entry, dict) else ""
        if uri:
            roots[key] = os.path.dirname(uri)
    return roots


def _is_engine_root(root):
    return bool(root) and os.path.isfile(os.path.join(root, "bin", "win_x64", "Sandbox.exe"))


# Per-engine project lists. Every engine copy owns its project lists, so it never shows another copy's projects: its
# GameLauncher keeps RecentProjects under HKCU\\<GAME_LAUNCHER_KEY_PREFIX><identity>, and its Sandbox Project Manager
# keeps <PROGRAMDATA>\\Crytek\\CRYENGINE\\<SANDBOX_FOLDER_PREFIX><identity>\\projects.json (written on its first save).
# The identity is the engine's own rule (CrySystem/EngineProjectListId.h): 32-bit FNV-1a of the engine root folder,
# normalized to forward slashes, ASCII lower case and no trailing slash, as 8 lower-case hex digits. Computing it here
# from the chosen engine root keeps the tool engine-agnostic. While an engine has no list of its own yet, the shared
# lists are used, keeping only the projects whose engine resolves to the chosen engine root.
GAME_LAUNCHER_KEY_PREFIX = "Software\\CRYENGINE\\GameLauncher_"
SANDBOX_FOLDER_PREFIX = "Engine_"


def engine_identity(engine_root):
    """The engine copy's project-list identity (8 hex digits) from its root folder; "" when no root is known."""
    if not engine_root:
        return ""
    root = os.path.abspath(engine_root).encode("utf-8")
    # Same normalization as the engine: only ASCII letters are lowered, so non-ASCII folder names hash identically.
    root = bytes(b + 32 if 65 <= b <= 90 else b for b in root).replace(b"\\", b"/")
    while len(root) > 1 and root.endswith(b"/"):
        root = root[:-1]
    value = 2166136261
    for byte in bytearray(root):
        value = ((value ^ byte) * 16777619) & 0xFFFFFFFF
    return "%08x" % value


def _read_registry_list(subkey, value_name):
    """REG_MULTI_SZ (or REG_SZ) value under HKEY_CURRENT_USER as a list; None when absent, [] off Windows."""
    try:
        import winreg
    except ImportError:
        return []
    try:
        with winreg.OpenKey(winreg.HKEY_CURRENT_USER, subkey) as key:
            value, _kind = winreg.QueryValueEx(key, value_name)
    except OSError:
        return None
    if isinstance(value, str):
        value = [value]
    return [path for path in value or [] if path]


def engine_recent_projects(engine_root=""):
    """Projects the chosen engine copy's GameLauncher opened (most recent first), read-only. The engine's own list when
    it has an identity and the list exists; otherwise the shared GameLauncher57 list, keeping the projects whose engine resolves to
    engine_root (all of them when no engine root is known)."""
    identity = engine_identity(engine_root)
    own = _read_registry_list(GAME_LAUNCHER_KEY_PREFIX + identity, GAME_LAUNCHER_VALUE) if identity else None
    if own is not None:
        return [{"file": path, "engine_root": engine_root, "source": "Game Launcher"} for path in own]
    # Like the engine's launcher, which imports the shared list once while its own key has no value yet.
    shared = _read_registry_list(GAME_LAUNCHER_KEY, GAME_LAUNCHER_VALUE) or []
    found = []
    roots = _engine_roots_by_key()
    for path in shared:
        root = roots.get(_required_engine_key(path), "") if os.path.isfile(path) else ""
        if engine_root and normalize(root) != normalize(engine_root):
            continue
        found.append({"file": path, "engine_root": root, "source": "Game Launcher"})
    return found


def _project_list_entries(path):
    """[(cryproject, engineKey, lastOpened)] of a Sandbox / CRYENGINE Launcher projects.json
    ({"version": 1, "projects": [{"fullPathToCryProject", "engineKey", "lastOpened", ...}]})."""
    data = _read_json(path)
    entries = []
    for entry in data.get("projects", []) if isinstance(data, dict) else []:
        file = entry.get("fullPathToCryProject", "") if isinstance(entry, dict) else ""
        if file:
            entries.append((os.path.normpath(file), entry.get("engineKey", ""), entry.get("lastOpened", 0) or 0))
    return entries


def launcher_registry_projects(engine_root=""):
    """Sandbox Project Manager lists (newest first), read-only. The engine's own projects.json when it has an
    identity and the file exists; otherwise every projects.json under the CRYENGINE registry folder, keeping the projects whose engine
    resolves to engine_root."""
    folder = _registry_folder()
    identity = engine_identity(engine_root)
    own_list = os.path.join(folder, SANDBOX_FOLDER_PREFIX + identity, "projects.json") if identity else ""
    if own_list and os.path.isfile(own_list):
        found = [{"file": file, "engine_root": engine_root, "source": "Sandbox Project Manager", "opened": opened}
                 for file, _key, opened in _project_list_entries(own_list)]
    else:
        roots = _engine_roots_by_key()
        lists = [(os.path.join(folder, "projects.json"), "")]
        for parent in (folder, os.path.join(folder, "CustomProjectBrowser")):
            names = sorted(os.listdir(parent)) if os.path.isdir(parent) else []
            for name in names:
                # CustomProjectBrowser folders are named after the engine root with ":" and "\\" turned into "_".
                guess = name[0] + ":\\" + name[3:] if len(name) > 3 and name[1:3] == "__" else ""
                if os.path.isfile(os.path.join(parent, name, "projects.json")):
                    lists.append((os.path.join(parent, name, "projects.json"), guess))
        found = []
        for path, folder_root in lists:
            for file, key, opened in _project_list_entries(path):
                root = roots.get(key, "")
                if not _is_engine_root(root) and _is_engine_root(folder_root):
                    root = folder_root
                if engine_root and normalize(root) != normalize(engine_root):
                    continue
                found.append({"file": file, "engine_root": root, "source": "CRYENGINE Launcher", "opened": opened})
    found.sort(key=lambda item: item.get("opened", 0), reverse=True)
    return found


# Each source takes the engine root (empty: every engine) and returns [{"file", "engine_root", "source"}].
SOURCES = [engine_recent_projects, launcher_registry_projects]


def engine_known_projects(engine_root=""):
    """Projects of the chosen engine copy from every engine source, deduplicated, existing files only; engine root
    filled from the project's required engine when the source does not name one."""
    roots = None
    result, seen = [], set()
    for source in SOURCES:
        try:
            entries = source(engine_root)
        except Exception:  # a broken source must not hide the others
            entries = []
        for entry in entries:
            key = normalize(entry["file"])
            if not key or key in seen or not os.path.isfile(entry["file"]):
                continue
            seen.add(key)
            root = entry.get("engine_root", "")
            if not root:
                roots = _engine_roots_by_key() if roots is None else roots
                root = roots.get(_required_engine_key(entry["file"]), "")
            result.append({"file": os.path.normpath(entry["file"]), "engine_root": root,
                           "source": entry.get("source", "")})
    return result


# ---------------------------------------------------------------------------------------------
# Remembered projects, stored in settings["projects"]: [{"cryproject", "engine_root", "destination"}].

def remembered(settings):
    return [entry for entry in settings.get("projects") or [] if isinstance(entry, dict) and entry.get("cryproject")]


def find(settings, path):
    key = normalize(path)
    for entry in remembered(settings):
        if normalize(entry["cryproject"]) == key:
            return entry
    return None


def remember(settings, path, engine_root=None, destination=None, to_front=True):
    """Adds or updates the entry of a .cryproject (dedup by normalized path). Returns the entry."""
    entries = remembered(settings)
    entry = find(settings, path)
    if entry is None:
        entry = {"cryproject": os.path.normpath(path), "engine_root": "", "destination": ""}
        entries.insert(0, entry)
    elif to_front:
        entries.remove(entry)
        entries.insert(0, entry)
    if engine_root is not None:
        entry["engine_root"] = engine_root
    if destination is not None:
        entry["destination"] = destination
    settings["projects"] = entries[:MAX_REMEMBERED]
    return entry


def sync_current(settings):
    """Keeps the selected project's entry in step with the Engine root and Destination fields. Called on every
    settings save; a path still being typed (not an existing .cryproject) is not remembered."""
    path = (settings.get("project_file") or "").strip()
    if not path or not path.lower().endswith(".cryproject") or not os.path.isfile(path):
        return
    remember(settings, path, settings.get("engine_root", ""), settings.get("destination_folder", ""),
             to_front=find(settings, path) is None)


def select(settings, path, default_destination="Objects/_temp"):
    """Makes path the export project: it moves to the top of the list and the Engine root and Destination folder
    become the ones remembered for it (an engine-known project brings its engine; a new one keeps the default
    destination). An empty path is Auto: only the project field is cleared. Returns settings."""
    path = (path or "").strip()
    settings["project_file"] = os.path.normpath(path) if path else ""
    entry = find(settings, path) if path else None
    # A path still being typed (not an existing .cryproject) is neither remembered nor allowed to change the fields.
    if not path or (entry is None and not (path.lower().endswith(".cryproject") and os.path.isfile(path))):
        return settings
    if entry is None:
        known = next((item for item in engine_known_projects(settings.get("engine_root", ""))
                      if normalize(item["file"]) == normalize(path)), None)
        entry = remember(settings, path, (known or {}).get("engine_root", ""), default_destination)
    else:
        remember(settings, path)
    settings["engine_root"] = entry.get("engine_root", "")
    settings["destination_folder"] = entry.get("destination") or default_destination
    return settings


def remove(settings, path):
    """Drops a remembered project; when it was the selected one the field goes back to Auto. Engine-known projects
    come back from their source (the tool never edits the engine's lists)."""
    key = normalize(path)
    settings["projects"] = [entry for entry in remembered(settings) if normalize(entry["cryproject"]) != key]
    if normalize(settings.get("project_file", "")) == key:
        settings["project_file"] = ""
    return settings


def choices(settings):
    """Dropdown rows after the Auto row: [{"file", "label", "tooltip", "exists", "remembered", "engine_root"}].
    Remembered projects first (missing files kept, flagged, so they can be removed), then engine-known ones."""
    rows, seen = [], set()
    for entry in remembered(settings):
        key = normalize(entry["cryproject"])
        if key in seen:
            continue
        seen.add(key)
        exists = os.path.isfile(entry["cryproject"])
        rows.append({"file": entry["cryproject"], "exists": exists, "remembered": True,
                     "engine_root": entry.get("engine_root", ""),
                     "label": project_name(entry["cryproject"]) + ("" if exists else " (missing)"),
                     "tooltip": entry["cryproject"] if exists else "File not found: %s" % entry["cryproject"]})
    for item in engine_known_projects(settings.get("engine_root", "")):
        key = normalize(item["file"])
        if key in seen:
            continue
        seen.add(key)
        rows.append({"file": item["file"], "exists": True, "remembered": False, "engine_root": item["engine_root"],
                     "label": project_name(item["file"]),
                     "tooltip": "%s\nKnown to the engine (%s)" % (item["file"], item["source"])})
    # Several projects share a name (every sample is "GameSDK"): those labels also show their folder.
    names = [row["label"] for row in rows]
    for row in rows:
        if names.count(row["label"]) > 1:
            row["label"] += "  -  " + os.path.dirname(row["file"])
    return rows
