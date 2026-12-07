import os
import sys

import inherit
import sandbox
from crypy import environment


_autocomplete_checked = False
_AUTOCOMPLETER_CMD = 'pythoneditor.generate_pythoneditor_autocomplete_files'


class PythonCodeEditor(inherit.base.PythonCodeEditor):

    def _get_intepreter_and_args(self):
        autocomplete_path = os.path.join(sandbox.user_folder, "python", "autocomplete")

        global _autocomplete_checked
        if not _autocomplete_checked or not os.path.isdir(autocomplete_path):
            sandbox.general.execute_command(_AUTOCOMPLETER_CMD)
            _autocomplete_checked = True

        interpreter = "\"%s\"" % environment.python_interpreter()
        args = ["-s"] + [autocomplete_path] + sys.path
        return interpreter, args
