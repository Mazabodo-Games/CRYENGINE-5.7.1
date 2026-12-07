"""
Copyright 2001-2017 Crytek GmbH / Crytek Group. All rights reserved.
"""
from collections import OrderedDict
from xml.etree import ElementTree as etree


def get_node(xml_node, tag_name, attr_name=None, value=None):
    """
    For one-lined fetching of certain nodes
    with a given tag name, attribute and value.

    :param etree.Element xml_node: The ElementTree Element to search child nodes under.
    :param str tag_name: Find the first node with this tag.
    :param str attr_name: ... with this attribute. Optional.
    :param str value: ... and this value. Optional.
    :return: The first found Element matching the criteria
    :rtype: etree.Element
    """
    for child in xml_node.iter(tag_name):
        if attr_name is None:
            return child
        else:
            if attr_name not in child.attrib:
                continue

            if value is None:
                return child
            else:
                if child.attrib.get(attr_name) == value:
                    return child
                else:
                    continue


def get_node_diff_path(node1, node2, _path=''):
    """
    Super shallow xml node difference test.

    Returns the path to the FIRST node it finds a difference on.
    'None' returned means it didn't find any difference.

    :param etree.Element node1: First node to test against.
    :param etree.Element node2: Second node.
    :rtype: str
    """
    _path += node1.tag
    if node1.tag != node2.tag:
        return _path + '.tag'

    # check for stripped text or None as ''
    if (node1.text or '').strip() != (node2.text or '').strip():
        return _path + '.text'

    if node1.attrib != node2.attrib:
        if isinstance(node1.attrib, OrderedDict) and isinstance(node2.attrib, OrderedDict):
            if dict(node1.attrib) != dict(node2.attrib):
                # print('attrib diff!:\n  %s\n  %s' % (node1.attrib, node2.attrib))
                return _path + '.attrib'
        else:
            return _path + '.attrib'

    if len(node1) != len(node2):
        return _path + '.len'

    for i in xrange(len(node1)):
        result = get_node_diff_path(node1[i], node2[i], _path + '/' + str(i) + ':')
        if result:
            return result


def indent(element, whitespace=' ', linebreak='\r\n', _level=0):
    """
    Makes ElementTree xmls readable with adjustable indentation

    :param etree.Element element: Root element from which to propagate the indentation
    :param str whitespace: Whitespace string to put in front of each node per indentation level.
    :param str linebreak: Linebreak string to put at the end of each row.
    :parm int _level: Internal depth indicator.
    """
    tree_passed = isinstance(element, etree.ElementTree)
    elem = element if not tree_passed else element.getroot()

    indent_string = "%s%s" % (linebreak, str(whitespace * _level))
    if len(elem):
        if not elem.text or not elem.text.strip():
            elem.text = '%s%s' % (indent_string, whitespace)
        if not elem.tail or not elem.tail.strip():
            elem.tail = indent_string

        for elem in elem:
            indent(elem, whitespace, linebreak, _level + 1)

        if not elem.tail or not elem.tail.strip():
            elem.tail = indent_string
    else:
        if _level and (not elem.tail or not elem.tail.strip()):
            elem.tail = indent_string


def get_tree_from_string(xml_code):
    """
    Shorthand to get an ElementTree right from a string.

    :param str xml_code: XML code string to parse.
    :rtype: etree.Element
    """
    parser = etree.XMLParser()
    parser.feed(xml_code)
    return parser.close()


if __name__ == '__main__':
    import unittest
    import crypy.test.test_xmlib
    unittest.main(crypy.test.test_xmlib, verbosity=2)
