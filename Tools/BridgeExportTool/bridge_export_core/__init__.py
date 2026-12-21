# Copyright 2026 Mazabodo. Custom addition to CRYENGINE 5.7.1, shared with the CRYENGINE community.
# Anyone interested is welcome to use and improve it.

"""Bridge Export Tool core, shared by the Blender add-on and the 3ds Max plugin.

Pure Python standard library only (the 3ds Max 2022 Python has no numpy). It talks to the
Bridge Export Tool Sandbox plugin over a named pipe and hands geometry over through shared memory,
so no FBX and no intermediate file is ever written.
"""

from .protocol import (
    BridgeClient,
    BridgeError,
    PropObject,
    discover_servers,
    find_server,
    write_debug_package,
)

TOOL_NAME = "Bridge Export Tool"
