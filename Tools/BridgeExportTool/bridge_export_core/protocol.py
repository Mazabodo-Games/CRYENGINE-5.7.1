# Copyright 2026 Mazabodo. Custom addition to CRYENGINE 5.7.1, shared with the CRYENGINE community.
# Anyone interested is welcome to use and improve it.

"""Pipe and shared-memory client for the Bridge Export Tool Sandbox plugin.

Wire format (must match Code/Sandbox/Plugins/BridgeExportTool/BridgeServer.cpp):
- Control messages are UTF-8 JSON, each preceded by its length as a 4 byte little-endian integer.
- Geometry travels in one named file mapping per request. The request only carries the mapping
  name, its size and, per object, [offset, bytes] of each stream inside it.

Streams of a prop object, all little-endian and in triangle-corner order (3 corners per triangle):
  positions    float32 x3 per corner, metres, object pivot at the origin
  normals      float32 x3 per corner, exactly what the DCC viewport shows
  uvs          float32 x2 per corner, DCC convention (V up); the engine flips V      (optional)
  colors       uint8 x4 per corner, RGBA                                              (optional)
  material_ids uint32 per triangle, index into the object's material list             (optional)

A character (cmd "send_character", see CHARACTER below) adds per skinned object:
  corner_vertex      uint32 per corner, index of the DCC vertex the corner belongs to (keeps welding and weights)
  bone_indices       uint16 x4 per DCC vertex, index into skeleton["bones"]
  bone_weights       uint8 x4 per DCC vertex, sum 255 (unused slots 0/0)
  bone_indices_extra uint16 x4 per DCC vertex, influences 5-8 (only when options["max_influences"] == 8)
  bone_weights_extra uint8 x4 per DCC vertex, influences 5-8 (the 8 weights together sum 255)
Positions and normals of a skinned object are in the skeleton's space (the armature/root at the origin), bind pose.

Python 3.7 compatible (3ds Max 2022) and standard library only.
"""

import glob
import json
import mmap
import os
import struct
import time
import uuid

_ALIGNMENT = 16
_request_counter = [0]


class BridgeError(RuntimeError):
    pass


class PropObject(object):
    """One static object to send. Stream values are bytes-like objects (bytes, bytearray,
    memoryview, array.array or a contiguous numpy array)."""

    def __init__(self, name, guid, triangles, positions, normals, uvs=None, colors=None,
                 material_ids=None, materials=None, parent=None, extra_streams=None, skin=None):
        self.name = name
        # Guid of the top object of a hierarchy for a child: the plugin writes the whole hierarchy into the parent's
        # CGF, one part per object, with positions already relative to the parent's pivot.
        self.parent = parent
        self.guid = guid or str(uuid.uuid4())
        self.triangles = int(triangles)
        self.streams = {
            "positions": positions,
            "normals": normals,
            "uvs": uvs,
            "colors": colors,
            "material_ids": material_ids,
        }
        # Character streams (corner_vertex, bone_indices, bone_weights, ...): see the module docstring.
        if extra_streams:
            self.streams.update(extra_streams)
        # DCC half of the bone report: {"max_influences", "bones_used", "unweighted_vertices", "truncated_vertices",
        # "dropped_groups": [...], "shape_keys"}.
        self.skin = skin
        # Each material: {"name", "base_color": [r,g,b,a] linear, "roughness", "metallic",
        # "emissive": [r,g,b], "opacity_mode": "opaque"|"alpha_test", "two_sided",
        # "textures": [{"path", "role", "confirmed"}]}
        self.materials = materials or []


def _byte_view(data):
    view = memoryview(data)
    if view.ndim != 1 or view.format != "B":
        view = view.cast("B")
    return view


def _layout(objects):
    """Assigns every stream an aligned [offset, bytes] range in one block."""
    offset = 0
    headers = []
    chunks = []
    for prop in objects:
        streams = {}
        for name, data in prop.streams.items():
            if data is None:
                continue
            view = _byte_view(data)
            offset = (offset + _ALIGNMENT - 1) // _ALIGNMENT * _ALIGNMENT
            streams[name] = [offset, view.nbytes]
            chunks.append((offset, view))
            offset += view.nbytes
        header = {
            "name": prop.name,
            "guid": prop.guid,
            "triangles": prop.triangles,
            "streams": streams,
            "materials": prop.materials,
        }
        if prop.parent:
            header["parent"] = prop.parent
        if getattr(prop, "skin", None):
            header["skin"] = prop.skin
        headers.append(header)
    return headers, chunks, max(offset, 1)


def discover_servers():
    """Running Sandbox instances that published a Bridge Export Tool discovery file."""
    root = os.path.join(os.environ.get("LOCALAPPDATA", ""), "BridgeExportTool", "servers")
    servers = []
    for path in glob.glob(os.path.join(root, "*.json")):
        try:
            with open(path, "r", encoding="utf-8") as handle:
                info = json.load(handle)
        except (OSError, ValueError):
            continue
        info["discovery_file"] = path
        servers.append(info)
    servers.sort(key=lambda item: item.get("updated", ""), reverse=True)
    return servers


def find_server():
    """Newest server whose pipe answers, or None."""
    for info in discover_servers():
        try:
            with BridgeClient(info["pipe"]) as client:
                status = client.request({"cmd": "hello"})
            if status.get("ok"):
                info.update(status)
                return info
        except (OSError, BridgeError, KeyError):
            continue
    return None


class BridgeClient(object):
    def __init__(self, pipe_name, timeout_seconds=30.0):
        self.pipe_name = pipe_name
        self.timeout_seconds = timeout_seconds
        self._handle = None

    def __enter__(self):
        self.open()
        return self

    def __exit__(self, *args):
        self.close()

    def open(self):
        deadline = time.time() + self.timeout_seconds
        while True:
            try:
                self._handle = open(self.pipe_name, "r+b", buffering=0)
                return
            except OSError as error:
                # ERROR_PIPE_BUSY: the server is still serving another client. ERROR_FILE_NOT_FOUND right
                # after another connection: the server is between pipe instances for a few milliseconds.
                if time.time() > deadline or getattr(error, "winerror", 0) not in (2, 231):
                    raise
                time.sleep(0.005)

    def close(self):
        if self._handle:
            self._handle.close()
            self._handle = None

    def _read_exact(self, size):
        data = bytearray()
        while len(data) < size:
            chunk = self._handle.read(size - len(data))
            if not chunk:
                raise BridgeError("Sandbox closed the connection.")
            data.extend(chunk)
        return bytes(data)

    def request(self, message):
        payload = json.dumps(message).encode("utf-8")
        self._handle.write(struct.pack("<I", len(payload)) + payload)
        size = struct.unpack("<I", self._read_exact(4))[0]
        reply = json.loads(self._read_exact(size).decode("utf-8"))
        return reply

    def send_props(self, objects, options=None, client_timings=None):
        """Sends static objects; Sandbox writes .cgf/.mtl, places them and replies with timings."""
        headers, chunks, size = _layout(objects)
        _request_counter[0] += 1
        name = "Local\\BridgeExportTool_%d_%d_%d" % (os.getpid(), int(time.time() * 1000) % 100000000, _request_counter[0])
        block = mmap.mmap(-1, size, tagname=name)
        try:
            for offset, view in chunks:
                block[offset:offset + view.nbytes] = view
            message = {
                "cmd": "send_props",
                "shm": name,
                "size": size,
                "objects": headers,
                "options": options or {},
                "client_timings": client_timings or {},
            }
            return self.request(message)
        finally:
            # The server copies the block before it replies, so it can be released now.
            block.close()


    def add_lods(self, cgf, lods):
        """Queues LOD generation for a sent model. cgf: game path (Objects/...) or absolute path; lods: the
        options["lods"] block from lods.to_options()["lods"]. Reply: {"ok", "state": "queued", "job", "warnings"}
        or {"ok": False, "error"}. The job runs after the reply; follow it with lod_status()."""
        return self.request({"cmd": "add_lods", "cgf": cgf, "lods": lods})

    def lod_status(self):
        """{"ok", "busy", "queued", "current": {"job", "cgf", "lod", "levels"}, "jobs": [{"job", "cgf", "state":
        "done"|"failed"|"skipped", "levels": [{"lod", "method", "cgf", "mtl", "triangles", "est_distance_m", "ms",
        "error", "skipped"}], "warnings", "error", "manifest", "removed", "ms"}]} (the last 32 jobs, newest last)."""
        return self.request({"cmd": "lod_status"})

    def run_pending_lods(self):
        """Runs the pending *.lodjob.json jobs of the open project now instead of at the next Sandbox start."""
        return self.request({"cmd": "run_pending_lods"})


# CHARACTER: the header of cmd "send_character" also carries
#   "skeleton": {"root": name, "bones": [{"name", "parent": index or -1, "b2w": 12 floats (3x4 row-major rotation|translation,
#                bind pose, metres, orthonormal), "deform": bool}], "renamed_prefix": "" or "Bip001->Bip01"}
# and options["outputs"]: ["chr"], ["skin"] or ["chr", "skin", "cdf"], options["character_name"],
# options["max_influences"] (4 or 8), options["reference_chr"] (game path of a .chr, for the .skin bone report).
# Bones are parent-first; the engine re-sorts them depth-first itself. Characters always compile through the
# engine's Resource Compiler (see offline.compile_character), with or without an open Sandbox.


def write_debug_package(path, objects, options=None, client_timings=None, cmd="send_props", extra=None):
    """Writes the exact request a live export sends (header JSON + binary block) for
    bridge_export_tool.import_package() and for the Resource Compiler route. extra: more top-level header keys
    (the "skeleton" of a character)."""
    headers, chunks, size = _layout(objects)
    message = {
        "cmd": cmd,
        "objects": headers,
        "options": options or {},
        "client_timings": client_timings or {},
    }
    if extra:
        message.update(extra)
    header = json.dumps(message).encode("utf-8")
    blob = bytearray(size)
    for offset, view in chunks:
        blob[offset:offset + view.nbytes] = view
    with open(path, "wb") as handle:
        handle.write(struct.pack("<I", len(header)))
        handle.write(header)
        handle.write(blob)
    return path
