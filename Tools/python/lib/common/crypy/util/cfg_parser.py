"""
Functions to help handle "cfg" files like we use in CryEngine
"""
import os.path

from crypy.util.str import to_typed_value


def parse(path):
    """
    Given full path to CryEngine format cgf file, function parses it and returns as dictionary

    :param str path:
    :rtype: dict
    """
    conf_dict = {}

    with open(path) as f_obj:
        config_lines = f_obj.read().split('\n')

    for line in config_lines:
        line = line.strip()
        if not line:
            continue
        if line.startswith(';') or line.startswith('--') or line.startswith('#'):
            continue
        if '=' not in line:
            continue

        key, value = line.split('=', 1)
        value = value.strip()
        converted = to_typed_value(value)
        if converted == value:
            # unwrap quote enclosed values
            for sign in ['"', "'"]:
                if value.startswith(sign) and value.endswith(sign):
                    value = value[1:-1]
                    break
        else:
            value = converted

        conf_dict[key.strip()] = value
    return conf_dict


def get_engine_system_config(path=''):
    """
    Parses engine system.cfg

    :param str path: [optional] Path to directory where to look into. If omitted or empty, current build is used.
    :rtype: dict
    """
    import crypy.paths
    if not path:
        path = crypy.paths.get_build()

    return parse(os.path.join(path, crypy.paths.SYSTEM_CGF_NAME))
