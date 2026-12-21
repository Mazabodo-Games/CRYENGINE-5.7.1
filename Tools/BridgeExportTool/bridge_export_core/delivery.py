# Copyright 2026 Mazabodo. Custom addition to CRYENGINE 5.7.1, shared with the CRYENGINE community.
# Anyone interested is welcome to use and improve it.

"""Sends an export to the engine: through the open Sandbox's pipe when there is one for the chosen engine and project,
else through the engine's Resource Compiler straight into the project folder (see offline.py)."""

import time

from . import targets
from .protocol import BridgeClient


def deliver(props, options, timings, log):
    """Returns the reply dict ({ok, results, timings, ...}); 'route' says "sandbox" or "resource_compiler"."""
    target = targets.resolve()
    if target["problems"]:
        raise RuntimeError(target["problems"][0])
    options = dict(options, target_folder=target["destination"])
    started = time.perf_counter()
    if target["server"]:
        with BridgeClient(target["server"]["pipe"]) as client:
            reply = client.send_props(props, options, timings)
        reply["route"] = "sandbox"
    else:
        from . import offline
        reply = offline.compile_props(props, options, timings, target, log)
        reply["route"] = "resource_compiler"
    reply.setdefault("timings", {})["client_round_trip_ms"] = (time.perf_counter() - started) * 1000.0
    reply["target"] = {key: target[key] for key in ("project", "engine_root", "destination_path")}
    return reply


def deliver_character(objects, skeleton, options, timings, log):
    """Characters always compile through the engine's Resource Compiler (the skinning compile exists only there).
    With a Sandbox open on the project, its asset browser picks the new files up; the plugin is asked to convert the
    copied textures right away instead of at its next start."""
    target = targets.resolve()
    if target["problems"]:
        raise RuntimeError(target["problems"][0])
    options = dict(options, target_folder=target["destination"])
    started = time.perf_counter()
    # Full map set and a shader per part (skin, hair, eyes), so the .mtl files are not left on default textures.
    from . import character_materials
    character_materials.complete(objects, log)
    from . import offline
    reply = offline.compile_character(objects, skeleton, options, timings, target, log)
    reply["route"] = "resource_compiler"
    if target["server"]:
        try:
            with BridgeClient(target["server"]["pipe"]) as client:
                client.request({"cmd": "run_pending_textures"})
        except Exception as error:  # an older plugin without the command converts them at its next start
            log("Sandbox did not take the texture job now (%s); it runs when Sandbox next opens the project." % error)
    reply.setdefault("timings", {})["client_round_trip_ms"] = (time.perf_counter() - started) * 1000.0
    reply["target"] = {key: target[key] for key in ("project", "engine_root", "destination_path")}
    return reply
