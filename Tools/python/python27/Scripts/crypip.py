"""
Script used by pip.exe to add our package path as a target path for installation trough pip.
"""

import sys
import os
from pip import main

if __name__ == '__main__':
    py_path = sys.prefix
    sys.executable = os.path.join(py_path, "python.exe")
    os.environ["PATH"] = ("%s;" % py_path)+os.environ["PATH"]
    os.chdir(py_path)
    if  len(sys.argv) > 1 and sys.argv[1] == "install":
        path = os.path.dirname(sys.argv[0])
        path = os.path.abspath(path)
        sys.argv.insert(len(sys.argv)-1,'--install-option=--install-lib=%s' % os.path.join(path, "../../packages/common").replace("/", "\\"))
    main()