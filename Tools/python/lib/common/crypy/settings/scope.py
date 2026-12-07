"""
Copyright 2001-2016 Crytek GmbH / Crytek Group. All rights reserved.
"""
import enum


class EScope(enum.IntEnum):
    """
    Enum used for determining setting scope.
    """
    #: Saved in local appdata
    UserLocal = 1
    #: Saved in roaming appdata
    UserRoaming = 2
    #: Common setting for the local computer.
    LocalMachine = 3
    #: Unique to the host application (max, maya, standalone). Saved in local appdata.
    HostType = 4
    #: Similar to HostType, but each standalone app is considered unique, instead of grouped under 'standalone'.
    HostName = 5
    #: The path to the tools directory is used to create a unique hash to save these settings.
    ToolsDirectory = 6
    #: Stored remotely in a shared database.
    #SharedDatabase = 10
