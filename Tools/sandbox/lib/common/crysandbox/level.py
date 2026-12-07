"""
Copyright 2001-2017 Crytek GmbH / Crytek Group. All rights reserved.
"""
import os
from xml.etree import ElementTree as etree


ROUNDING_FACTOR = 64
MAP_DIMENSION_ATTRNAMES = ['startX', 'endX', 'startY', 'endY']


def get_dimensions(path_level):
    """
    From a levels settings xml tries to get the dimensions from the minimap attributes.

    :param str path_level: Level directory path.
    :return: Rounded level dimensions (startX, endX, startY, endY)
    :rtype: tuple
    """
    if os.path.exists(path_level):
        basename = os.path.basename(path_level)

        level_info_xml_path = os.path.join(path_level, basename + '.xml')
        if os.path.exists(level_info_xml_path):
            level_info_xml = etree.parse(level_info_xml_path)
            minimap_xml = level_info_xml.find('MiniMap')
            dimensions = tuple([round(float(minimap_xml.attrib[name]) / ROUNDING_FACTOR) *
                                ROUNDING_FACTOR for name in MAP_DIMENSION_ATTRNAMES])
            return dimensions

    return tuple([0.0] * 4)


if __name__ == '__main__':
    pass
