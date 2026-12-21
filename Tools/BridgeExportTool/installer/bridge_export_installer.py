# Copyright 2026 Mazabodo. Custom addition to CRYENGINE 5.7.1, shared with the CRYENGINE community.
# Anyone interested is welcome to use and improve it.

"""Bridge Export Tool installer: one small window that lists the 3ds Max (2022+), Blender and CRYENGINE
installations found on this PC, with Install and Uninstall buttons.

Only checked entries are touched. Every install writes a manifest next to what it copied, and Uninstall
removes exactly the files listed there, so nothing else in the user's folders is changed.

Command line (used by the automated test, same code path as the buttons):
    bridge_export_installer.py --list
    bridge_export_installer.py --install <id> [<id> ...]
    bridge_export_installer.py --uninstall <id> [<id> ...]
Set BRIDGE_INSTALLER_TEST_ROOT to a folder to detect and install inside a fake PC layout only.
"""

import datetime
import json
import os
import shutil
import string
import sys

TOOL_NAME = "Bridge Export Tool"
MANIFEST_NAME = "BridgeExportTool.install.json"
MIN_BLENDER_VERSION = (4, 0)
MAX_STARTUP_NAME = "BridgeExportTool_startup.ms"
ENGINE_MANIFEST_NAME = "BridgeExportTool.dll.install.json"
# Files of the earlier "CryBridge" builds; removed on install so two copies of the plugin never load together.
LEGACY_ENGINE_FILES = ("CryBridge.dll", "CryBridge.pdb")
LEGACY_PYTHON_FOLDER = "crybridge_core"
MIN_MAX_YEAR = 2022

TEST_ROOT = os.environ.get("BRIDGE_INSTALLER_TEST_ROOT")


# ---------------------------------------------------------------------------------------------
# Payload: next to this script in the source tree, or unpacked by the packed .exe.

def payload_root():
    if getattr(sys, "frozen", False):
        return os.path.join(sys._MEIPASS, "payload")
    here = os.path.dirname(os.path.abspath(__file__))
    return os.path.join(here, "payload")


def source_root():
    """Folder holding bridge_export_core, blender/ and max/ (the Bridge Export Tool folder in the source tree)."""
    packed = os.path.join(payload_root(), "tool")
    if os.path.isdir(packed):
        return packed
    return os.path.normpath(os.path.join(os.path.dirname(os.path.abspath(__file__)), ".."))


def plugin_dll():
    path = os.path.join(payload_root(), "BridgeExportTool.dll")
    return path if os.path.isfile(path) else None


# ---------------------------------------------------------------------------------------------
# Detection

def _local_appdata():
    return os.path.join(TEST_ROOT, "LocalAppData") if TEST_ROOT else os.environ.get("LOCALAPPDATA", "")


def _appdata():
    return os.path.join(TEST_ROOT, "AppData") if TEST_ROOT else os.environ.get("APPDATA", "")


def _max_installs():
    """{year: install dir} from the registry (or from the fake Program Files in test mode)."""
    found = {}
    if TEST_ROOT:
        base = os.path.join(TEST_ROOT, "Program Files", "Autodesk")
        for name in os.listdir(base) if os.path.isdir(base) else []:
            if name.startswith("3ds Max ") and name[8:].isdigit():
                found[int(name[8:])] = os.path.join(base, name)
        return found
    try:
        import winreg
    except ImportError:
        return found
    for view in (winreg.KEY_WOW64_64KEY,):
        try:
            root = winreg.OpenKey(winreg.HKEY_LOCAL_MACHINE, r"SOFTWARE\Autodesk\3dsMax", 0, winreg.KEY_READ | view)
        except OSError:
            continue
        index = 0
        while True:
            try:
                name = winreg.EnumKey(root, index)
            except OSError:
                break
            index += 1
            try:
                major = int(float(name))
            except ValueError:
                continue
            try:
                key = winreg.OpenKey(root, name)
                install_dir = winreg.QueryValueEx(key, "Installdir")[0]
            except OSError:
                continue
            # Registry versions map to release years: 24.0 is 3ds Max 2022.
            found[major + 1998] = install_dir
    return found


def _version_name(name):
    """'4.2' -> (4, 2); anything else -> None."""
    parts = name.split(".")
    if len(parts) != 2 or not all(part.isdigit() for part in parts):
        return None
    return int(parts[0]), int(parts[1])


def _blender_versions():
    """Every Blender 4.0+ on the machine: versions that already have a user folder (any Blender that was run, portable
    or Steam included) plus installed builds under Program Files that were never started (their folder is created on install)."""
    versions = set()
    blender_root = os.path.join(_appdata(), "Blender Foundation", "Blender")
    if os.path.isdir(blender_root):
        versions.update(name for name in os.listdir(blender_root) if _version_name(name))
    program_files = [os.path.join(TEST_ROOT, "Program Files")] if TEST_ROOT else \
        [p for p in {os.environ.get("ProgramFiles", ""), os.environ.get("ProgramW6432", "")} if p]
    for base in program_files:
        foundation = os.path.join(base, "Blender Foundation")
        for install in os.listdir(foundation) if os.path.isdir(foundation) else []:
            folder = os.path.join(foundation, install)
            if not os.path.isfile(os.path.join(folder, "blender.exe")):
                continue
            # The install holds a folder named after its version (e.g. "4.2" next to blender.exe).
            versions.update(name for name in os.listdir(folder) if _version_name(name) and os.path.isdir(os.path.join(folder, name)))
    return sorted((v for v in versions if _version_name(v) >= MIN_BLENDER_VERSION), key=_version_name)


def detect():
    """List of targets: {id, kind, label, path, installed}."""
    targets = []
    for year, install_dir in sorted(_max_installs().items()):
        if year < MIN_MAX_YEAR or not os.path.isfile(os.path.join(install_dir, "3dsmax.exe")):
            continue
        user_dir = os.path.join(_local_appdata(), "Autodesk", "3dsMax", "%d - 64bit" % year)
        languages = [name for name in os.listdir(user_dir)] if os.path.isdir(user_dir) else []
        language = "ENU" if "ENU" in languages or not languages else sorted(languages)[0]
        scripts = os.path.join(user_dir, language, "scripts")
        targets.append({"id": "max%d" % year, "kind": "max", "label": "3ds Max %d" % year, "path": scripts,
                        "installed": os.path.isfile(os.path.join(scripts, "BridgeExportTool", MANIFEST_NAME))})
    blender_root = os.path.join(_appdata(), "Blender Foundation", "Blender")
    for name in _blender_versions():
        addons = os.path.join(blender_root, name, "scripts", "addons")
        targets.append({"id": "blender%s" % name, "kind": "blender", "label": "Blender %s" % name, "path": addons,
                        "installed": os.path.isfile(os.path.join(addons, "bridge_export_tool", MANIFEST_NAME))})
    for engine in _engines():
        plugins = os.path.join(engine, "bin", "win_x64", "EditorPlugins")
        ident = "engine_" + "".join(c if c.isalnum() else "_" for c in os.path.basename(engine)).lower()
        targets.append({"id": ident, "kind": "engine", "label": "CRYENGINE  %s" % engine, "path": plugins,
                        "installed": os.path.isfile(os.path.join(plugins, ENGINE_MANIFEST_NAME))})
    return targets


def _engines():
    """Engine folders (holding bin/win_x64/Sandbox.exe) at the top two levels of every drive."""
    roots = [os.path.join(TEST_ROOT, "Engines")] if TEST_ROOT else ["%s:\\" % d for d in string.ascii_uppercase if os.path.isdir("%s:\\" % d)]
    found = []
    for root in roots:
        candidates = []
        try:
            for first in os.listdir(root):
                path = os.path.join(root, first)
                if os.path.isdir(path):
                    candidates.append(path)
                    try:
                        candidates.extend(os.path.join(path, second) for second in os.listdir(path)
                                          if os.path.isdir(os.path.join(path, second)))
                    except OSError:
                        pass
        except OSError:
            continue
        found.extend(path for path in candidates if os.path.isfile(os.path.join(path, "bin", "win_x64", "Sandbox.exe"))
                     and _engine_version(path).startswith(ENGINE_VERSION))
    return sorted(set(found))


ENGINE_VERSION = "5.7.1"


def _engine_version(engine):
    """Product version of CrySystem.dll; the plugin binary only loads into the 5.7.1 editor it was built for."""
    if TEST_ROOT:
        marker = os.path.join(engine, "version.txt")
        return open(marker).read().strip() if os.path.isfile(marker) else ""
    import ctypes
    path = os.path.join(engine, "bin", "win_x64", "CrySystem.dll")
    size = ctypes.windll.version.GetFileVersionInfoSizeW(path, None)
    if not size:
        return ""
    data = ctypes.create_string_buffer(size)
    if not ctypes.windll.version.GetFileVersionInfoW(path, 0, size, data):
        return ""
    pointer, length = ctypes.c_void_p(), ctypes.c_uint()
    if not ctypes.windll.version.VerQueryValueW(data, "\\", ctypes.byref(pointer), ctypes.byref(length)):
        return ""
    words = (ctypes.c_uint32 * 13).from_address(pointer.value)
    ms, ls = words[2], words[3]  # dwFileVersionMS / LS (the fixed product version is a generic 5.0.0.0)
    return "%d.%d.%d.%d" % (ms >> 16, ms & 0xFFFF, ls >> 16, ls & 0xFFFF)


# ---------------------------------------------------------------------------------------------
# Install / uninstall

def _copy_tree(source, destination, written):
    for root, folders, files in os.walk(source):
        folders[:] = [name for name in folders if name != "__pycache__"]
        relative = os.path.relpath(root, source)
        target_dir = os.path.normpath(os.path.join(destination, relative))
        os.makedirs(target_dir, exist_ok=True)
        for name in files:
            if name.endswith(".pyc"):
                continue
            target = os.path.join(target_dir, name)
            shutil.copy2(os.path.join(root, name), target)
            written.append(target)


def _write_manifest(path, written):
    with open(path, "w", encoding="utf-8") as handle:
        json.dump({"tool": TOOL_NAME, "installed": datetime.datetime.now().isoformat(timespec="seconds"),
                   "files": written}, handle, indent=1)


def _max_startup_script(tool_folder):
    template = os.path.join(source_root(), "max", MAX_STARTUP_NAME)
    with open(template, "r", encoding="utf-8") as handle:
        text = handle.read()
    # The startup script adds <root>\max and <root> to sys.path; point it at the installed copy.
    marker = 'global BridgeExportTool_Root = @"'
    start = text.index(marker) + len(marker)
    end = text.index('"', start)
    return text[:start] + tool_folder + text[end:]


def install(target):
    kind, path = target["kind"], target["path"]
    written = []
    tool = source_root()
    if kind == "max":
        folder = os.path.join(path, "BridgeExportTool")
        if os.path.isdir(folder):
            _remove_listed(os.path.join(folder, MANIFEST_NAME))
        _copy_tree(os.path.join(tool, "max", "bridge_export_tool"), os.path.join(folder, "max", "bridge_export_tool"), written)
        _copy_tree(os.path.join(tool, "bridge_export_core"), os.path.join(folder, "bridge_export_core"), written)
        startup = os.path.join(path, "startup", MAX_STARTUP_NAME)
        os.makedirs(os.path.dirname(startup), exist_ok=True)
        with open(startup, "w", encoding="utf-8") as handle:
            handle.write(_max_startup_script(folder))
        written.append(startup)
        _write_manifest(os.path.join(folder, MANIFEST_NAME), written)
        return "Installed. Restart 3ds Max; open it from the Bridge Export Tool menu or the viewport quad menu."
    if kind == "blender":
        folder = os.path.join(path, "bridge_export_tool")
        if os.path.isdir(folder):
            _remove_listed(os.path.join(folder, MANIFEST_NAME))
        legacy = os.path.join(folder, LEGACY_PYTHON_FOLDER)
        if os.path.isdir(legacy):
            shutil.rmtree(legacy)
        _copy_tree(os.path.join(tool, "blender", "bridge_export_tool"), folder, written)
        # The add-on looks for bridge_export_core inside its own folder first.
        _copy_tree(os.path.join(tool, "bridge_export_core"), os.path.join(folder, "bridge_export_core"), written)
        _write_manifest(os.path.join(folder, MANIFEST_NAME), written)
        return "Installed. In Blender: Edit > Preferences > Add-ons, enable Bridge Export Tool."
    if kind == "engine":
        dll = plugin_dll()
        if not dll:
            raise RuntimeError("BridgeExportTool.dll is missing from the installer.")
        if _sandbox_running(path):
            raise RuntimeError("Close Sandbox first (the plugin file is in use).")
        os.makedirs(path, exist_ok=True)
        for legacy in LEGACY_ENGINE_FILES:
            if os.path.isfile(os.path.join(path, legacy)):
                os.remove(os.path.join(path, legacy))
        target_dll = os.path.join(path, "BridgeExportTool.dll")
        shutil.copy2(dll, target_dll)
        written.append(target_dll)
        _write_manifest(os.path.join(path, ENGINE_MANIFEST_NAME), written)
        return "Installed. The plugin loads the next time Sandbox starts."
    raise RuntimeError("Unknown target.")


def _remove_listed(manifest):
    if not os.path.isfile(manifest):
        return 0
    # utf-8-sig: a manifest re-saved by another editor may carry a byte order mark.
    with open(manifest, "r", encoding="utf-8-sig") as handle:
        files = json.load(handle).get("files", [])
    removed = 0
    folders = set()
    for path in files:
        if os.path.isfile(path):
            os.remove(path)
            removed += 1
        folders.add(os.path.dirname(path))
    os.remove(manifest)
    folders.add(os.path.dirname(manifest))
    # Remove only folders this install created and left empty, deepest first.
    for folder in sorted(folders, key=len, reverse=True):
        while folder and os.path.isdir(folder) and not os.listdir(folder) and os.path.basename(folder) not in ("startup", "scripts", "addons", "EditorPlugins"):
            os.rmdir(folder)
            folder = os.path.dirname(folder)
    return removed


def uninstall(target):
    kind, path = target["kind"], target["path"]
    if kind == "max":
        manifest = os.path.join(path, "BridgeExportTool", MANIFEST_NAME)
    elif kind == "blender":
        manifest = os.path.join(path, "bridge_export_tool", MANIFEST_NAME)
    else:
        if _sandbox_running(path):
            raise RuntimeError("Close Sandbox first (the plugin file is in use).")
        manifest = os.path.join(path, ENGINE_MANIFEST_NAME)
    if not os.path.isfile(manifest):
        return "Not installed by this installer; nothing changed."
    return "Uninstalled (%d files removed)." % _remove_listed(manifest)


def _sandbox_running(plugins_folder):
    """True when a Sandbox.exe from this engine is running (its plugin DLL would be locked)."""
    if TEST_ROOT or os.name != "nt":
        return False
    import ctypes
    from ctypes import wintypes
    exe = os.path.normcase(os.path.abspath(os.path.join(plugins_folder, "..", "Sandbox.exe")))
    psapi, kernel = ctypes.WinDLL("psapi"), ctypes.WinDLL("kernel32")
    pids = (wintypes.DWORD * 4096)()
    needed = wintypes.DWORD()
    if not psapi.EnumProcesses(pids, ctypes.sizeof(pids), ctypes.byref(needed)):
        return False
    for pid in pids[:needed.value // ctypes.sizeof(wintypes.DWORD)]:
        handle = kernel.OpenProcess(0x1000, False, pid)  # PROCESS_QUERY_LIMITED_INFORMATION
        if not handle:
            continue
        buffer = ctypes.create_unicode_buffer(1024)
        size = wintypes.DWORD(1024)
        if kernel.QueryFullProcessImageNameW(handle, 0, buffer, ctypes.byref(size)):
            if os.path.normcase(buffer.value) == exe:
                kernel.CloseHandle(handle)
                return True
        kernel.CloseHandle(handle)
    return False


def run(action, targets):
    """Applies install/uninstall to each target; returns (all_ok, log lines)."""
    lines, ok = [], True
    for target in targets:
        try:
            message = install(target) if action == "install" else uninstall(target)
        except Exception as error:
            ok = False
            message = "Failed: %s" % error
        lines.append("%s: %s" % (target["label"], message))
    return ok, lines


# ---------------------------------------------------------------------------------------------
# Window

def show_window():
    from PySide6 import QtCore, QtWidgets

    app = QtWidgets.QApplication.instance() or QtWidgets.QApplication(sys.argv)
    window = QtWidgets.QWidget()
    window.setWindowTitle(TOOL_NAME + " Setup")
    layout = QtWidgets.QVBoxLayout(window)
    listing = QtWidgets.QListWidget()
    status = QtWidgets.QLabel()
    status.setWordWrap(True)
    buttons = QtWidgets.QHBoxLayout()
    install_button = QtWidgets.QPushButton("Install")
    uninstall_button = QtWidgets.QPushButton("Uninstall")
    buttons.addStretch(1)
    buttons.addWidget(install_button)
    buttons.addWidget(uninstall_button)
    layout.addWidget(QtWidgets.QLabel("Install the Bridge Export Tool into:"))
    layout.addWidget(listing)
    layout.addLayout(buttons)
    layout.addWidget(status)
    window.resize(460, 300)

    state = {"targets": []}

    def refresh():
        listing.clear()
        state["targets"] = detect()
        for target in state["targets"]:
            text = target["label"] + ("   (installed)" if target["installed"] else "")
            item = QtWidgets.QListWidgetItem(text)
            item.setFlags(item.flags() | QtCore.Qt.ItemIsUserCheckable)
            # Sensible default: everything found that does not have the tool yet.
            item.setCheckState(QtCore.Qt.Unchecked if target["installed"] else QtCore.Qt.Checked)
            item.setToolTip(target["path"])
            listing.addItem(item)
        if not state["targets"]:
            status.setText("No 3ds Max 2022+, Blender 4.0+ or CRYENGINE found.")

    def apply(action):
        chosen = [t for i, t in enumerate(state["targets"]) if listing.item(i).checkState() == QtCore.Qt.Checked]
        if not chosen:
            status.setText("Nothing checked.")
            return
        ok, lines = run(action, chosen)
        refresh()
        status.setText(("Done. " if ok else "Some items failed. ") + " | ".join(lines))

    install_button.clicked.connect(lambda: apply("install"))
    uninstall_button.clicked.connect(lambda: apply("uninstall"))
    refresh()
    if not state["targets"]:
        pass
    else:
        status.setText("Check what to change, then press Install or Uninstall.")
    window.show()
    return app, window


def main(argv):
    if len(argv) > 1:
        action = argv[1].lstrip("-")
        targets = detect()
        if action == "list":
            print(json.dumps(targets, indent=1))
            return 0
        wanted = set(argv[2:])
        chosen = [t for t in targets if t["id"] in wanted]
        ok, lines = run(action, chosen)
        print("\n".join(lines))
        return 0 if ok and len(chosen) == len(wanted) else 1
    app, _window = show_window()
    return app.exec()


if __name__ == "__main__":
    sys.exit(main(sys.argv))
