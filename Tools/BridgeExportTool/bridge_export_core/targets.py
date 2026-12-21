# Copyright 2026 Mazabodo. Custom addition to CRYENGINE 5.7.1, shared with the CRYENGINE community.
# Anyone interested is welcome to use and improve it.

"""Which engine, project and folder an export goes to, shared by the Blender and 3ds Max tools.

Each field is Auto (detected) or set by hand in Settings:
- Project (.cryproject): the project of the open Sandbox, else the CRYENGINE Launcher's startup project.
- Engine root: the engine the project requires ("require.engine" looked up in the Launcher's engine registry), else
  the engine of the open Sandbox.
- Destination folder: a folder inside the project's assets (default Objects/_temp).
With a Sandbox open on that engine and project the export goes through its pipe; without one it is compiled by that
engine's Resource Compiler straight into the project folder.
"""

import json
import os

from . import organize
from . import projects
from .protocol import BridgeClient, BridgeError, discover_servers

DEFAULT_DESTINATION = "Objects/_temp"


def _registry_folder():
    return os.path.join(os.environ.get("PROGRAMDATA", r"C:\ProgramData"), "Crytek", "CRYENGINE")


def _read_json(path):
    try:
        with open(path, "r", encoding="utf-8-sig") as handle:
            return json.load(handle)
    except (OSError, ValueError):
        return None


def normalize(path):
    """Comparable form of a path: absolute, one separator style, case folded (Windows paths)."""
    return os.path.normcase(os.path.normpath(os.path.abspath(path))) if path else ""


def installed_engines():
    """Engines registered with the CRYENGINE Launcher: [{key, name, version, root}], plus engines of open Sandboxes."""
    engines = []
    for key, entry in sorted((_read_json(os.path.join(_registry_folder(), "cryengine.json")) or {}).items()):
        uri = entry.get("uri", "") if isinstance(entry, dict) else ""
        if not uri:
            continue
        info = entry.get("info", {})
        engines.append({"key": key, "name": info.get("name", key), "version": info.get("version", ""),
                        "root": os.path.dirname(uri)})
    known = {normalize(engine["root"]) for engine in engines}
    for server in discover_servers():
        root = server.get("engine", "")
        if root and normalize(root) not in known and os.path.isdir(root):
            known.add(normalize(root))
            engines.append({"key": "", "name": os.path.basename(os.path.normpath(root)), "version": "", "root": root})
    return engines


def known_projects():
    """Projects known to the CRYENGINE Launcher: [{name, file, engine_key, startup}], newest first."""
    data = _read_json(os.path.join(_registry_folder(), "projects.json")) or {}
    projects = []
    for entry in data.get("projects", []):
        path = entry.get("fullPathToCryProject", "")
        if path and os.path.isfile(path):
            projects.append({"name": entry.get("name") or os.path.splitext(os.path.basename(path))[0],
                             "file": os.path.normpath(path), "engine_key": entry.get("engineKey", ""),
                             "startup": bool(entry.get("startupProject")), "opened": entry.get("lastOpened", 0)})
    projects.sort(key=lambda item: item["opened"], reverse=True)
    return projects


def read_project(path):
    """Name, required engine key and absolute assets folder of a .cryproject, or None when it cannot be read."""
    data = _read_json(path) if path else None
    if not isinstance(data, dict):
        return None
    folder = os.path.dirname(os.path.abspath(path))
    assets = (data.get("content", {}).get("assets") or [""])[0]
    return {"file": os.path.normpath(os.path.abspath(path)),
            "name": data.get("info", {}).get("name") or os.path.splitext(os.path.basename(path))[0],
            "engine_key": data.get("require", {}).get("engine", ""),
            "assets": os.path.normpath(os.path.join(folder, assets))}


def engine_root_for_key(key):
    for engine in installed_engines():
        if key and engine["key"] == key:
            return engine["root"]
    return ""


def live_servers():
    """Open Sandboxes whose pipe answers, newest first; each carries its project, engine, assets and level."""
    servers = []
    for info in discover_servers():
        try:
            with BridgeClient(info["pipe"], timeout_seconds=5.0) as client:
                status = client.request({"cmd": "hello"})
        except (OSError, BridgeError, KeyError, ValueError):
            continue
        if status.get("ok"):
            info.update(status)
            servers.append(info)
    return servers


def destination_relative(destination, assets):
    """Destination as a folder inside the assets ('Objects/_temp'). An absolute path must lie inside the assets."""
    destination = (destination or "").strip() or DEFAULT_DESTINATION
    if os.path.isabs(destination):
        if not assets:
            return None
        try:
            relative = os.path.relpath(os.path.normpath(destination), assets)
        except ValueError:  # another drive
            return None
        if relative.startswith("..") or os.path.isabs(relative):
            return None
        destination = relative
    destination = destination.replace("\\", "/").strip("/")
    if not destination or destination == "." or ".." in destination.split("/"):
        return None
    return destination


def resolve(settings=None, servers=None):
    """Where an export goes now. Returns a dict:
    project, project_source, engine_root, engine_source, assets, destination, destination_path, rc, server, problems.
    'server' is the open Sandbox for that engine and project, or None (the export then goes through the RC)."""
    settings = settings or organize.load_settings()
    servers = live_servers() if servers is None else servers
    problems = []

    project_file = settings.get("project_file", "").strip()
    project_source = "set in Settings"
    if not project_file and servers and servers[0].get("project"):
        project_file, project_source = servers[0]["project"], "open Sandbox"
    # No guess from the launcher's project list: the tool belongs to the engine, not to one project, so with no
    # Sandbox open the user picks the .cryproject the files go to.
    project = read_project(project_file)
    if project_file and project is None:
        problems.append("Cannot read the project file: %s" % project_file)
    if not project_file:
        problems.append("No Sandbox open and no project chosen: pick a .cryproject in Settings > Engine and project, "
                        "or open the project in Sandbox.")
        project_source = "none"

    # The project picked in the Project list carries the engine root and destination remembered for it; the plain
    # fields win when set, so a hand edit applies at once.
    entry = projects.find(settings, project_file) if project_file else None
    engine_root = settings.get("engine_root", "").strip() or (entry or {}).get("engine_root", "")
    engine_source = "set in Settings"
    if not engine_root and project:
        engine_root = engine_root_for_key(project["engine_key"])
        engine_source = "required by the project (%s)" % project["engine_key"]
    if not engine_root and servers and servers[0].get("engine"):
        engine_root, engine_source = servers[0]["engine"], "open Sandbox"
    if not engine_root:
        problems.append("No engine: set the engine root in Settings > Engine and project.")
        engine_source = "none"
    elif not os.path.isfile(os.path.join(engine_root, "bin", "win_x64", "Sandbox.exe")):
        problems.append("Not an engine folder (no bin\\win_x64\\Sandbox.exe): %s" % engine_root)

    # The Sandbox must run this project; when it reports its engine, that engine must match too.
    server = None
    for candidate in servers:
        if project and normalize(candidate.get("project", "")) != normalize(project["file"]):
            continue
        if engine_root and candidate.get("engine") and normalize(candidate["engine"]) != normalize(engine_root):
            continue
        server = candidate
        break

    assets = project["assets"] if project else (server or {}).get("assets", "")
    destination = destination_relative(settings.get("destination_folder", "").strip()
                                       or (entry or {}).get("destination", "") or DEFAULT_DESTINATION, assets)
    if destination is None:
        problems.append("The destination folder must be inside the project assets (%s)." % (assets or "unknown"))
    return {"project": project["file"] if project else project_file, "project_name": project["name"] if project else "",
            "project_source": project_source, "engine_root": engine_root, "engine_source": engine_source,
            "assets": assets, "destination": destination or "",
            "destination_path": os.path.normpath(os.path.join(assets, destination)) if assets and destination else "",
            "rc": os.path.join(engine_root, "Tools", "rc", "rc.exe") if engine_root else "",
            "server": server, "problems": problems}


def describe(target):
    """One status line for the Connect button and the Settings group."""
    if target["server"]:
        return "Connected to the open Sandbox (PID %s)." % target["server"].get("pid")
    if target["problems"]:
        return target["problems"][0]
    return ("No Sandbox open: exports are compiled by the engine's Resource Compiler into the chosen project's "
            "destination folder (Settings) and are there when the project opens. Open it in Sandbox to place them live.")
