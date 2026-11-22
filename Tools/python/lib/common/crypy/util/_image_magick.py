"""
Copyright 2001-2019 Crytek GmbH / Crytek Group. All rights reserved.
"""
import os

import crypy.paths
from crypy import log

IM_PATH = crypy.paths.get_thirdparty('ImageMagick')
IM_PATH_STATIC = IM_PATH + '_static'
IM_CODERS_PATH = os.path.join(IM_PATH, 'modules', 'coders')
ENV_MAGICK_HOME = 'MAGICK_HOME'
ENV_MAGICK_CODER = 'MAGICK_CODER_MODULE_PATH'
wand = None
_wand_tested = None
CONVERT_EXE = os.path.join(IM_PATH_STATIC, 'convert.exe')


def import_wand():
    global wand
    if wand is None:
        import wand.api
        import wand.image
        import wand.color
    return wand


def check_env():
    """
    env var setup needed for wand/ImageMagick
    """
    global _wand_tested
    if _wand_tested is True:
        log.debug('wand/ImageMagick environment test passed already!')
        return

    for p in [IM_PATH, IM_CODERS_PATH]:
        if not os.path.exists(p):
            log.error('Path does not exist: %s' % p)
            return False

    # set the special ImageMagick variables:
    variables = [(ENV_MAGICK_HOME, IM_PATH), (ENV_MAGICK_CODER, IM_CODERS_PATH)]

    def check_vars():
        return all([os.environ.get(name) == path for name, path in variables])

    def set_vars():
        for name, path in variables:
            os.environ[name] = path

    if not check_vars():
        set_vars()
        if not check_vars():
            log.error('Unable to set Environment Variables! (%s)' % str(variables))
            return False

    # care for these paths to be in environment PATH too:
    epath = os.environ["PATH"].strip()
    if not epath.endswith(';'):
        epath = epath + ';'

    for path in [IM_PATH, IM_CODERS_PATH]:
        if path not in epath:
            epath += path + ';'
            log.debug('Added to environment PATH: %s' % path)
        else:
            log.debug('Already in environment PATH: %s' % path)

    # set the path only if changed
    if os.environ["PATH"] != epath:
        os.environ["PATH"] = epath

    _wand_tested = True


if __name__ == '__main__':
    pass
