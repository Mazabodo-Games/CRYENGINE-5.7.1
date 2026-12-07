"""
For standalone environments.
We need to set all search paths properly before calling anything in crypy.
"""


def add_py_packages():
    """
    Looks up the python/packages path to care for common and python_X.Y.Z folders
    to be available. Where X.Y.Z are sys.version_info.major, minor and micro.
    These hold packages that are compiled for a specific python version.
    """
    import sys
    import os
    package_path = os.path.abspath(os.path.join(__file__, '..', '..', '..', 'packages'))

    for path in ['common', 'common.zip']:
        try_path = os.path.join(package_path, path)
        if os.path.exists(try_path) and try_path not in sys.path:
            sys.path.insert(0, try_path)

    this_version = 'python_%i.%i.%i' % (sys.version_info[0:3])
    for path in os.listdir(package_path):
        this_path = os.path.join(package_path, path)
        if path == 'common':
            continue
        if not os.path.isdir(this_path):
            continue

        if this_version.startswith(path) and this_path not in sys.path:
            sys.path.insert(0, this_path)
