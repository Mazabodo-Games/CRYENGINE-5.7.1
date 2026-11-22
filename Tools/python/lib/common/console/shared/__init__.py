"""
Copyright 2001-2016 Crytek GmbH / Crytek Group. All rights reserved.
"""
from crypy import settings
from crypy.common import Singleton
from enum import Enum


class BufferType(Enum):
    Buffer = 1
    File = 2


class BufferSaveData(object):
    def __init__(self):
        import uuid
        self.guid = str(uuid.uuid4())
        self.name = "Python"
        self.type = BufferType.Buffer


class ConsoleSettings(settings.SettingsClass):
    project_path = ""
    recent_files = []
    recent_files_ = settings.ListSetting(name="Recent Files",
                                         tooltip="List of recently opened files",
                                         user_editable=True,
                                         save_if_default=True)
    enable_console_debug_log = False
    zoom_level = 0
    panel_linenumber = True
    panel_checker = True
    panel_folding = True


class Executor(Singleton):
    def __init__(self):
        self._command_callbacks = []
        self._output_callbacks = []

    def execute(self, string):
        for command_callback in self._command_callbacks:
            command_callback(string)

        import __main__
        try:
            cmd_result = eval(string, __main__.__dict__, __main__.__dict__)
        except Exception:
            exec(string, __main__.__dict__, __main__.__dict__)
            cmd_result = None

        # print the resulting commands
        if cmd_result is not None:
            for output_callback in self._output_callbacks:
                output_callback(cmd_result)

    def register_command_callback(self, callback):
        self._register(callback, self._command_callbacks)

    def register_result_callback(self, callback):
        self._register(callback, self._output_callbacks)

    def unregister_command_callback(self, callback):
        self._unregister(callback, self._command_callbacks)

    def unregister_result_callback(self, callback):
        self._unregister(callback, self._output_callbacks)

    def _register(self, callback, container):
        if callback not in container:
            container.append(callback)

    def _unregister(self, callback, container):
        if callback in container:
            container.remove(callback)
