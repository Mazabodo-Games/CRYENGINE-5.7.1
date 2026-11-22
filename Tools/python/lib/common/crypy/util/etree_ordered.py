"""
**For ordered attributes in XML files.**

Yes, contrary to the xml specification CRYENGINES xml files have ordered attributes. Most of the
time a "name"-attribute is the first one and ones that have a contextual relation come together like::

    overall_time="4325", exit_time="4156", ...

Of course it all comes down to the diff tool you use to Verify changes to xml files: There are ones
that work on a nodal base rather than text-diffing xml, which is per definition useless: 2 xml
documents that have completely messed up attribute order can be exactly the same.

So having ordered attributes fixes the diffing issue but not only that: Since we work with version
control, the actual changes written to the server are MUCH smaller with smaller text change!

This code is mostly borrowed from stackoverflow here:
http://stackoverflow.com/a/30902567/469322

Simple example::

 import etree_ordered
 tree = etree_ordered.parse(xml_path)
 tree.write()

This writes back to source path. To write to other path do like usual::

 tree.write(new_xml_path)

Or patch and use the custom OrderedXMLTreeBuilder yourself::

 import xml.etree.ElementTree as etree
 import etree_ordered
 etree_ordered.patch_etree()
 tree = etree.parse(xml_path, etree_ordered.OrderedXMLTreeBuilder())
 tree.write(xml_path)
 etree_ordered.unpatch_etree()

.. important:: Both the patching and the custom TreeBuilder are essential!
"""
import os
from functools import partial
from collections import OrderedDict
import xml.etree.ElementTree as etree

# : Ending before inline tag closing (with attributes or namespaces).
ENDING_WHITESPACE = ''
# : Ending before blank inline tag closing.
EMPTY_ENDING_WHITESPACE = ''
# : Ending of the entire file
END_OF_FILE = ''
_etree_serialize_xml_backup = None


def parse(file_path):
    """
    Shorthand to get the attribute order preserved xml object from a path.

    .. Note:: Using the write method of the returned object nullifies the
     effect unless it's patched!
     Use the etree_ordered.write function to not deal with the patching at all.

    :param str file_path: Path to an xml file to parse.
    :return: Parsed ElementTree xml object instance.
    :rtype: etree.ElementTree
    """
    xml_obj = etree.parse(file_path, OrderedXMLTreeBuilder())
    # backup the native write method
    xml_obj._write = xml_obj.write
    # override the write method with our curstom one that handles the patching
    xml_obj.write = partial(_write, xml_obj)
    # put the source path to the object
    xml_obj._source = file_path
    # remember end of file linebreaks if any
    xml_obj._eof = _get_eof(file_path)

    return xml_obj


def patch_etree():
    """
    Overrides the _serialize_xml function in xml.etree.ElementTree with one
    that has sorted attribute items. Backs the original up to be restorable later on.
    """
    if etree._serialize_xml is _sorted_serialize_xml:
        raise RuntimeError('ElementTree is already patched with "_sorted_serialize_xml"')

    global _etree_serialize_xml_backup
    _etree_serialize_xml_backup = etree._serialize_xml
    etree._serialize_xml = _sorted_serialize_xml
    etree._serialize['xml'] = etree._serialize_xml


def unpatch_etree():
    """
    Recovers the original ElementTree _serialize_xml function.
    """
    if not is_patched():
        raise RuntimeError('There is no backup available, probably is ElementTree is not patched!')

    global _etree_serialize_xml_backup
    etree._serialize_xml = _etree_serialize_xml_backup
    etree._serialize['xml'] = etree._serialize_xml
    _etree_serialize_xml_backup = None


def is_patched():
    """
    Checks if ElementTree was already monkey patched with the custom serealizer.

    :return: True if patched/False if not.
    :rtype: bool
    """
    return _etree_serialize_xml_backup is not None


def write(xml_obj, file_path):
    """
    To write an ElementTree with ordered attributes.
    Handles patching/unpatching etree on demand.

    :param etree.ElementTree xml_obj: Input ElementTree object.
    :param str file_path: Target path to write to.
    """
    patched_already = is_patched()
    if not patched_already:
        patch_etree()

    xml_obj.write(file_path)

    if not patched_already:
        unpatch_etree()


def _write(xml_obj, file_path=None):
    """
    To be used as partial override for the native ElementTree.write method.
    Handles patching/unpatching on demand and offers to use write without an argument
    to write back to the original source path.

    :param etree.ElementTree xml_obj: Input ElementTree object.
    :param str file_path: Target path to write to.
        Only optional for ElementTree object parsed with the custom parse function here.

    """
    patched_already = is_patched()
    if not patched_already:
        patch_etree()

    if file_path is None:
        file_path = xml_obj._source

    # Using original .write-func backed up to ._write
    # as .write is now THIS one here.
    xml_obj._write(file_path)

    # Patch end of file linebreaks if not forced via END_OF_FILE
    # and there is actually something to write.
    if hasattr(xml_obj, '_eof') and not END_OF_FILE:
        if xml_obj._eof:
            with open(file_path, 'a') as file_obj:
                file_obj.write(xml_obj._eof)

    if not patched_already:
        unpatch_etree()


def _sorted_serialize_xml(write, elem, encoding, qnames, namespaces, _is_root=True):
    """
    An attribute order preserving ElementTree xml serealize function.
    """
    tag = elem.tag
    text = elem.text
    if tag is etree.Comment:
        write("<!--%s-->" % etree._encode(text, encoding))
    elif tag is etree.ProcessingInstruction:
        write("<?%s?>" % etree._encode(text, encoding))
    else:
        tag = qnames[tag]
        if tag is None:
            if text:
                write(etree._escape_cdata(text, encoding))
            for e in elem:
                _sorted_serialize_xml(write, e, encoding, qnames, None, _is_root=False)
        else:
            write("<" + tag)
            # If parsed with OrderedXMLTreeBuilder items will be an OrderedDict
            items = elem.items()
            empty = True
            if items or namespaces:
                empty = False
                if namespaces:
                    for v, k in sorted(namespaces.items(),
                                       key=lambda x: x[1]):  # sort on prefix
                        if k:
                            k = ":" + k
                        write(" xmlns%s=\"%s\"" % (
                            k.encode(encoding),
                            etree._escape_attrib(v, encoding)))
                # patch to not loop in lexical order no more
                for k, v in items:
                    if isinstance(k, etree.QName):
                        k = k.text
                    if isinstance(v, etree.QName):
                        v = qnames[v.text]
                    else:
                        v = etree._escape_attrib(v, encoding)
                    write(" %s=\"%s\"" % (qnames[k], v))

            if text or len(elem):
                write(">")
                if text:
                    write(etree._escape_cdata(text, encoding))
                for e in elem:
                    _sorted_serialize_xml(write, e, encoding, qnames, None, _is_root=False)
                write("</" + tag + ">")
            else:
                if empty:
                    write(EMPTY_ENDING_WHITESPACE + "/>")
                else:
                    write(ENDING_WHITESPACE + "/>")
    if elem.tail:
        write(etree._escape_cdata(elem.tail, encoding))
    if _is_root and END_OF_FILE:
        write(END_OF_FILE)


class OrderedXMLTreeBuilder(etree.XMLParser):
    """
    Order preserving ElementTree XMLTree Builder alternative.
    """
    def _start_list(self, tag, attrib_in):
        fixname = self._fixname
        tag = fixname(tag)
        attrib = OrderedDict()
        if attrib_in:
            for i in range(0, len(attrib_in), 2):
                attrib[fixname(attrib_in[i])] = self._fixtext(attrib_in[i + 1])
        return self._target.start(tag, attrib)


def _get_eof(file_path):
    """Look up characters of xml file before last '>'."""
    size = os.path.getsize(file_path)
    with open(file_path) as file_obj:
        file_obj.seek(size - 8)
        last_chars = file_obj.read(8)
    bracket_pos = last_chars.rfind('>')
    if bracket_pos == -1:
        return ''
    else:
        return last_chars[bracket_pos + 1:]


if __name__ == '__main__':
    import unittest
    import crypy.test.test_etree_ordered
    unittest.main(crypy.test.test_etree_ordered, verbosity=2)
