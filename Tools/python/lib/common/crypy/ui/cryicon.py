"""
Copyright 2001-2016 Crytek GmbH / Crytek Group. All rights reserved.
"""
import os

from CrySide import QtCore, QtGui, QtSvg

from crypy import log
try:
    from CryQt import CryIcon as _CryIcon
except ImportError:
    from .native import CryIcon as _CryIcon


class CryIcon(_CryIcon):

    def __init__(self, *args, **kwargs):
        """
        CryIcon is a special type of icon that supports automatic tinting from the currently loaded style, specified via
        the "icons_tints" section of the .tws file.

        CryIcon is based on QtGui.QIcon.
        """
        super(CryIcon, self).__init__(*args, **kwargs)


class _SvgRenderMixin(object):

    def __init__(self, name, px=512, scale=1.0, color=None):
        """
        Finally a way to have SVGs as any icon images! While it works straight away in QMenus and
        treeWidgets, buttons, windows and tableWidgets have problems and just don't show them at all.

        This also allows to use one svg resource and have it colored or scaled as well!

        :param str name: Name of the svg resource image. Can be an absolute path or a name from the Qt Resources
        :param int px: Pre-rendering size of the image. Does not affect final size. Valus lower than 512 may cause artifacts
        :param float scale: sizing multiplicator
        :param color: can be a single value to make grayscale composition, a 3 part list/tuple or a QColor directly
        :type color: int, long, float, tuple or list of int, QColor
        """
        # : path to the image that's passed to the QSvgRenderer
        self.image_path = ''

        self.image_path = name

        if os.path.exists(name):
            self.image_path = name
        else:
            if ':' in name:
                self.image_path = name
            else:
                self.image_path = 'svg:' + name

        renderer = QtSvg.QSvgRenderer(self.image_path)
        image = QtGui.QImage(QtCore.QSize(px, px), QtGui.QImage.Format_ARGB32)
        painter = QtGui.QPainter(image)

        if scale != 1.0:
            t = (px / 2) * (1 - scale)
            painter.translate(t, t)
            painter.scale(scale, scale)

        renderer.render(painter)

        if color:
            if isinstance(color, (int, long, float)):
                color = [int(color)] * 3
            if isinstance(color, (tuple, list)):
                color = QtGui.QColor(color[0], color[1], color[2])
            if isinstance(color, QtGui.QColor):
                painter.setCompositionMode(QtGui.QPainter.CompositionMode_SourceIn)
                painter.fillRect(image.rect(), color)
            else:
                log.error('Cannot use color: "%s"' % str(color))

        pixmap = QtGui.QPixmap.fromImage(image)
        self.addPixmap(pixmap)
        painter.end()


class SvgIcon(QtGui.QIcon, _SvgRenderMixin):

    def __init__(self, name, px=512, scale=1.0, color=None, *args, **kwargs):
        """
        Finally a way to have SVGs as any icon images! While it works straight away in QMenus and
        treeWidgets, buttons, windows and tableWidgets have problems and just don't show them at all.

        This also allows to use one svg resource and have it colored or scaled as well!

        :param str name: Name of the svg resource image. Can be an absolute path or a name from the Qt Resources
        :param int px: Pre-rendering size of the image. Does not affect final size. Valus lower than 512 may cause artifacts
        :param float scale: sizing multiplicator
        :param color: can be a single value to make grayscale composition, a 3 part list/tuple or a QColor directly
        :type color: int, long, float, tuple or list of int, QColor
        """
        super(SvgIcon, self).__init__(*args, **kwargs)
        _SvgRenderMixin.__init__(self, name, px, scale, color)


class CrySvgIcon(CryIcon, _SvgRenderMixin):

    def __init__(self, name, px=512, scale=1.0, color=None, *args, **kwargs):
        """
        Finally a way to have SVGs as any icon images! While it works straight away in QMenus and
        treeWidgets, buttons, windows and tableWidgets have problems and just don't show them at all.

        This also allows to use one svg resource and have it colored or scaled as well!

        :param str name: Name of the svg resource image. Can be an absolute path or a name from the Qt Resources
        :param int px: Pre-rendering size of the image. Does not affect final size. Valus lower than 512 may cause artifacts
        :param float scale: sizing multiplicator
        :param color: can be a single value to make grayscale composition, a 3 part list/tuple or a QColor directly
        :type color: int, long, float, tuple or list of int, QColor
        """
        super(CrySvgIcon, self).__init__(*args, **kwargs)
        _SvgRenderMixin.__init__(self, name, px, scale, color)
