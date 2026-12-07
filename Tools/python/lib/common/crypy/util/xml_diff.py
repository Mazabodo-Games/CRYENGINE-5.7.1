"""
Copyright 2001-2017 Crytek GmbH / Crytek Group. All rights reserved.
"""
from xml.etree import ElementTree as etree
from crypy.util import five


def xml_tree_to_dict(node):
    """
    Serealizes an ElementTree object and all children to a string based python dictionary where::

        {'tag': 'TagName',
         'attrib': {'attribute1': 'value1'},
         'children': [
             {'tag': 'SubTagName',
              'children': [
                  {'tag': ...}]
              }]
         }

    """
    if isinstance(node, etree.ElementTree):
        node = node.getroot()

    node_dict = {'tag': node.tag}
    if node.attrib:
        node_dict['attrib'] = node.attrib
    for subnode in node:
        node_dict.setdefault('children', []).append(xml_tree_to_dict(subnode))
    return node_dict


def dict_to_xml_tree(node_dict):
    root_element = dict_to_element(node_dict)
    xml_obj = etree.ElementTree(root_element)
    return xml_obj


def dict_to_element(node_dict):
    tagname = node_dict.get('tag')
    if tagname is None:
        import pprint
        raise RuntimeError('Given node dictionary has no "Tag" given! Cannot build xml element!\n'
                           '  %s' % (pprint.pformat(node_dict)))

    node = etree.Element(tagname, attrib=node_dict.get('attrib', {}))

    for child in node_dict.get('children', []):
        node.append(dict_to_element(child))

    return node


def get_nodes(etree1, etree2):
    """
    """
    import deepdiff

    dict1 = xml_tree_to_dict(etree1.getroot())
    dict2 = xml_tree_to_dict(etree2.getroot())
    diff_dict = deepdiff.DeepDiff(dict1, dict2, ignore_order=True)

    node_dict = {}
    for path, changes in five.iteritems(diff_dict.get('values_changed', {})):
        node = etree1.getroot()
        node_dict.setdefault(node, {})
        current_dict = node_dict[node]

        parts = path.split('][')
        parts[0] = parts[0][5:]
        index = 0
        while True:
            attr = parts[index]
            if attr == "'children'":
                child_index = int(parts[index + 1])
                node = list(node)[child_index]
                current_dict[node] = {}
                current_dict = current_dict[node]
                index += 2
            elif attr == "'attrib'":
                attr_name = parts[index + 1][1:-2]
                current_dict[attr_name] = changes
                break
            else:
                break

    return node_dict


if __name__ == '__main__':
    pass
