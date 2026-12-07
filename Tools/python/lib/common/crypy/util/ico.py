"""
Copyright 2001-2019 Crytek GmbH / Crytek Group. All rights reserved.
"""
import os
import uuid
import subprocess

import crypy.file
import crypy.paths
from crypy import log

from crypy.util import _image_magick


SVG_UPSCALE_DENSITY = 500
CMD_CONVERT_ICO = (
    '{exe} -background none -resize {size}x{size} '
    '-density %i "{source}" "{target}"' % SVG_UPSCALE_DENSITY)
DEFAULT_SIZES = (256, 48, 32, 16)


def create_from(input_path, ico_path=None, sizes=None):
    """
    Given a path to an SVG image this gives you a proper ico file with multiple
    resolutions.
    These can be set with the sizes argument.
    I'd love to use "wand" for this but seems at this state it's unable to handle SVGs
    We fall back to commandline ImageMagick here writing multiple files to temp.

    :param str input_path: input image path
    :param str ico_path: target ico image filename or path. Optional!
        Will be made input_path with '.ico' extension by default.
        If not absolute path it will be put in input_path directory.
    :param sizes: int list of image sizes to convert the svg to and put into the icon file.
        Note that the file gets bigger the more and bigger images you put.
    :rtype: str
    """
    '''
    from wand.image import Image
    from wand.color import Color
    with Image() as img:
        with open(input_path, 'r') as fobj:
            for size in sizes:
                with Image(file=fobj, background=None) as in_img:
                    in_img.resize(size, size)
                    img.sequence.append(in_img)
        img.save(ico_path)
    '''
    _image_magick.check_env()
    if not os.path.isfile(_image_magick.CONVERT_EXE):
        raise Exception('Image Magick "convert" could not be found!'
                        '\n %s' % _image_magick.CONVERT_EXE)
    if not os.path.isfile(input_path):
        raise Exception('Input image could not be found!'
                        '\n %s' % input_path)

    if ico_path is None:
        base = os.path.splitext(input_path)[0]
        ico_path = base + '.ico'
    else:
        if not os.path.isabs(ico_path):
            base, ext = os.path.splitext(ico_path)
            if ext.lower() != '.ico':
                ico_path = base + '.ico'
            ico_path = os.path.join(os.path.dirname(input_path), ico_path)

    size_temp_images = []
    for size in sorted(sizes or DEFAULT_SIZES, reverse=True):
        temp_image = 'convert_to_ico_%s.png' % str(uuid.uuid4())
        temp_image = crypy.paths.get_temp(temp_image)
        cmd = CMD_CONVERT_ICO.format(
            size=size,
            exe=_image_magick.CONVERT_EXE,
            source=input_path,
            target=temp_image)
        subprocess.call(cmd)

        if os.path.isfile(temp_image):
            size_temp_images.append(temp_image)
        else:
            import sys
            import pprint
            log.error('Error calling Image Magick "convert.exe"!\n '
                      'commandline used: %s' % cmd)
            log.error('current work dir: %s' % os.getcwd())
            log.error('sys.path:\n%s' % (pprint.pformat(sys.path)))
            log.error('os environment PATH:\n%s' %
                      (pprint.pformat(os.getenv('path').split(';'))))

            raise Exception('temp_image "%s" was not created!!' % temp_image)

    sources = ' '.join(['"%s"' % i for i in size_temp_images])
    cmd = '{exe} {sources} "{target}"'.format(
        exe=_image_magick.CONVERT_EXE,
        sources=sources,
        target=ico_path)
    subprocess.call(cmd)

    crypy.file.delete(size_temp_images)
    return ico_path


if __name__ == '__main__':
    # pylint: disable=wrong-import-order
    import unittest
    import crypy.util.test.test_ico
    unittest.main(crypy.util.test.test_ico, verbosity=2)
