"""
Copyright 2001-2019 Crytek GmbH / Crytek Group. All rights reserved.
"""
import os
from xml.etree import ElementTree as et

from crypy import log
from crypy.util import five


class XML(object):

    def __init__(self, path=''):
        self._path = path
        self.check = False
        self.exists = os.path.isfile(path)
        self.text = ''
        self.root = None

    def parse(self):
        if not self.exists:
            log.error('cannot parse! Path inexistent: %s' % self.path)
            return False

        try:
            self.tree = et.parse(self.path)
            self.root = self.tree.getroot()
        except Exception:
            log.error('parsing failed! need to build new tree... (%s)' % self.path)
            return False

        return True

    @property
    def path(self):
        return self._path

    @path.setter
    def path(self, this):
        self._path = this
        self.exists = os.path.exists(self._path)

    def write(self):
        if self.check:
            try:
                indent(self.root)
                self.tree.write(self.path)
            except Exception as error:
                log.error('XML could not be written!\n  error: %s\n  %s' %
                          (error, self.path))
                return
            self.check = False

    def list_check(self, tags, attrs={}, parent=None, keyattr=''):
        """
        Checks a range of tags under given parent element
        Either tags or attrs argument HAVE to be a list! If both are, they have
        to have the same count! If one of them is a non list it will be applied
        to each element.

        What if the attributes get amended at some point?
        <Tag name="x1"/>
        becomes:
        <Tag name="x1" attr="blurp"/>
        have a key attribute? Say keyattr='name'?
        """

        #
        tags_is_list = isinstance(tags, list)
        attr_is_list = isinstance(attrs, list)
        if not tags_is_list and not attr_is_list:
            raise Exception('Either tags or attrs have to be <type list> to '
                            'create list of xml elements!')

        tags_len = 0 if not tags_is_list else len(tags)
        attr_len = 0 if not attr_is_list else len(attrs)
        # so one is a list but zero: no element to create! Just return.
        if not tags_len and not attr_len:
            return

        if tags_len and attr_len and tags_len != attr_len:
            raise Exception('Both, tags & attrs have to have the same length!')

        if not tags_len and not isinstance(tags, five.STRING_TYPES):
            raise Exception('tags must be string or list! Given: %s' % type(tags))

        if not attr_len and not isinstance(attrs, dict):
            raise Exception('attrs must be dict or list! Given: %s' % type(tags))

        if parent is None:
            parent = self.root

        # collect elements as keys and data as values in dict
        if keyattr:
            current = dict([(c, (c.tag, [(keyattr, c.get(keyattr))])) for c in parent])
        else:
            current = dict([(c, (c.tag, c.items())) for c in parent])

        elements = []
        for i in range(max(tags_len, attr_len)):
            tag = tags[i] if tags_len else tags
            att = attrs[i] if attr_len else attrs

            if keyattr:
                this = tag, [(keyattr, att.get(keyattr))]
                elements.append(this)
                if this not in current.values():
                    self.check = True
                    et.SubElement(parent, tag, att)
            else:
                this = tag, [(k, v) for k, v in att.iteritems()]
                elements.append(this)
                if this not in current.values():
                    self.check = True
                    et.SubElement(parent, tag, att)

        gone = [(k, v) for (k, v) in current.iteritems() if v not in elements]
        if gone:
            self.check = True
            for element in gone:
                parent.remove(element[0])

    def tree_check(self, rootname, attributes={}, text=''):
        """
        must be the first method to be called by your evaluation as it
        checks the existence of your resulting xml
        """
        if not self.path:
            raise Exception('No path given!')

        self.tree = None
        if os.path.exists(self.path):
            try:
                self.tree = et.parse(self.path)
                self.root = self.tree.getroot()

                if self.root.tag != rootname:
                    msg = 'XML root tag is not of type "%s"!! (%s)' % (rootname, self.path)
                    log.error(msg)
                    # redo the whole thing
                    self.tree = None
                    # self.check = True
                    # self.root.tag = rootname
            except Exception:
                log.error('parsing failed! Building new tree... (%s)' % self.path)

        if self.tree is None:
            self.check = True
            self.text += text
            # print('rootname: %s' % rootname)
            self.root = et.Element(rootname)
            self.tree = et.ElementTree(self.root)

        self.attribute_check(self.root, attributes)
        return self.root

    def element_check(self, name, attributes={}, parent=None,
                      single=True, key_attr='', attr_override=True):
        """
        If single is False we need to check if the attributes match as well!
        so we can have stuff like:
        <Tags>
          <Tag name="x1"/>
          <Tag name="x2"/>
        """
        if parent is None:
            parent = self.root

        elements = parent.findall(name)
        if single:
            for x in elements[1:]:
                self.check = True
                parent.remove(x)
            element = elements[0] if len(elements) else None
        else:
            element = parent.find(name)

        if element is None:
            self.check = True
            element = et.SubElement(parent, name)

        self.attribute_check(element, attributes, attr_override=attr_override)

        return element

    def attribute_check(self, element, attributes={}, attr_override=True):
        """ cases:
            * attr set
                * override off > continue
                * attr == value > continue
            set it

        """
        for attr, value in five.iteritems(attributes):
            value = str(value)
            if attr in element.keys():
                if attr_override is False:
                    continue
                if str(element.get(attr)) == value:
                    continue
            self.check = True
            element.set(attr, value)


def indent(elem, level=0, whitespace=' '):
    """
    makes ElementTree xmls readable with adjustable indentation
    """
    i = "\n%s" % str(whitespace * level)
    if len(elem):
        if not elem.text or not elem.text.strip():
            elem.text = '%s%s' % (i, whitespace)
        if not elem.tail or not elem.tail.strip():
            elem.tail = i
        for elem in elem:
            indent(elem, level + 1, whitespace)
        if not elem.tail or not elem.tail.strip():
            elem.tail = i
    else:
        if level and (not elem.tail or not elem.tail.strip()):
            elem.tail = i


def tree_check(path, rootname, check=None, attributes={}, errorOut=True, checkMsgs=None):
    # default "check" to False only if given already
    check = False if check is None else check
    if not os.path.exists(path):
        check = True
        # text += 'Creating file "%s". ' % self.ctrl.fle
        root = et.Element(rootname)
        tree = et.ElementTree(root)
    else:
        tree = et.parse(path)
        root = tree.getroot()
        if root.tag != rootname:
            msg = 'XML root tag is not of type "%s" - %s' % rootname, path
            if errorOut:
                raise et.ParseError(msg)
            else:
                log.error(msg)
        else:
            root.tag = rootname

    rtrn = tree, root
    if check is not None:
        rtrn += check,
    if checkMsgs is not None:
        rtrn += checkMsgs,
    return rtrn


def element_check(parent, name, check=None, attributes={}, onlyCheck=False,
                  single=True):
    # default "check" to False only if given already
    check = False if check is None else check

    if single:
        elements = parent.findall(name)
        for x in elements[1:]:
            parent.remove(x)
        element = elements[0]
    else:
        element = parent.find(name)

    if element is None:
        check = True
        element = et.SubElement(parent, name)

    for attr, value in five.iteritems(attributes):
        if element.get(attr) != value:
            check = True
            element.set(attr, value)

    if onlyCheck:
        return check
    return element, check
