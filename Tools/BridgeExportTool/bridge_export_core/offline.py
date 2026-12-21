# Copyright 2026 Mazabodo. Custom addition to CRYENGINE 5.7.1, shared with the CRYENGINE community.
# Anyone interested is welcome to use and improve it.

"""Export with no Sandbox open: the engine's Resource Compiler writes the .cgf and .mtl into the project folder.

The request is the same one the pipe carries, written to a temporary .bridgeexport package; the engine's rc.exe
(BridgeExportCompiler) builds the files with the same code the Sandbox plugin uses and writes <package>.result.json.
Textures are copied by the compiler and converted by the Sandbox plugin the next time that project opens (a job file
under %LOCALAPPDATA%\\BridgeExportTool\\pending). The temporary package, reply and logs are deleted afterwards."""

import hashlib
import json
import os
import subprocess
import tempfile
import time
import uuid

from .protocol import write_debug_package

RC_TIMEOUT_SECONDS = 600


def _pending_folder():
    return os.path.join(os.environ.get("LOCALAPPDATA", tempfile.gettempdir()), "BridgeExportTool", "pending")


def _queue_texture_jobs(results, assets):
    """One job per asset that copied textures; the Sandbox plugin runs and deletes them when it opens the project."""
    folder = _pending_folder()
    queued = 0
    for result in results:
        # A character skin whose .mtl was just (re)written needs its link again even when every texture was already
        # copied or converted by an earlier send (nothing new to copy, but the fresh .mtl names no texture yet).
        relink = result.get("kind") == "skin" and result.get("mtl", "") in (result.get("files") or []) \
            and _has_converted(result.get("folder", ""))
        if not result.get("ok") or not result.get("textures_copied") and not _has_sources(result.get("folder", "")) \
                and not relink:
            continue
        os.makedirs(folder, exist_ok=True)
        job = {"assets": assets, "folder": result["folder"], "mtl": result.get("mtl_game_path", ""),
               "asset": result.get("name", "")}
        # One job per material file: sending the same model again replaces its job instead of adding another. The
        # material is part of the key because the skins of one character share a folder; keyed by folder alone, each
        # skin's job overwrote the previous one and only the last skin got its textures linked.
        identity = os.path.normcase(os.path.normpath(result["folder"])) + "|" + result.get("mtl_game_path", "").lower()
        key = hashlib.sha1(identity.encode("utf-8")).hexdigest()[:12]
        name = "%s_%s.json" % (result.get("name", "asset"), key)
        with open(os.path.join(folder, name), "w", encoding="utf-8") as handle:
            json.dump(job, handle)
        queued += 1
    return queued


def _queue_lod_jobs(results, options, assets=None):
    """One *.lodjob.json per asset when LODs are on: the Resource Compiler has no 3D engine, so the Sandbox plugin
    builds the LOD files when it next opens this project (after the texture jobs, whose output the bakes read).
    The job carries the .cgf modification time; a job older than its model (sent again since) is skipped there."""
    lods = (options or {}).get("lods") or {}
    if not lods.get("enabled"):
        return 0
    assets = assets or (options or {}).get("assets_root", "")
    folder = _pending_folder()
    queued = 0
    for result in results:
        cgf = result.get("cgf", "")
        if not result.get("ok") or not cgf or not os.path.isfile(cgf):
            continue
        os.makedirs(folder, exist_ok=True)
        job = {"type": "lods", "assets": assets, "cgf": os.path.abspath(cgf), "cgfMtime": int(os.path.getmtime(cgf)),
               "lods": lods}
        # One job per model: sending it again replaces the job instead of adding another. The distinct extension
        # keeps the texture runner, which reads *.json, from ever picking it up as a texture job.
        key = hashlib.sha1(os.path.normcase(os.path.abspath(cgf)).encode("utf-8")).hexdigest()[:12]
        name = "lod_%s_%s.lodjob.json" % (result.get("name", "asset"), key)
        with open(os.path.join(folder, name), "w", encoding="utf-8") as handle:
            json.dump(job, handle)
        result["lods"] = {"state": "pending"}
        queued += 1
    return queued


def _has_sources(folder):
    """Copied textures from an earlier export that were never converted (no Sandbox opened in between)."""
    if not folder or not os.path.isdir(folder):
        return False
    return any(name.lower().endswith((".png", ".tga", ".jpg", ".jpeg", ".tif", ".tiff", ".exr", ".hdr", ".bmp"))
               for name in os.listdir(folder))


def _has_converted(folder):
    """Engine textures the Texture Toolkit already wrote in this folder (its sources moved to _SourceTextures)."""
    if not folder or not os.path.isdir(folder):
        return False
    return os.path.isdir(os.path.join(folder, "_SourceTextures")) or any(
        name.lower().endswith((".tif", ".dds")) for name in os.listdir(folder))


def compile_props(props, options, timings, target, log, cmd="send_props", extra=None):
    rc = target["rc"]
    assets = target["assets"]
    if not rc or not os.path.isfile(rc):
        raise RuntimeError("The engine has no Resource Compiler at %s." % rc)
    os.makedirs(target["destination_path"], exist_ok=True)

    work = os.path.join(tempfile.gettempdir(), "BridgeExportTool")
    os.makedirs(work, exist_ok=True)
    stem = "export_%d_%s" % (os.getpid(), uuid.uuid4().hex[:8])
    package = os.path.join(work, stem + ".bridgeexport")
    result_path = package + ".result.json"
    log_prefix = os.path.join(work, stem + "_")
    options = dict(options, assets_root=assets)
    started = time.perf_counter()
    write_debug_package(package, props, options, timings, cmd=cmd, extra=extra)
    package_ms = (time.perf_counter() - started) * 1000.0

    command = [rc, package, "/nomsgbox", "/refresh", "/threads=1", "/logprefix=" + log_prefix]
    rc_started = time.perf_counter()
    process = subprocess.Popen(command, cwd=os.path.dirname(rc), stdout=subprocess.PIPE, stderr=subprocess.STDOUT,
                               creationflags=getattr(subprocess, "CREATE_NO_WINDOW", 0))
    try:
        output, _ = process.communicate(timeout=RC_TIMEOUT_SECONDS)
    except subprocess.TimeoutExpired:
        # Closed by its own process id: never by name, another export or the user's tools may be running RC.
        process.kill()
        output, _ = process.communicate()
        raise RuntimeError("The Resource Compiler did not finish in %d s." % RC_TIMEOUT_SECONDS)
    rc_ms = (time.perf_counter() - rc_started) * 1000.0
    text = output.decode("utf-8", "replace") if output else ""

    try:
        if not os.path.isfile(result_path):
            if "bridgeexport" in text and ("no converter" in text.lower() or "unknown" in text.lower()):
                raise RuntimeError("This engine's Resource Compiler cannot read Bridge Export Tool packages yet "
                                   "(rebuild RC from the engine with the Bridge Export Tool converter).")
            tail = "\n".join(line for line in text.splitlines()[-8:] if line.strip())
            raise RuntimeError("The Resource Compiler wrote no result (exit code %s).\n%s" % (process.returncode, tail))
        with open(result_path, "r", encoding="utf-8") as handle:
            reply = json.load(handle)
    finally:
        for path in (package, result_path):
            try:
                os.remove(path)
            except OSError:
                pass
        for name in os.listdir(work):
            if name.startswith(stem + "_") and name.endswith(".log"):
                try:
                    os.remove(os.path.join(work, name))
                except OSError:
                    pass

    # Same rule as the live path: no texture job when the user turned conversion off.
    queued = _queue_texture_jobs(reply.get("results", []), assets) if options.get("convert_textures", True) else 0
    lods_queued = _queue_lod_jobs(reply.get("results", []), options, assets) if cmd == "send_props" else 0
    reply_timings = reply.setdefault("timings", {})
    reply_timings["package_write_ms"] = package_ms
    reply_timings["resource_compiler_ms"] = rc_ms
    if timings:
        reply_timings["client"] = timings
    if queued:
        reply["textures_pending"] = queued
    if lods_queued:
        reply["lods_pending"] = lods_queued
    if cmd != "send_props":
        log("Resource Compiler wrote %s in %.0f ms." % (", ".join(
            os.path.basename(path) for result in reply.get("results", []) for path in result.get("files", [])) or "nothing",
            rc_ms))
        return reply
    log("Resource Compiler wrote %d model(s) to %s in %.0f ms%s." % (
        sum(1 for result in reply.get("results", []) if result.get("ok")), target["destination_path"], rc_ms,
        "; textures convert when Sandbox opens this project" if queued else ""))
    if lods_queued:
        log("LODs queued; they will be generated the next time Sandbox opens this project.")
    return reply


def compile_character(objects, skeleton, options, timings, target, log):
    """Writes .chr / .skin / .cdf through the Resource Compiler (BridgeExportCompiler, cmd send_character).
    Reply: {"ok", "results": [{"kind": "chr"|"skin"|"cdf", "name", "files", "ok", "error", "warnings",
    "bone_report", ...}], "errors", "timings"}."""
    return compile_props(objects, options, timings, target, log, cmd="send_character", extra={"skeleton": skeleton})
