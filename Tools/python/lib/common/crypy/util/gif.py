"""
Gif image sequence processing stuff using wand/ImageMagick

Copyright 2001-2016 Crytek GmbH / Crytek Group. All rights reserved.
"""
import os
import ctypes
import traceback
import subprocess

import crypy.file
from crypy import log

from crypy.util import _image_magick, five


WORKING_EXT = ['.png']
DEFAULT_DELAY = 5


def assemble(input_paths_list, output_path, background=None, delay=None):
    """
    Takes a list of image paths and creates an animated gif out of those.

    .. Note:: The **delay** thing is something that's passed into the wand sequence object.
     It's supposed to be `hundreds of seconds  <http://docs.wand-py.org/en/0.3.3/wand/sequence.html#wand.sequence.SingleImage.delay>`_
     but seems to behave a little weird.

    :param list input_paths_list: List of paths to image files.
    :param str output_path: Target gif-file path to write to.
    :param str background: Background color name if wanted. Transparant if None.
    :param int delay: Delay value to put between animation frames. Defaults to 3.
    """
    _check_image_file_list(input_paths_list)
    _image_magick.check_env()
    wand = _image_magick.import_wand()

    # create the color if wanted
    if background is not None:
        if isinstance(background, five.STRING_TYPES):
            background = wand.color.Color(background)

    if delay is None:
        delay = DEFAULT_DELAY

    # Tell python about library method
    wand.api.library.MagickSetImageDispose.argtypes = [
        ctypes.c_void_p,  # Wand
        ctypes.c_int]  # DisposeType

    # Define enum DisposeType
    BackgroundDispose = ctypes.c_int(2)

    try:
        # finally assemble the new gif image
        with wand.image.Image() as new_gif:
            for img_path in input_paths_list:
                img_path = img_path.replace('\\', '/')
                with wand.image.Image(filename=img_path) as input_img:
                    if background is None:
                        with wand.image.Image(width=input_img.width, height=input_img.height) as new_img:
                            new_img.composite(input_img, 0, 0)
                            wand.api.library.MagickSetImageDispose(new_img.wand, BackgroundDispose)
                            new_gif.sequence.append(new_img)
                    else:
                        with wand.image.Image(width=input_img.width, height=input_img.height, background=background) as new_img:
                            new_img.composite(input_img, 0, 0)
                            new_gif.sequence.append(new_img)

                    last = new_gif.sequence[-1]
                    last.delay = delay
                    last.destroy()

            new_gif.save(filename=output_path)

    except Exception as error:
        tb = traceback.format_exc().strip()
        log.error(tb)
        raise error

    return output_path


def assemble_from_dir(input_path, output_path, background=None, ext=None, delay=None):
    """
    Almost same as assemble(). Just takes a path to search image files in.

    :param str input_path: Path to folder with image files.
    :param str output_path: Target gif-file path to write to.
    :param str background: Background color name if wanted. Transparant if None.
    :param str ext: Reduces found files to ones with given extension.
    :param int delay: Delay value to put between animation frames. Defaults to 3.
    """
    if ext is None:
        ext = WORKING_EXT

    # get image files from a given folder
    if not os.path.isdir(input_path):
        raise RuntimeError('Need an existing path to browse for images!')

    input_paths_list = crypy.file.get(input_path, ext, fullpath=True)

    if not input_paths_list:
        raise RuntimeError('No images gathered!\n  input_path:%s\n  ext:%s' % (input_path, ext))

    return assemble(input_paths_list, output_path, background, delay)


def resize(src_path, dst_path=None, x=None, y=None):
    _image_magick.check_env()
    wand = _image_magick.import_wand()

    with wand.image.Image() as dst_image:
        with wand.image.Image(filename=src_path) as src_image:
            for frame in src_image.sequence:
                frame.resize(x, y)
                dst_image.sequence.append(frame)
        dst_image.save(filename=dst_path)


def assemble_fallback(input_paths_list, output_path, background=None, delay=None):
    """
    Tries to use ImageMagick directly via commandline without the wand python api.

        convert -delay 100 -dispose Background \
                -page 100x100+5+10  balloon.gif  \
                -page +35+30 medical.gif  \
                -page +62+50 present.gif  \
                -page +10+55 shading.gif  \
            -loop 0  anim_bgnd.gif
    """
    _check_image_file_list(input_paths_list)
    _image_magick.check_env()

    cmd_parts = [_image_magick.CONVERT_EXE]

    if delay is None:
        delay = DEFAULT_DELAY
    cmd_parts.append('-delay')
    # cmd_parts.append(str(delay * 10))
    cmd_parts.append(str(delay))

    if background is None:
        cmd_parts += ['-dispose', 'Background']
    else:
        cmd_parts += ['-background', background]

    cmd_parts += input_paths_list
    cmd_parts += ['-loop', '0', output_path]

    with crypy.file.change_test(output_path) as changetest_obj:
        subprocess.call(subprocess.list2cmdline(cmd_parts), shell=True)
        if not changetest_obj.changed():
            raise RuntimeError('assemble_fallback failed! File unchanged! %s' % output_path)

    return output_path


def _check_image_file_list(input_paths_list):
    """check the input data is all valid"""
    if not input_paths_list:
        raise RuntimeError('No image paths given!')

    for file_path in input_paths_list:
        if not os.path.exists(file_path):
            raise Exception('Inexistent file given: %s' % file_path)
            return
        _name, _ext = os.path.splitext(file_path)
        if _ext.lower() not in WORKING_EXT:
            raise Exception('File has untested extension: %s' % file_path)
            return


if __name__ == '__main__':
    import unittest
    import crypy.test.test_gif
    unittest.main(crypy.test.test_gif, verbosity=2)
