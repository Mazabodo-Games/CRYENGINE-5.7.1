# Copyright 2026 Mazabodo. Custom addition to CRYENGINE 5.7.1, shared with the CRYENGINE community.
# Anyone interested is welcome to use and improve it.

"""Read, explain, edit, arrange, preview and draw CRYENGINE 5.7.1 flow graphs as files.

Works on the files the editor writes:
  * UI Actions, modules and other standalone graphs: <Graph> XML files (Libs/UI/UIActions/*.xml, Libs/FlowgraphModules/*.xml).
  * Level layers (*.lyr) and prefab libraries (Prefabs/*.xml): the <FlowGraph> element inside an <Object>,
    picked with --entity NAME, --entity GUID or --entity PREFAB/NAME.

Commands
  list    <file>                                Graphs in the file.
  show    <file>                                Readable text: comment boxes, comments, nodes with inputs, links.
  render  <file> <out.png>                      Draws the graph to an image (needs Pillow).
  preview <file> <out.html>                     Self contained page: pan with drag, zoom with wheel, hover for port values.
  diff    <before> <after> <out>                Before/after side by side. <out> ending .png or .html writes that one,
                                                otherwise both <out>.png and <out>.html. Prints a change summary.
  apply   <file> <edits.json> [--out FILE] [--create] [--preview FILE.html|.png]
                                                Applies edits. --preview writes the before/after diff and leaves <file> alone.
  arrange <file> [--nodes 1,2,3] [--out FILE] [--preview FILE.html|.png]
                                                Left to right layout that follows the links. Only --nodes move when given.
  new     <file.xml> [--group NAME]             Writes an empty standalone graph.
  check   <file>                                Validates ids, black boxes, comment boxes, links, classes and port names.
  bridge  <command> [name=value ...] --project DIR [--timeout SECONDS] [--args JSON | --args-file FILE]
                                                Runs a command in the editor that has the project open. Commands:
                                                ping, list_graphs [type], export_graph graph path,
                                                import_graph graph path [allow_drop], save_graph graph,
                                                create_graph type name [group global ports], set_module_ports name ports,
                                                open_graph graph, export_node_catalog path, list_objects [filter limit],
                                                describe_object object, add_object type class [name pos], save_level.

Options
  --entity SEL    Graph to use in a layer or prefab library.
  --catalog JSON  Node catalog exported by the editor. Default: node_catalog.json next to this file.
  --layers DIR    Level layers folder, so EntityGUID references are shown with the entity names.
  --backup DIR    Where a file is copied before it is overwritten. Default: the FLOWGRAPH_AI_BACKUP environment
                  variable, else a folder in the system temp folder.

Edit file: {"ops": [ {"op": ...}, ... ]}. "id": "$name" on an add op names the new node for later ops.
  add_node    class, [id, pos [x,y], name, inputs {port: value}, entity "graph"|GUID|entity name]
  link        from [id, output], to [id, input], [enabled]
  unlink      from [id, output], to [id, input]
  remove_node id
  set_input   id, port, value
  move        id, pos [x,y]
  comment     text, [pos]
  comment_box text, [around [ids], padding, pos, size [w,h], color [r,g,b], text_size, filled, sort_priority]
  black_box   text, nodes [ids], [pos]
  set_graph   [description, group, enabled, multiplayer]
  arrange     [nodes [ids]]
"""

import argparse
import datetime
import html
import json
import math
import os
import re
import shutil
import sys
import tempfile
import time
import xml.etree.ElementTree as ET
import xml.parsers.expat

HERE = os.path.dirname(os.path.abspath(__file__))
DEFAULT_CATALOG = os.path.join(HERE, "node_catalog.json")
BACKUP_VARIABLE = "FLOWGRAPH_AI_BACKUP"
EDITOR_ONLY_CLASSES = {"_comment", "_commentbox", "_blackbox"}
COMMENT_BOX_TITLE_HEIGHT = 37.15387  # NodeSize.Height - ResizeBorder.Height in the files the editor saves.
GRID = 18  # The editor snaps moved nodes to this grid, so arranged positions stay where they were written.

# Node geometry in graph units. Kept on the generous side of the editor's painter so that a layout without
# overlaps here has no overlaps in the editor either.
NODE_HEADER = 22
NODE_ROW = 17
NODE_PAD = 9


def default_backup():
    return os.environ.get(BACKUP_VARIABLE) or os.path.join(tempfile.gettempdir(), "flowgraph_ai_backups")


def write_atomic(path, data):
    # A crash or full disk must not leave half a level layer behind.
    temp = path + ".fgtool.tmp"
    with open(temp, "wb") as f:
        f.write(data)
    os.replace(temp, path)


# ----------------------------------------------------------------------------------------------------------------------
# Loading and writing
# ----------------------------------------------------------------------------------------------------------------------

class XmlDocument:
    """An XML file parsed so that every element remembers which bytes it came from."""

    def __init__(self, path):
        self.path = path
        with open(path, "rb") as f:
            self.data = f.read()
        try:
            self._parse(None)
            self.encoding = "utf-8"
        except xml.parsers.expat.ExpatError as error:
            # Older files can hold 8 bit characters without declaring it.
            try:
                self.data.decode("utf-8")
                raise SystemExit("%s is not well formed XML: %s" % (path, error))
            except UnicodeDecodeError:
                self._parse("iso-8859-1")
                self.encoding = "iso-8859-1"
        self.newline = "\r\n" if b"\r\n" in self.data else "\n"

    def _parse(self, encoding):
        builder = ET.TreeBuilder(insert_comments=True)
        parser = xml.parsers.expat.ParserCreate(encoding)
        parser.ordered_attributes = True
        self.spans, self.parents, stack = {}, {}, []

        def tag_end(start):
            quote = None
            for i in range(start, len(self.data)):
                c = self.data[i]
                if quote:
                    if c == quote:
                        quote = None
                elif c in (34, 39):
                    quote = c
                elif c == 62:
                    return i + 1
            return len(self.data)

        def start_element(tag, attributes):
            element = builder.start(tag, dict(zip(attributes[0::2], attributes[1::2])))
            begin = parser.CurrentByteIndex
            head = tag_end(begin)
            self.spans[element] = [begin, head, head]
            if stack:
                self.parents[element] = stack[-1]
            stack.append(element)

        def end_element(tag):
            element = builder.end(tag)
            stack.pop()
            span = self.spans[element]
            if self.data[span[1] - 2:span[1]] != b"/>":
                span[2] = tag_end(parser.CurrentByteIndex)

        parser.StartElementHandler = start_element
        parser.EndElementHandler = end_element
        parser.CharacterDataHandler = builder.data
        parser.CommentHandler = builder.comment
        parser.Parse(self.data, True)
        self.root = builder.close()


def canonical(element):
    return (element.tag, tuple(element.attrib.items()), (element.text or "").strip(), tuple(canonical(c) for c in element))


def escape_attribute(value):
    for a, b in (("&", "&amp;"), ("<", "&lt;"), (">", "&gt;"), ('"', "&quot;"), ("'", "&apos;"),
                 ("\r", "&#13;"), ("\n", "&#10;"), ("\t", "&#9;")):
        value = value.replace(a, b)
    return value


class GraphFile:
    """A graph element plus what is needed to write it back to its file."""

    def __init__(self, path, entity=None, create=False):
        self.path = path
        self.entity = entity
        self.document = XmlDocument(path)
        root = self.document.root
        self.owner = None  # <Object> element that holds the graph in layers and prefab libraries
        self.created = False
        if root.tag in ("Graph", "FlowGraph"):
            self.graph = root
            self.kind = "graph file"
        else:
            if not entity:
                raise SystemExit("%s holds several graphs: pass --entity NAME (see 'list')." % os.path.basename(path))
            self.owner = self._find_owner(entity)
            self.entity = self.owner.get("Name")
            self.kind = "entity graph of %s" % self.entity
            graph = self.owner.find("FlowGraph")
            if graph is None:
                if not create:
                    raise SystemExit("Entity '%s' has no flow graph: pass --create to make one." % entity)
                graph = ET.Element("FlowGraph", {"Description": "", "Group": "", "enabled": "1", "MultiPlayer": "ClientServer"})
                ET.SubElement(graph, "Nodes")
                ET.SubElement(graph, "Edges")
                ET.SubElement(graph, "GraphTokens")
                self.created = True
            self.graph = graph
        self.original = {element: canonical(element) for element in self.graph.iter()}
        for tag in ("Nodes", "Edges"):
            if self.graph.find(tag) is None:
                self.graph.append(ET.Element(tag))

    def _find_owner(self, selector):
        prefab_name, _, object_name = selector.rpartition("/")
        guid = selector.strip("{}").lower()
        matches, with_graph = [], []
        for obj in self.document.root.iter("Object"):
            prefab = prefab_of(self.document, obj)
            if not (obj.get("Id", "").strip("{}").lower() == guid or obj.get("Name") == selector
                    or (prefab_name and prefab == prefab_name and obj.get("Name") == object_name)):
                continue
            matches.append(obj)
            if obj.find("FlowGraph") is not None:
                with_graph.append(obj)
        matches = with_graph or matches
        if not matches:
            raise SystemExit("Entity '%s' not found in %s" % (selector, self.path))
        if len(matches) > 1:
            names = ["%s (%s)" % ("/".join(filter(None, (prefab_of(self.document, o), o.get("Name")))), o.get("Id")) for o in matches]
            raise SystemExit("Entity '%s' is ambiguous, use one of: %s" % (selector, ", ".join(names)))
        return matches[0]

    @property
    def nodes_el(self):
        return self.graph.find("Nodes")

    @property
    def edges_el(self):
        return self.graph.find("Edges")

    def nodes(self):
        return list(self.nodes_el.findall("Node"))

    def edges(self):
        return list(self.edges_el.findall("Edge"))

    def node_by_id(self, node_id):
        for node in self.nodes():
            if node.get("Id") == str(node_id):
                return node
        return None

    def next_id(self):
        ids = [int(n.get("Id")) for n in self.nodes() if (n.get("Id") or "").isdigit()]
        return (max(ids) + 1) if ids else 1

    # --------------------------------------------------------------------------------------------------------------
    def _write(self, element, level):
        """Bytes of an element. Anything unchanged is copied from the file, so edits show up as small diffs."""
        doc = self.document
        span = doc.spans.get(element)
        if span and self.original.get(element) == canonical(element):
            return doc.data[span[0]:span[2]]
        if element.tag is ET.Comment:
            return ("<!--%s-->" % element.text).encode(doc.encoding, "xmlcharrefreplace")
        newline = doc.newline.encode("ascii")
        children = list(element)
        text = (element.text or "") if (element.text or "").strip() else ""
        head = None
        if span and self.original.get(element, (None, None))[1] == tuple(element.attrib.items()):
            head = doc.data[span[0]:span[1]]
            if head.endswith(b"/>"):
                head = None
        if head is None:
            attributes = "".join(' %s="%s"' % (k, escape_attribute(v)) for k, v in element.attrib.items())
            if not children and not text:
                return ("<%s%s%s>" % (element.tag, attributes, "/" if attributes else " /")).encode(doc.encoding, "xmlcharrefreplace")
            head = ("<%s%s>" % (element.tag, attributes)).encode(doc.encoding, "xmlcharrefreplace")
        out = [head]
        if text:
            out.append(html.escape(text, quote=False).encode(doc.encoding, "xmlcharrefreplace"))
        for child in children:
            out.append(newline + b" " * (level + 1) + self._write(child, level + 1))
        if children:
            out.append(newline + b" " * level)
        out.append(("</%s>" % element.tag).encode(doc.encoding))
        return b"".join(out)

    def _indent_of(self, offset):
        start = self.document.data.rfind(b"\n", 0, offset) + 1
        line = self.document.data[start:offset]
        return len(line) if not line.strip() else 0

    def bytes(self):
        """The whole file with only the graph element replaced."""
        doc = self.document
        data = doc.data
        if not self.created:
            begin, _, end = doc.spans[self.graph]
            if self.original[self.graph] == canonical(self.graph):
                return data
            return data[:begin] + self._write(self.graph, self._indent_of(begin)) + data[end:]
        begin, head, end = doc.spans[self.owner]
        if data[head - 2:head] == b"/>":
            raise SystemExit("Entity object is self closing; open it in the editor once to create the graph.")
        close = data.rfind(b"</", begin, end)
        indent = self._indent_of(begin)
        newline = doc.newline.encode("ascii")
        at = data.rfind(b"\n", 0, close) + 1
        if data[at:close].strip():
            at = close
        block = b" " * (indent + 1) + self._write(self.graph, indent + 1) + newline
        return data[:at] + block + data[at:]

    def save(self, out_path=None):
        out_path = out_path or self.path
        write_atomic(out_path, self.bytes())
        return out_path


def prefab_of(document, element):
    while element is not None:
        if element.tag == "Prefab":
            return element.get("Name")
        element = document.parents.get(element)
    return None


def list_graphs(path):
    document = XmlDocument(path)
    rows = []
    for obj in document.root.iter("Object"):
        fg = obj.find("FlowGraph")
        if fg is not None:
            nodes = fg.find("Nodes")
            edges = fg.find("Edges")
            rows.append((prefab_of(document, obj), obj.get("Name"), obj.get("EntityClass") or obj.get("Type"), obj.get("Id"),
                         fg.get("Group", ""), len(nodes) if nodes is not None else 0, len(edges) if edges is not None else 0))
    return rows


def load_entity_names(source):
    """GUID -> (name, class) from a layers folder or from one file."""
    names = {}
    paths = []
    if source and os.path.isdir(source):
        for folder, _, files in os.walk(source):
            paths += [os.path.join(folder, f) for f in files if f.lower().endswith(".lyr")]
    elif source and os.path.isfile(source):
        paths = [source]
    for path in paths:
        try:
            root = ET.parse(path).getroot()
        except (ET.ParseError, OSError):
            continue
        for obj in root.iter("Object"):
            if obj.get("Id"):
                names[obj.get("Id").strip("{}").lower()] = (obj.get("Name"), obj.get("EntityClass") or obj.get("Type"))
    return names


# ----------------------------------------------------------------------------------------------------------------------
# Catalog
# ----------------------------------------------------------------------------------------------------------------------

class Catalog:
    def __init__(self, path):
        self.classes = {}
        self.path = path if path and os.path.isfile(path) else None
        if self.path:
            with open(self.path, "r", encoding="utf-8", errors="replace") as f:
                data = json.load(f)
            for node in data.get("nodes", []):
                self.classes[node["class"]] = node

    def __bool__(self):
        return bool(self.classes)

    def get(self, cls):
        return self.classes.get(cls)

    def has_class(self, cls):
        return cls in EDITOR_ONLY_CLASSES or not self.classes or cls in self.classes

    def input_names(self, cls):
        node = self.classes.get(cls)
        return [p["name"] for p in node["inputs"]] if node else None

    def output_names(self, cls):
        node = self.classes.get(cls)
        return [p["name"] for p in node["outputs"]] if node else None


def port_matches(name, names):
    if names is None:
        return True
    low = (name or "").lower()
    return any(n.lower() == low for n in names)


# ----------------------------------------------------------------------------------------------------------------------
# Geometry
# ----------------------------------------------------------------------------------------------------------------------

def parse_pos(node):
    try:
        x, y = node.get("pos", "0,0,0").split(",")[:2]
        return float(x), float(y)
    except ValueError:
        return 0.0, 0.0


def number(value, fallback=0.0):
    try:
        return float(value)
    except (TypeError, ValueError):
        return fallback


def comment_box_rect(node):
    x, y = parse_pos(node)
    border = node.find("ResizeBorder")
    size = node.find("NodeSize")
    w = number(border.get("Width")) if border is not None else 0.0
    h = number(size.get("Height")) if size is not None else (number(border.get("Height")) + COMMENT_BOX_TITLE_HEIGHT if border is not None else 0.0)
    return x, y, w, h


def box_title_height(node):
    # Larger comment box fonts make a taller title strip, so each box keeps the one it was saved with.
    border = node.find("ResizeBorder")
    size = node.find("NodeSize")
    if border is None or size is None:
        return COMMENT_BOX_TITLE_HEIGHT
    height = number(size.get("Height")) - number(border.get("Height"))
    return height if height > 0 else COMMENT_BOX_TITLE_HEIGHT


def label(node):
    return (node.get("Name") or "").replace("_", " ")


def text_width(text, scale=1.0):
    total = 0.0
    for c in text:
        if c in "ilIjtf.,:;'|!()[] ":
            total += 4.4
        elif c in "mwMW@%":
            total += 11.5
        elif c.isupper() or c.isdigit() or c in "=_#+<>":
            total += 8.2
        elif ord(c) > 0x2E80:
            total += 13.0
        else:
            total += 7.0
    return total * scale


class NodeShape:
    """What a node shows and how much room it takes."""

    def __init__(self, node, catalog, entity_names, used_in=(), used_out=()):
        self.node = node
        self.id = node.get("Id")
        self.cls = node.get("Class", "")
        self.x, self.y = parse_pos(node)
        self.ins, self.outs, self.entity = [], [], None
        if self.cls == "_commentbox":
            _, _, self.w, self.h = comment_box_rect(node)
            self.title_h = box_title_height(node)
            self.title = "[%s] %s" % (self.id, label(node))
            return
        if self.cls == "_comment":
            self.title = "[%s] %s" % (self.id, label(node))
            self.w, self.h = text_width(self.title, 1.3) + 16, 24
            return
        if self.cls == "_blackbox":
            self.title = "[%s] BlackBox: %s" % (self.id, label(node))
            self.w, self.h = max(text_width(self.title, 1.1) + 20, 200), 30
            return
        info = catalog.get(self.cls) or {}
        values_el = node.find("Inputs")
        values = dict(values_el.attrib) if values_el is not None else {}
        lower = {k.lower(): v for k, v in values.items()}
        used_in_low = {p.lower() for p in used_in}
        ports = list(info.get("inputs", []))
        known = {p["name"].lower() for p in ports}
        for name in list(values) + list(used_in):
            if name.lower() not in known:
                known.add(name.lower())
                ports.append({"name": name})
        widest_in = 0.0
        for port in ports:
            name = port["name"]
            shown = port.get("label") or name
            stored = lower.get(name.lower())
            value = stored
            if value is None and port.get("type") not in (None, "Any", "Void"):
                value = port.get("default", "")
            connected = name.lower() in used_in_low
            text = shown if connected or value in (None, "") else "%s=%s" % (shown, value)
            # The editor also prints the value behind a connected port, so it counts for the width.
            widest_in = max(widest_in, text_width(text if not connected or value in (None, "") else "%s(%s)" % (shown, value)))
            self.ins.append(dict(name=name, text=text, value=value, type=port.get("type", "?"),
                                 description=port.get("description", ""), default=port.get("default", "")))
        ports = list(info.get("outputs", []))
        known = {p["name"].lower() for p in ports}
        for name in used_out:
            if name.lower() not in known:
                known.add(name.lower())
                ports.append({"name": name})
        for port in ports:
            self.outs.append(dict(name=port["name"], text=port.get("label") or port["name"], type=port.get("type", "?"),
                                  description=port.get("description", "")))
        title = "%s (%s)" % (label(node), self.cls) if node.get("Name") else self.cls
        self.title = "%s  %s" % (self.id, title)
        if node.get("GraphEntity") is not None:
            self.entity = "<Graph Entity>" if node.get("GraphEntity") == "0" else "<Graph Entity 2>"
        elif node.get("EntityGUID"):
            name = entity_names.get(node.get("EntityGUID").strip("{}").lower())
            self.entity = name[0] if name else node.get("EntityGUID")
        elif info.get("targets_entity"):
            self.entity = "<no entity>"
        widest_out = max([text_width(p["text"]) for p in self.outs] or [0.0])
        self.w = max(text_width(self.title, 1.1) + 30, text_width(self.entity or "") + 30, widest_in + widest_out + 40, 130)
        self.w = math.ceil(min(self.w, 1600))
        unknown_rows = 2 if catalog and not info else 0
        rows = max(len(self.ins), len(self.outs)) + unknown_rows
        self.h = NODE_HEADER + (NODE_ROW if self.entity else 0) + rows * NODE_ROW + NODE_PAD

    def port_y(self, name, is_input):
        ports = self.ins if is_input else self.outs
        index = next((i for i, p in enumerate(ports) if p["name"].lower() == (name or "").lower()), 0)
        return NODE_HEADER + (NODE_ROW if self.entity else 0) + index * NODE_ROW + NODE_ROW / 2

    @property
    def rect(self):
        return self.x, self.y, self.w, self.h


def build_shapes(gf, catalog, entity_names):
    used_in, used_out = {}, {}
    for e in gf.edges():
        used_out.setdefault(e.get("nodeOut"), []).append(e.get("portOut") or "")
        used_in.setdefault(e.get("nodeIn"), []).append(e.get("portIn") or "")
    return {n.get("Id"): NodeShape(n, catalog, entity_names, used_in.get(n.get("Id"), ()), used_out.get(n.get("Id"), ()))
            for n in gf.nodes()}


def rects_overlap(a, b):
    return a[0] < b[0] + b[2] - 0.5 and b[0] < a[0] + a[2] - 0.5 and a[1] < b[1] + b[3] - 0.5 and b[1] < a[1] + a[3] - 0.5


def inner_rect(box):
    return box.x, box.y + box.title_h, box.w, box.h - box.title_h


def rect_inside(rect, outer):
    return (rect[0] >= outer[0] - 0.5 and rect[1] >= outer[1] - 0.5 and rect[0] + rect[2] <= outer[0] + outer[2] + 0.5
            and rect[1] + rect[3] <= outer[1] + outer[3] + 0.5)


def box_structure(shapes):
    """(parent box of every node or None, node ids that sit in several unrelated boxes). Membership is by position."""
    boxes = [s for s in shapes.values() if s.cls == "_commentbox"]
    parents, shared = {}, []
    for s in shapes.values():
        holders = [b for b in boxes if b is not s and b.x <= s.x <= b.x + b.w and b.y <= s.y <= b.y + b.h
                   and (s.cls != "_commentbox" or (b.w * b.h, int(b.id)) > (s.w * s.h, int(s.id)))]
        holders.sort(key=lambda b: (b.w * b.h, int(b.id)))
        parents[s.id] = holders[0].id if holders else None
        if len(holders) > 1 and any(not (o.x <= holders[0].x <= o.x + o.w and o.y <= holders[0].y <= o.y + o.h) for o in holders[1:]):
            shared.append(s.id)
    return parents, shared


def comment_anchors(shapes):
    """comment id -> id of the node written right under it, which is the node the comment talks about."""
    anchors = {}
    logic = [s for s in shapes.values() if s.cls not in EDITOR_ONLY_CLASSES]
    for c in shapes.values():
        if c.cls != "_comment":
            continue
        below = [(n.y - c.y, abs(n.x - c.x), int(n.id), n.id) for n in logic
                 if n.x < c.x + c.w and c.x < n.x + n.w and -10 <= n.y - c.y <= 90]
        if below:
            anchors[c.id] = min(below)[3]
    return anchors


def ancestors(parents, node_id):
    out = []
    node_id = parents.get(node_id)
    while node_id is not None and node_id not in out:
        out.append(node_id)
        node_id = parents.get(node_id)
    return out


def layout_problems(shapes, parents, ids=None):
    """Overlaps and comment box containment, computed from the rectangles. With ids, only pairs that involve them."""
    problems = []
    nodes = [s for s in shapes.values() if s.cls != "_commentbox"]
    boxes = [s for s in shapes.values() if s.cls == "_commentbox"]

    def wanted(*pair):
        return ids is None or any(p in ids for p in pair)

    ordered = sorted(nodes, key=lambda s: s.x)
    for i, a in enumerate(ordered):
        for b in ordered[i + 1:]:
            if b.x >= a.x + a.w:
                break
            if wanted(a.id, b.id) and rects_overlap(a.rect, b.rect):
                problems.append("nodes %s and %s overlap" % (a.id, b.id))
    for box in boxes:
        for s in nodes:
            chain = ancestors(parents, s.id)
            if box.id in chain:
                if wanted(s.id, box.id) and not rect_inside(s.rect, inner_rect(box)):
                    problems.append("node %s is not fully inside comment box %s" % (s.id, box.id))
            elif wanted(s.id, box.id) and rects_overlap(s.rect, box.rect):
                problems.append("comment box %s covers node %s, which is not its member" % (box.id, s.id))
    for i, a in enumerate(boxes):
        for b in boxes[i + 1:]:
            if a.id in ancestors(parents, b.id) or b.id in ancestors(parents, a.id):
                continue
            if wanted(a.id, b.id) and rects_overlap(a.rect, b.rect):
                problems.append("comment boxes %s and %s overlap" % (a.id, b.id))
    return problems


# ----------------------------------------------------------------------------------------------------------------------
# Layout
# ----------------------------------------------------------------------------------------------------------------------

COLUMN_GAP = GRID * 6
ROW_GAP = GRID * 2
BOX_PAD = GRID * 2


def snap_up(value):
    return int(math.ceil(value / GRID - 1e-6)) * GRID


def snap(value):
    return int(math.floor(value / GRID + 0.5)) * GRID


class Item:
    """A block the layout places as one: a node with its comments, or a comment box with its contents."""

    def __init__(self, x, y):
        self.x, self.y = x, y  # original position, used to keep the reading order the author had
        self.w = self.h = 0
        self.parts = {}        # node id -> offset inside the item
        self.box = None        # (comment box id, width, height) when the item is a comment box


def isotonic(desired, weights):
    blocks = []
    for d, w in zip(desired, weights):
        blocks.append([d * w, w, 1])
        while len(blocks) > 1 and blocks[-2][0] / blocks[-2][1] > blocks[-1][0] / blocks[-1][1]:
            s, ws, n = blocks.pop()
            blocks[-1][0] += s
            blocks[-1][1] += ws
            blocks[-1][2] += n
    out = []
    for s, w, n in blocks:
        out += [s / w] * n
    return out


def layer_component(members, links, items):
    """Positions (top left, from 0,0) for one connected group of items. links: (from, to, y offset out, y offset in)."""
    order = sorted(members, key=lambda i: (items[i].x, items[i].y, i))
    successors = {i: [] for i in members}
    for a, b, _, _ in links:
        successors[a].append(b)
    # Links that close a loop are ignored for the column assignment, so event chains still read left to right.
    state, back = {}, set()
    for start in order:
        if start in state:
            continue
        stack = [(start, iter(successors[start]))]
        state[start] = 1
        while stack:
            node, it = stack[-1]
            nxt = next(it, None)
            if nxt is None:
                state[node] = 2
                stack.pop()
            elif state.get(nxt) == 1:
                back.add((node, nxt))
            elif nxt not in state:
                state[nxt] = 1
                stack.append((nxt, iter(successors[nxt])))
    forward = [(a, b, oa, ob) for a, b, oa, ob in links if (a, b) not in back and a != b]
    preds, succs = {i: set() for i in members}, {i: set() for i in members}
    for a, b, _, _ in forward:
        preds[b].add(a)
        succs[a].add(b)
    waiting = {i: len(preds[i]) for i in members}
    queue = [i for i in order if not waiting[i]]
    layer = {i: 0 for i in members}
    for node in queue:
        for nxt in succs[node]:
            layer[nxt] = max(layer[nxt], layer[node] + 1)
            waiting[nxt] -= 1
            if not waiting[nxt]:
                queue.append(nxt)
    for node in reversed(queue):
        if not preds[node] and succs[node]:
            layer[node] = min(layer[s] for s in succs[node]) - 1

    # Long links get placeholders in the columns they cross, so ordering keeps room for them.
    height = {i: items[i].h for i in members}
    width = {i: items[i].w for i in members}
    rank_y = {i: items[i].y for i in members}
    segments = []
    for n, (a, b, oa, ob) in enumerate(forward):
        previous, offset = a, oa
        for step in range(layer[a] + 1, layer[b]):
            dummy = ("dummy", n, step)
            layer[dummy], height[dummy], width[dummy] = step, GRID, 0
            rank_y[dummy] = items[a].y
            segments.append((previous, dummy, offset, GRID / 2))
            previous, offset = dummy, GRID / 2
        segments.append((previous, b, offset, ob))
    columns = [[] for _ in range(max(layer.values()) + 1)]
    for node in sorted(layer, key=lambda i: (rank_y[i], str(i))):
        columns[layer[node]].append(node)
    near = {i: [] for i in layer}  # neighbor, its port offset, own port offset
    for a, b, oa, ob in segments:
        near[a].append((b, ob, oa))
        near[b].append((a, oa, ob))

    for sweep in range(8):
        forward_pass = sweep % 2 == 0
        indices = range(1, len(columns)) if forward_pass else range(len(columns) - 2, -1, -1)
        for c in indices:
            side = c - 1 if forward_pass else c + 1
            place = {node: k for k, node in enumerate(columns[side])}
            here = {node: k for k, node in enumerate(columns[c])}

            def barycenter(node):
                values = [place[m] + min(offset / max(height[m], 1), 0.99) for m, offset, _ in near[node] if m in place]
                return sum(values) / len(values) if values else here[node]

            columns[c].sort(key=barycenter)

    size = {i: snap_up(height[i]) for i in layer}
    y = {}
    for column in columns:
        at = 0
        for node in column:
            y[node] = at
            at += size[node] + ROW_GAP
    for sweep in range(12):
        forward_pass = sweep % 2 == 0
        indices = range(len(columns)) if forward_pass else range(len(columns) - 1, -1, -1)
        for c in indices:
            desired, weights, offsets, total = [], [], [], 0
            for node in columns[c]:
                wanted = [y[m] + theirs - mine for m, theirs, mine in near[node]
                          if (layer[m] < c) == forward_pass or sweep > 7]
                weights.append(len(wanted) or 0.01)
                desired.append((sum(wanted) / len(wanted) if wanted else y[node]) - total)
                offsets.append(total)
                total += size[node] + ROW_GAP
            for node, value, offset in zip(columns[c], isotonic(desired, weights), offsets):
                y[node] = snap(value) + offset

    positions, x = {}, 0
    top = min(y[i] for i in members)
    for column in columns:
        widest = 0
        for node in column:
            if node in members:
                positions[node] = (x, y[node] - top)
                widest = max(widest, width[node])
        x += snap_up(widest) + COLUMN_GAP
    return positions


def layout_items(items, links):
    """Lays out sibling items and returns (positions, width, height)."""
    if not items:
        return {}, 0, 0
    group = {i: i for i in items}

    def find(i):
        while group[i] != i:
            group[i] = group[group[i]]
            i = group[i]
        return i

    for a, b, _, _ in links:
        group[find(a)] = find(b)
    components = {}
    for i in items:
        components.setdefault(find(i), set()).add(i)
    placed = []
    for members in components.values():
        positions = layer_component(members, [l for l in links if l[0] in members], items)
        w = max(positions[i][0] + items[i].w for i in members)
        h = max(positions[i][1] + items[i].h for i in members)
        key = (min(items[i].y for i in members), min(items[i].x for i in members))
        placed.append((key, snap_up(w), snap_up(h), positions))
    placed.sort(key=lambda p: p[0])
    # Unrelated groups are packed in rows, which keeps the graph from turning into one very tall strip.
    area = sum((p[1] + COLUMN_GAP) * (p[2] + ROW_GAP) for p in placed)
    limit = max(max(p[1] for p in placed), math.sqrt(area * 1.8))
    result, x, y, row, total_w = {}, 0, 0, 0, 0
    for _, w, h, positions in placed:
        if x and x + w > limit:
            x, y, row = 0, y + row + ROW_GAP * 2, 0
        for i, (px, py) in positions.items():
            result[i] = (x + px, y + py)
        total_w = max(total_w, x + w)
        x += w + COLUMN_GAP
        row = max(row, h)
    return result, total_w, y + row


class Layout:
    def __init__(self, shapes, edges, parents, selected, anchors):
        self.anchors = anchors
        self.shapes = shapes
        self.edges = edges
        self.parents = parents
        self.selected = selected  # node ids that may move

    def container(self, box_id, members):
        """Items for the direct children of one container, keyed by a node id."""
        items = {}
        shapes = self.shapes
        boxes = [m for m in members if shapes[m].cls == "_commentbox"]
        for box in boxes:
            inner = [m for m in self.selected if self.parents.get(m) == box]
            if not inner:
                continue
            contents, w, h = self.run(box, inner)
            shape = shapes[box]
            item = Item(shape.x, shape.y)
            title = snap_up(shape.title_h + 12)  # keeps members on the grid below the title strip
            font_scale = max(1.0, shape.title_h / COMMENT_BOX_TITLE_HEIGHT)
            box_w = snap_up(max(w + BOX_PAD * 2, text_width(shape.title, 1.45 * font_scale) + BOX_PAD))
            box_h = snap_up(title + h + BOX_PAD * 2)
            item.w, item.h = box_w, box_h
            item.box = (box, box_w, box_h)
            item.parts = {m: (x + BOX_PAD, y + title + BOX_PAD) for m, (x, y) in contents.items()}
            item.parts[box] = (0, 0)
            items[box] = item

        rest = [m for m in members if m not in items]
        logic = [m for m in rest if shapes[m].cls not in EDITOR_ONLY_CLASSES]
        attached = {}
        for m in rest:
            shape = shapes[m]
            target = None
            if shape.cls == "_blackbox":
                children = shape.node.find("BlackBoxChildren")
                target = next((v for v in (children.attrib.values() if children is not None else []) if v in logic), None)
            elif self.anchors.get(m) in logic:
                target = self.anchors[m]
            elif shape.cls == "_comment" and logic:
                # A comment explains the node next to it, so the two move as one block.
                def distance(n):
                    other = shapes[n]
                    dx = max(other.x - (shape.x + shape.w), shape.x - (other.x + other.w), 0)
                    dy = max(other.y - (shape.y + shape.h), shape.y - (other.y + other.h), 0)
                    return math.hypot(dx, dy), int(n)

                nearest = min(logic, key=distance)
                target = nearest if distance(nearest)[0] < 250 else None
            if target:
                attached.setdefault(target, []).append(m)
        taken = {m for group in attached.values() for m in group}
        for m in rest:
            if m in taken:
                continue
            shape = shapes[m]
            if shape.cls == "_commentbox":
                item = Item(shape.x, shape.y)
                item.w, item.h = snap_up(shape.w), snap_up(shape.h)
                item.parts = {m: (0, 0)}
            else:
                item = Item(shape.x, shape.y)
                at = 0
                for extra in sorted(attached.get(m, []), key=lambda n: (shapes[n].y, int(n))):
                    item.parts[extra] = (0, at)
                    at += snap_up(shapes[extra].h + 4)
                    item.w = max(item.w, shapes[extra].w)
                item.parts[m] = (0, at)
                item.w = max(item.w, shape.w)
                item.h = at + shape.h
            items[m] = item
        return items

    def run(self, box_id, members):
        items = self.container(box_id, members)
        owner = {node: key for key, item in items.items() for node in item.parts}
        links = []
        for e in self.edges:
            a, b = e.get("nodeOut"), e.get("nodeIn")
            if a not in owner or b not in owner or owner[a] == owner[b]:
                continue
            ka, kb = owner[a], owner[b]
            oa = items[ka].parts[a][1] + self.shapes[a].port_y(e.get("portOut"), False)
            ob = items[kb].parts[b][1] + self.shapes[b].port_y(e.get("portIn"), True)
            links.append((ka, kb, oa, ob))
        positions, w, h = layout_items(items, links)
        contents = {}
        for key, (x, y) in positions.items():
            for node, (dx, dy) in items[key].parts.items():
                contents[node] = (x + dx, y + dy)
            if items[key].box:
                box, bw, bh = items[key].box
                self.sizes[box] = (bw, bh)
        return contents, w, h


def set_pos(node, x, y):
    parts = node.get("pos", "0,0,0").split(",")
    z = parts[2] if len(parts) > 2 else "0"
    node.set("pos", "%s,%s,%s" % (fmt(float(x)), fmt(float(y)), z))


def set_box_size(node, w, h):
    title = box_title_height(node)
    border = node.find("ResizeBorder")
    size = node.find("NodeSize")
    if border is None:
        border = ET.SubElement(node, "ResizeBorder", {"X": "0", "Y": "0"})
    if size is None:
        size = ET.SubElement(node, "NodeSize")
    border.set("Width", fmt(float(w)))
    border.set("Height", fmt(float(h - title)))
    size.set("Width", fmt(float(w)))
    size.set("Height", fmt(float(h)))


def arrange(gf, catalog, entity_names, only=None):
    """Moves nodes into a left to right layout. Returns (log lines, warnings)."""
    shapes = build_shapes(gf, catalog, entity_names)
    if not shapes:
        return ["nothing to arrange"], []
    parents, shared = box_structure(shapes)
    warnings = ["node %s was in several unrelated comment boxes; it stays with the smallest one" % n for n in shared]
    # A comment follows the node under it, even when its own corner happened to fall in another comment box.
    anchors = comment_anchors(shapes)
    for comment, node in anchors.items():
        if parents[comment] != parents[node] and (only is None or (comment in only and node in only)):
            warnings.append("comment %s stays with node %s, so its comment box is now %s" % (comment, node, parents[node] or "none"))
            parents[comment] = parents[node]
    if only is None:
        selected = set(shapes)
    else:
        missing = [n for n in only if n not in shapes]
        if missing:
            raise SystemExit("arrange: no node %s" % ", ".join(missing))
        selected = set(only)
        # Naming a comment box means arranging what is inside it.
        selected |= {n for n in shapes if selected & set(ancestors(parents, n))}

    layout = Layout(shapes, gf.edges(), parents, selected, anchors)
    layout.sizes = {}
    roots = [n for n in selected if parents.get(n) not in selected]
    roots.sort(key=int)
    contents, _, _ = layout.run(None, roots)

    # With a subset, rounding only right and down keeps the surrounding comment boxes from shifting.
    rounding = snap if only is None else snap_up
    origin_x = rounding(min(shapes[n].x for n in selected))
    origin_y = rounding(min(shapes[n].y for n in selected))
    before = {n: (s.x, s.y, s.w, s.h) for n, s in shapes.items()}
    for node, (x, y) in contents.items():
        shapes[node].x, shapes[node].y = origin_x + x, origin_y + y
    for box, (w, h) in layout.sizes.items():
        shapes[box].w, shapes[box].h = w, h

    if only is not None:
        # Nodes that were not named stay put, so the arranged block is pushed down until it is clear of them.
        holders = set()
        for n in selected:
            holders |= set(ancestors(parents, n)) - selected
        obstacles = [s for n, s in shapes.items() if n not in selected and n not in holders]
        moved = [shapes[n] for n in selected]
        for _ in range(200):
            push = 0
            for a in moved:
                for b in obstacles:
                    if rects_overlap(a.rect, b.rect):
                        push = max(push, b.y + b.h + ROW_GAP - a.y)
            if not push:
                break
            for a in moved:
                a.y += snap_up(push)
        # Boxes around the moved nodes grow to keep them; they never shrink, their other members did not move.
        for box in sorted(holders, key=lambda b: len(ancestors(parents, b)), reverse=True):
            inside = [shapes[n] for n in selected | holders if parents.get(n) == box]
            if not inside:
                continue
            s = shapes[box]
            left = min(s.x, min(i.x for i in inside) - BOX_PAD)
            top = min(s.y, min(i.y for i in inside) - s.title_h - BOX_PAD)
            right = max(s.x + s.w, max(i.x + i.w for i in inside) + BOX_PAD)
            bottom = max(s.y + s.h, max(i.y + i.h for i in inside) + BOX_PAD)
            s.x, s.y, s.w, s.h = left, top, right - left, bottom - top

    changed = 0
    for n, s in shapes.items():
        if before[n] == (s.x, s.y, s.w, s.h):
            continue
        changed += 1
        set_pos(s.node, s.x, s.y)
        if s.cls == "_commentbox" and (before[n][2], before[n][3]) != (s.w, s.h):
            set_box_size(s.node, s.w, s.h)

    fresh = build_shapes(gf, catalog, entity_names)
    problems = layout_problems(fresh, parents, None if only is None else selected)
    if problems and only is None:
        raise SystemExit("arrange could not produce a clean layout, nothing written:\n  " + "\n  ".join(problems[:30]))
    warnings += problems
    pairs = sum(1 for p in problems if "overlap" in p)
    log = ["arranged %d node(s), %d moved or resized" % (len(selected), changed),
           "layout check: %d node rectangle(s), %d comment box(es), %d overlap(s), %d other problem(s)" % (
               sum(1 for s in fresh.values() if s.cls != "_commentbox"),
               sum(1 for s in fresh.values() if s.cls == "_commentbox"), pairs, len(problems) - pairs)]
    return log, warnings


# ----------------------------------------------------------------------------------------------------------------------
# Reading
# ----------------------------------------------------------------------------------------------------------------------

def describe_node(node, entity_names):
    cls = node.get("Class")
    parts = ["[%s] %s" % (node.get("Id"), cls)]
    if node.get("Name") and cls not in EDITOR_ONLY_CLASSES:
        parts.append('name="%s"' % node.get("Name"))
    x, y = parse_pos(node)
    parts.append("@(%g,%g)" % (x, y))
    if node.get("GraphEntity") is not None:
        parts.append("entity=<graph entity%s>" % ("" if node.get("GraphEntity") == "0" else " 2"))
    elif node.get("EntityGUID"):
        name = entity_names.get(node.get("EntityGUID").strip("{}").lower())
        parts.append("entity=%s" % ("%s (%s)" % (name[0], name[1]) if name else node.get("EntityGUID")))
    inputs = node.find("Inputs")
    if inputs is not None and inputs.attrib:
        parts.append("inputs: " + ", ".join('%s=%s' % (k, json.dumps(v, ensure_ascii=False)) for k, v in inputs.attrib.items()))
    return "  ".join(parts)


def show(gf, catalog, entity_names, out):
    g = gf.graph
    nodes = gf.nodes()
    edges = gf.edges()
    out.write("Graph: %s (%s)  group=%s  nodes=%d  links=%d\n" % (os.path.basename(gf.path), gf.kind, json.dumps(g.get("Group", "")),
                                                                 len(nodes), len(edges)))
    boxes = [n for n in nodes if n.get("Class") == "_commentbox"]
    comments = [n for n in nodes if n.get("Class") == "_comment"]
    blackboxes = [n for n in nodes if n.get("Class") == "_blackbox"]
    logic = [n for n in nodes if n.get("Class") not in EDITOR_ONLY_CLASSES]

    def inside(box, node):
        bx, by, bw, bh = comment_box_rect(box)
        x, y = parse_pos(node)
        return bx <= x <= bx + bw and by <= y <= by + bh

    if boxes:
        out.write("\nComment boxes (nodes listed by position inside the box):\n")
        for box in sorted(boxes, key=lambda b: parse_pos(b)[::-1]):
            bx, by, bw, bh = comment_box_rect(box)
            members = [n.get("Id") for n in logic + comments if inside(box, n)]
            out.write('  [%s] "%s"  at (%g,%g) size %gx%g  nodes: %s\n' % (box.get("Id"), label(box), bx, by, bw, bh, ", ".join(members) or "-"))
    if comments:
        out.write("\nComments:\n")
        for c in comments:
            x, y = parse_pos(c)
            out.write('  [%s] "%s" at (%g,%g)\n' % (c.get("Id"), label(c), x, y))
    if blackboxes:
        out.write("\nBlack boxes:\n")
        for b in blackboxes:
            kids = b.find("BlackBoxChildren")
            ids = list(kids.attrib.values()) if kids is not None else []
            out.write('  [%s] "%s" holds: %s\n' % (b.get("Id"), label(b), ", ".join(ids) or "-"))
    out.write("\nNodes (top to bottom, left to right):\n")
    for n in sorted(logic, key=lambda n: (parse_pos(n)[1], parse_pos(n)[0])):
        out.write("  " + describe_node(n, entity_names) + "\n")
        if catalog and catalog.get(n.get("Class")) is None and not n.get("Class", "").startswith("entity:"):
            out.write("      ! class not in catalog\n")
    by_id = {n.get("Id"): n for n in nodes}
    out.write("\nLinks (from.output -> to.input):\n")
    for e in sorted(edges, key=lambda e: (int(e.get("nodeOut", 0)), int(e.get("nodeIn", 0)))):
        src = by_id.get(e.get("nodeOut"))
        dst = by_id.get(e.get("nodeIn"))
        out.write("  %s:%s.%s -> %s:%s.%s%s\n" % (
            e.get("nodeOut"), src.get("Class").split(":")[-1] if src is not None else "?", e.get("portOut"),
            e.get("nodeIn"), dst.get("Class").split(":")[-1] if dst is not None else "?", e.get("portIn"),
            "" if e.get("enabled", "1") == "1" else "  (disabled)"))


def validate(gf, catalog, known_classes=()):
    """Problems the editor plugin would reject, plus unknown port names. Classes already in the graph stay allowed."""
    problems = []
    ids = set()
    box_children = []
    for n in gf.nodes():
        nid = n.get("Id")
        if not (nid or "").isdigit():
            problems.append("node with a missing or non numeric Id (%s)" % n.get("Class"))
            continue
        if int(nid) in ids:
            problems.append("duplicate node id %s" % nid)
        ids.add(int(nid))
        cls = n.get("Class")
        if cls == "_commentbox" and n.find("ResizeBorder") is None:
            problems.append("comment box %s has no ResizeBorder (the editor crashes loading it)" % nid)
        children = n.find("BlackBoxChildren")
        if children is not None:
            box_children.append((int(nid), list(children.attrib.values())))
        if not catalog.has_class(cls):
            if cls not in known_classes:
                problems.append("node %s: unknown class %s" % (nid, cls))
            continue
        names = catalog.input_names(cls)
        inputs = n.find("Inputs")
        if inputs is not None and names is not None:
            for k in inputs.attrib:
                if not port_matches(k, names):
                    problems.append("node %s (%s): unknown input %s" % (nid, cls, k))
    for box, children in box_children:
        for value in children:
            if not value.isdigit() or int(value) not in ids or int(value) >= box:
                problems.append("black box %d: child %s must exist and have a smaller Id than the box" % (box, value))
    by_id = {n.get("Id"): n for n in gf.nodes()}
    for e in gf.edges():
        src, dst = by_id.get(e.get("nodeOut")), by_id.get(e.get("nodeIn"))
        if src is None or dst is None:
            problems.append("link %s.%s -> %s.%s points to a missing node" % (e.get("nodeOut"), e.get("portOut"), e.get("nodeIn"), e.get("portIn")))
            continue
        if not port_matches(e.get("portOut"), catalog.output_names(src.get("Class"))):
            problems.append("link from %s: %s has no output %s" % (e.get("nodeOut"), src.get("Class"), e.get("portOut")))
        if not port_matches(e.get("portIn"), catalog.input_names(dst.get("Class"))):
            problems.append("link to %s: %s has no input %s" % (e.get("nodeIn"), dst.get("Class"), e.get("portIn")))
    return problems


def check(gf, catalog, out):
    if not catalog:
        out.write("  ! no catalog loaded: only structure was checked\n")
    problems = validate(gf, catalog)
    for p in problems:
        out.write("  ! " + p + "\n")
    out.write("check: %d problem(s)\n" % len(problems))
    return problems


# ----------------------------------------------------------------------------------------------------------------------
# Editing
# ----------------------------------------------------------------------------------------------------------------------

def fmt(v):
    if isinstance(v, bool):
        return "1" if v else "0"
    if isinstance(v, float):
        return ("%f" % v).rstrip("0").rstrip(".")
    if isinstance(v, (list, tuple)):
        return ",".join(fmt(x) for x in v)
    return str(v)


def comment_name(text):
    # The editor stores spaces as underscores and draws them back as spaces.
    return str(text).replace(" ", "_")


class Editor:
    def __init__(self, gf, catalog, entity_names):
        self.gf = gf
        self.catalog = catalog
        self.entity_names = entity_names
        self.entity_by_name = {v[0]: k for k, v in entity_names.items()}
        self.aliases = {}
        self.log = []
        self.warnings = []

    def resolve(self, ref):
        if isinstance(ref, str) and ref.startswith("$"):
            if ref not in self.aliases:
                raise SystemExit("Unknown alias %s (define it with \"id\": \"%s\" on an add op)" % (ref, ref))
            return self.aliases[ref]
        return str(ref)

    def require(self, ref, op):
        nid = self.resolve(ref)
        node = self.gf.node_by_id(nid)
        if node is None:
            raise SystemExit("%s: node %s does not exist" % (op, nid))
        return nid, node

    def new_node(self, op, cls, attrs=None):
        nid = self.gf.next_id()
        if "id" in op and isinstance(op["id"], str) and op["id"].startswith("$"):
            self.aliases[op["id"]] = str(nid)
        elif "id" in op:
            nid = int(op["id"])
            if self.gf.node_by_id(nid) is not None:
                raise SystemExit("Node id %s already exists" % nid)
        pos = op.get("pos", [0, 0])
        node = ET.Element("Node", {"Id": str(nid)})
        if op.get("name") is not None:
            node.set("Name", comment_name(op["name"]))
        node.set("Class", cls)
        node.set("pos", "%s,%s,0" % (fmt(float(pos[0])), fmt(float(pos[1]))))
        node.set("flags", "0")
        for k, v in (attrs or {}).items():
            node.set(k, v)
        self.gf.nodes_el.append(node)
        return node

    def op_add_node(self, op):
        cls = op["class"]
        if not self.catalog.has_class(cls) and not cls.startswith("entity:"):
            raise SystemExit("Unknown node class %s (not in the catalog)" % cls)
        attrs = {}
        entity = op.get("entity")
        if entity is not None:
            if entity in ("graph", "self", 0):
                attrs["GraphEntity"] = "0"
            elif isinstance(entity, str) and re.fullmatch(r"\{?[0-9a-fA-F-]{36}\}?", entity):
                # Prefab libraries write GUIDs in braces, level layers without.
                owner = self.gf.owner
                braces = owner is not None and owner.get("Id", "").startswith("{")
                attrs["EntityGUID"] = "{%s}" % entity.strip("{}") if braces else entity.strip("{}")
            else:
                guid = self.entity_by_name.get(entity)
                if not guid:
                    raise SystemExit("Entity '%s' not found in --layers" % entity)
                attrs["EntityGUID"] = guid
        node = self.new_node(op, cls, attrs)
        inputs = ET.SubElement(node, "Inputs")
        names = self.catalog.input_names(cls)
        if names is not None:
            # Start from the catalog defaults so the editor sees the same values a node placed by hand gets.
            for port in self.catalog.get(cls)["inputs"]:
                if port["type"] not in ("Any", "Void") or port.get("default"):
                    inputs.set(port["name"], port.get("default", ""))
        for k, v in (op.get("inputs") or {}).items():
            if not port_matches(k, names):
                raise SystemExit("%s has no input %s (inputs: %s)" % (cls, k, ", ".join(names)))
            inputs.set(next((n for n in names if n.lower() == k.lower()), k) if names else k, fmt(v))
        self.log.append("added node %s %s" % (node.get("Id"), cls))
        return node

    def op_link(self, op):
        out_id, src = self.require(op["from"][0], "link")
        in_id, dst = self.require(op["to"][0], "link")
        out_port, in_port = op["from"][1], op["to"][1]
        outs = self.catalog.output_names(src.get("Class"))
        ins = self.catalog.input_names(dst.get("Class"))
        if not port_matches(out_port, outs):
            raise SystemExit("%s has no output %s (outputs: %s)" % (src.get("Class"), out_port, ", ".join(outs)))
        if not port_matches(in_port, ins):
            raise SystemExit("%s has no input %s (inputs: %s)" % (dst.get("Class"), in_port, ", ".join(ins)))
        if outs:
            out_port = next(n for n in outs if n.lower() == out_port.lower())
        if ins:
            in_port = next(n for n in ins if n.lower() == in_port.lower())
        ET.SubElement(self.gf.edges_el, "Edge", {"nodeIn": in_id, "nodeOut": out_id, "portIn": in_port, "portOut": out_port,
                                                 "enabled": "0" if op.get("enabled") is False else "1"})
        self.log.append("linked %s.%s -> %s.%s" % (out_id, out_port, in_id, in_port))

    def op_unlink(self, op):
        out_id, out_port = self.resolve(op["from"][0]), op["from"][1]
        in_id, in_port = self.resolve(op["to"][0]), op["to"][1]
        wanted = (out_id, out_port.lower(), in_id, in_port.lower())
        removed = 0
        for e in self.gf.edges():
            if edge_key(e) == wanted:
                self.gf.edges_el.remove(e)
                removed += 1
        if not removed:
            raise SystemExit("unlink: no link %s.%s -> %s.%s" % (out_id, out_port, in_id, in_port))
        self.log.append("removed link %s.%s -> %s.%s" % (out_id, out_port, in_id, in_port))

    def op_remove_node(self, op):
        nid, node = self.require(op["id"], "remove_node")
        self.gf.nodes_el.remove(node)
        for e in self.gf.edges():
            if nid in (e.get("nodeIn"), e.get("nodeOut")):
                self.gf.edges_el.remove(e)
        for other in self.gf.nodes():
            children = other.find("BlackBoxChildren")
            if children is not None and nid in children.attrib.values():
                kept = [v for v in children.attrib.values() if v != nid]
                children.attrib.clear()
                for i, value in enumerate(kept):
                    children.set("NodeId%d" % i, value)
        self.log.append("removed node %s and its links" % nid)

    def op_set_input(self, op):
        nid, node = self.require(op["id"], "set_input")
        names = self.catalog.input_names(node.get("Class"))
        if not port_matches(op["port"], names):
            raise SystemExit("%s has no input %s (inputs: %s)" % (node.get("Class"), op["port"], ", ".join(names)))
        inputs = node.find("Inputs")
        if inputs is None:
            inputs = ET.SubElement(node, "Inputs")
        # Reuse the stored spelling so a port never appears twice with different case.
        port = next((k for k in inputs.attrib if k.lower() == op["port"].lower()), None)
        port = port or next((n for n in names or [] if n.lower() == op["port"].lower()), op["port"])
        inputs.set(port, fmt(op["value"]))
        self.log.append("set %s.%s = %s" % (nid, port, fmt(op["value"])))

    def op_move(self, op):
        nid, node = self.require(op["id"], "move")
        set_pos(node, float(op["pos"][0]), float(op["pos"][1]))
        self.log.append("moved %s" % nid)

    def op_comment(self, op):
        node = self.new_node(dict(op, name=op["text"]), "_comment")
        self.log.append("added comment %s" % node.get("Id"))

    def bounds_of(self, refs, padding):
        shapes = build_shapes(self.gf, self.catalog, self.entity_names)
        chosen = [shapes[self.require(ref, "bounds")[0]] for ref in refs]
        return (min(s.x for s in chosen) - padding, min(s.y for s in chosen) - padding - COMMENT_BOX_TITLE_HEIGHT,
                max(s.x + s.w for s in chosen) + padding, max(s.y + s.h for s in chosen) + padding)

    def op_comment_box(self, op):
        if op.get("around"):
            x0, y0, x1, y1 = self.bounds_of(op["around"], float(op.get("padding", 40)))
            pos, size = [x0, y0], [x1 - x0, y1 - y0 - COMMENT_BOX_TITLE_HEIGHT]
        else:
            pos, size = op.get("pos", [0, 0]), op.get("size", [400, 200])
        node = self.new_node(dict(op, name=op["text"], pos=pos), "_commentbox")
        color = op.get("color", [0.27451, 0.352941, 0.705882])
        ET.SubElement(node, "Inputs", {"TextSize": fmt(op.get("text_size", 1)), "Color": fmt([float(c) for c in color]),
                                       "DisplayFilled": fmt(op.get("filled", True)), "DisplayBox": "1",
                                       "SortPriority": fmt(op.get("sort_priority", 16))})
        w, h = float(size[0]), float(size[1])
        ET.SubElement(node, "ResizeBorder", {"X": "0", "Y": "0", "Width": fmt(w), "Height": fmt(h)})
        ET.SubElement(node, "NodeSize", {"Width": fmt(w), "Height": fmt(h + COMMENT_BOX_TITLE_HEIGHT)})
        self.log.append("added comment box %s" % node.get("Id"))

    def op_black_box(self, op):
        ids = [self.require(r, "black_box")[0] for r in op.get("nodes", [])]
        pos = op.get("pos")
        if pos is None and ids:
            x0, y0, _, _ = self.bounds_of(ids, 40)
            pos = [x0, y0]
        node = self.new_node(dict(op, name=op["text"], pos=pos or [0, 0]), "_blackbox")
        kids = ET.SubElement(node, "BlackBoxChildren")
        for i, nid in enumerate(ids):
            kids.set("NodeId%d" % i, nid)
        self.log.append("added black box %s holding %s" % (node.get("Id"), ", ".join(ids)))

    def op_set_graph(self, op):
        for k in ("Description", "Group", "enabled", "MultiPlayer"):
            if k.lower() in op:
                self.gf.graph.set(k, fmt(op[k.lower()]))
        self.log.append("set graph attributes")

    def op_arrange(self, op):
        only = [self.resolve(r) for r in op["nodes"]] if op.get("nodes") else None
        log, warnings = arrange(self.gf, self.catalog, self.entity_names, only)
        self.log += log
        self.warnings += warnings

    def apply(self, edits):
        ops = edits["ops"] if isinstance(edits, dict) else edits
        for op in ops:
            handler = getattr(self, "op_" + str(op.get("op")), None)
            if handler is None:
                raise SystemExit("Unknown op %s" % op.get("op"))
            try:
                handler(op)
            except KeyError as missing:
                raise SystemExit("op %s needs %s" % (op.get("op"), missing))
        return self.log


# ----------------------------------------------------------------------------------------------------------------------
# Difference
# ----------------------------------------------------------------------------------------------------------------------

def edge_key(e):
    return e.get("nodeOut"), (e.get("portOut") or "").lower(), e.get("nodeIn"), (e.get("portIn") or "").lower()


def node_facts(node):
    """Everything about a node except where it is."""
    facts = {k: v for k, v in node.attrib.items() if k not in ("Id", "pos")}
    for child in node:
        for k, v in child.attrib.items():
            facts["%s.%s" % (child.tag, k)] = v
    return facts


class Difference:
    def __init__(self, before, after):
        old = {n.get("Id"): n for n in before.nodes()}
        new = {n.get("Id"): n for n in after.nodes()}
        self.added = sorted(set(new) - set(old), key=str)
        self.removed = sorted(set(old) - set(new), key=str)
        self.changed, self.moved = {}, {}
        for nid in sorted(set(old) & set(new), key=str):
            a, b = node_facts(old[nid]), node_facts(new[nid])
            details = ["%s: %s -> %s" % (k.replace("Inputs.", "input "), json.dumps(a.get(k), ensure_ascii=False),
                                        json.dumps(b.get(k), ensure_ascii=False))
                       for k in list(a) + [k for k in b if k not in a] if a.get(k) != b.get(k)]
            if details:
                self.changed[nid] = details
            (x0, y0), (x1, y1) = parse_pos(old[nid]), parse_pos(new[nid])
            if abs(x0 - x1) > 0.5 or abs(y0 - y1) > 0.5:
                self.moved[nid] = ((x0, y0), (x1, y1))
        old_edges = {edge_key(e): e for e in before.edges()}
        new_edges = {edge_key(e): e for e in after.edges()}
        self.edges_added = [new_edges[k] for k in new_edges if k not in old_edges]
        self.edges_removed = [old_edges[k] for k in old_edges if k not in new_edges]
        self.edges_changed = [new_edges[k] for k in new_edges
                              if k in old_edges and old_edges[k].get("enabled", "1") != new_edges[k].get("enabled", "1")]
        keys = list(before.graph.attrib) + [k for k in after.graph.attrib if k not in before.graph.attrib]
        self.graph = ["graph %s: %s -> %s" % (k, json.dumps(before.graph.get(k)), json.dumps(after.graph.get(k)))
                      for k in keys if before.graph.get(k) != after.graph.get(k)]
        self.old, self.new = old, new

    def statuses(self, side):
        nodes, edges = {}, {}
        for nid in (self.removed if side == "before" else self.added):
            nodes.setdefault(nid, []).append("removed" if side == "before" else "added")
        for nid in self.changed:
            nodes.setdefault(nid, []).append("changed")
        for nid in self.moved:
            nodes.setdefault(nid, []).append("moved")
        for e in (self.edges_removed if side == "before" else self.edges_added):
            edges[edge_key(e)] = "removed" if side == "before" else "added"
        for e in self.edges_changed:
            edges[edge_key(e)] = "changed"
        return nodes, edges

    def summary(self):
        lines = ["changes: nodes +%d -%d ~%d, moved %d, links +%d -%d ~%d" % (
            len(self.added), len(self.removed), len(self.changed), len(self.moved),
            len(self.edges_added), len(self.edges_removed), len(self.edges_changed))]

        def name(node):
            return "[%s] %s%s" % (node.get("Id"), node.get("Class"),
                                  ' "%s"' % label(node) if node.get("Class") in EDITOR_ONLY_CLASSES else "")

        lines += self.graph
        lines += ["+ node " + name(self.new[n]) for n in self.added]
        lines += ["- node " + name(self.old[n]) for n in self.removed]
        lines += ["~ node %s: %s" % (name(self.new[n]), "; ".join(d)) for n, d in self.changed.items()]
        for mark, group in (("+", self.edges_added), ("-", self.edges_removed), ("~", self.edges_changed)):
            lines += ["%s link %s.%s -> %s.%s%s" % (mark, e.get("nodeOut"), e.get("portOut"), e.get("nodeIn"), e.get("portIn"),
                                                    "" if mark != "~" else " enabled=" + e.get("enabled", "1")) for e in group]
        if len(self.moved) > 12:
            lines.append("moved: " + ", ".join(self.moved))
        else:
            lines += ["moved [%s] (%g,%g) -> (%g,%g)" % ((n,) + a + b) for n, (a, b) in self.moved.items()]
        return lines


# ----------------------------------------------------------------------------------------------------------------------
# Drawing
# ----------------------------------------------------------------------------------------------------------------------

STATUS_COLORS = {"added": (60, 220, 90), "removed": (240, 70, 70), "changed": (255, 165, 30), "moved": (80, 170, 255)}
BACKGROUND = (58, 58, 58)


class Scene:
    """Drawing primitives in graph units, shared by the PNG and the HTML output."""

    def __init__(self, gf, catalog, entity_names, node_status=None, edge_status=None):
        self.boxes, self.lines, self.rects, self.texts = [], [], [], []
        shapes = build_shapes(gf, catalog, entity_names)
        node_status = node_status or {}
        edge_status = edge_status or {}

        for s in sorted((s for s in shapes.values() if s.cls == "_commentbox"), key=lambda s: -s.w * s.h):
            inputs = s.node.find("Inputs")
            try:
                color = tuple(int(float(c) * 255) for c in inputs.get("Color").split(",")[:3])
            except (AttributeError, ValueError):
                color = (69, 89, 178)
            fill = tuple(int(c * 0.45 + 58 * 0.55) for c in color)
            self.boxes.append((s.rect, fill, color, None))
            self.boxes.append(((s.x, s.y, s.w, s.title_h), color, None, None))
            self.text(s.x + 8, s.y + 8, s.title, s.w - 16, "big", (255, 255, 255))
            self.outline(s.rect, node_status.get(s.id))

        for e in gf.edges():
            a, b = shapes.get(e.get("nodeOut")), shapes.get(e.get("nodeIn"))
            if a is None or b is None:
                continue
            start = (a.x + a.w, a.y + a.port_y(e.get("portOut"), False))
            end = (b.x, b.y + b.port_y(e.get("portIn"), True))
            status = edge_status.get(edge_key(e))
            color = STATUS_COLORS[status] if status else ((225, 225, 225) if e.get("enabled", "1") == "1" else (125, 125, 125))
            tip = "%s.%s -> %s.%s%s" % (a.id, e.get("portOut"), b.id, e.get("portIn"),
                                        "" if e.get("enabled", "1") == "1" else " (disabled)")
            self.lines.append((start, end, color, 3 if status else 1.6, tip))

        for s in shapes.values():
            if s.cls == "_commentbox":
                continue
            if s.cls == "_comment":
                self.text(s.x + 4, s.y + 2, s.title, s.w, "big", (255, 230, 120))
            elif s.cls == "_blackbox":
                children = s.node.find("BlackBoxChildren")
                tip = "holds: " + ", ".join(children.attrib.values()) if children is not None else ""
                self.rects.append((s.rect, (10, 10, 10), (200, 200, 200), tip))
                self.text(s.x + 8, s.y + 7, s.title, s.w - 12, "bold", (255, 255, 255))
            else:
                self.rects.append((s.rect, (84, 84, 88), (18, 18, 18), None))
                self.rects.append(((s.x, s.y, s.w, NODE_HEADER - 2), (46, 110, 160), None, self.node_tip(s, catalog)))
                self.text(s.x + 6, s.y + 3, s.title, s.w - 10, "bold", (255, 255, 255))
                y = s.y + NODE_HEADER
                if s.entity:
                    self.rects.append(((s.x, y - 1, s.w, NODE_ROW), (50, 80, 100), None, "entity: " + s.entity))
                    self.text(s.x + 10, y + 1, s.entity, s.w - 16, "normal", (255, 255, 255))
                    y += NODE_ROW
                widest_out = max([text_width(p["text"]) for p in s.outs] or [0])
                for i, p in enumerate(s.ins):
                    tip = "%s (%s input of %s)\nvalue: %s\ndefault: %s\n%s" % (
                        p["name"], p["type"], s.id, "-" if p["value"] is None else p["value"], p["default"], p["description"])
                    self.text(s.x + 12, y + i * NODE_ROW + 1, p["text"], s.w - widest_out - 34, "normal", (220, 220, 220), tip)
                    self.rects.append(((s.x + 3, y + i * NODE_ROW + 6, 5, 5), (210, 210, 210), None, tip))
                for i, p in enumerate(s.outs):
                    tip = "%s (%s output of %s)\n%s" % (p["name"], p["type"], s.id, p["description"])
                    self.text(s.x + s.w - 12, y + i * NODE_ROW + 1, p["text"], s.w / 2, "normal", (170, 232, 170), tip, right=True)
                    self.rects.append(((s.x + s.w - 8, y + i * NODE_ROW + 6, 5, 5), (170, 232, 170), None, tip))
            self.outline(s.rect, node_status.get(s.id))

        rects = [s.rect for s in shapes.values()]
        if rects:
            self.bounds = (min(r[0] for r in rects) - 40, min(r[1] for r in rects) - 40,
                           max(r[0] + r[2] for r in rects) + 40, max(r[1] + r[3] for r in rects) + 40)
        else:
            self.bounds = (0, 0, 400, 200)

    @staticmethod
    def node_tip(shape, catalog):
        info = catalog.get(shape.cls) or {}
        return "[%s] %s\n%s" % (shape.id, shape.cls, info.get("description", ""))

    def text(self, x, y, text, width, style, color, tip=None, right=False):
        self.texts.append((x, y, text, max(width, 20), style, color, tip, right))

    def outline(self, rect, statuses):
        x, y, w, h = rect
        for i, status in enumerate(statuses or []):
            grow = 4 + i * 5
            self.rects.append(((x - grow, y - grow, w + grow * 2, h + grow * 2), None, STATUS_COLORS[status], status))


def link_points(start, end):
    reach = max(40.0, abs(end[0] - start[0]) * 0.4)
    return start, (start[0] + reach, start[1]), (end[0] - reach, end[1]), end


FONT_SIZES = {"normal": 12.5, "bold": 13, "big": 17}


def fitted(text, width, measure):
    if measure(text) <= width:
        return text
    low, high = 0, len(text)
    while low < high:
        middle = (low + high + 1) // 2
        if measure(text[:middle] + "...") <= width:
            low = middle
        else:
            high = middle - 1
    return text[:low] + "..."


def draw_png(scene, max_size=10000, scale=None):
    try:
        from PIL import Image, ImageDraw, ImageFont
    except ImportError:
        raise SystemExit("PNG output needs Pillow: python -m pip install pillow")
    x0, y0, x1, y1 = scene.bounds
    if scale is None:
        scale = min(1.0, max_size / max(x1 - x0, y1 - y0, 1))
    fonts = {}
    for style, size in FONT_SIZES.items():
        pixels = max(5, int(round(size * scale)))
        try:
            fonts[style] = ImageFont.truetype("segoeui.ttf" if style == "normal" else "segoeuib.ttf", pixels)
        except OSError:
            fonts[style] = ImageFont.load_default(pixels)
    image = Image.new("RGB", (int((x1 - x0) * scale) + 1, int((y1 - y0) * scale) + 1), BACKGROUND)
    d = ImageDraw.Draw(image)

    def P(x, y):
        return (x - x0) * scale, (y - y0) * scale

    def box(rect, fill, outline, width):
        x, y, w, h = rect
        d.rectangle([P(x, y), P(x + max(w, 0), y + max(h, 0))], fill=fill, outline=outline, width=width)

    for rect, fill, outline, _ in scene.boxes:
        box(rect, fill, outline, max(1, int(round(2 * scale))))
    for start, end, color, width, _ in scene.lines:
        a, c1, c2, b = link_points(start, end)
        points = []
        for i in range(33):
            t = i / 32.0
            u = 1 - t
            points.append(P(*[u ** 3 * a[k] + 3 * u * u * t * c1[k] + 3 * u * t * t * c2[k] + t ** 3 * b[k] for k in (0, 1)]))
        d.line(points, fill=color, width=max(1, int(round(width * scale))), joint="curve")
    for rect, fill, outline, _ in scene.rects:
        box(rect, fill, outline, max(2, int(round(3 * scale))) if fill is None else 1)
    for x, y, text, width, style, color, _, right in scene.texts:
        font = fonts[style]
        text = fitted(text, width * scale, lambda t: d.textlength(t, font=font))
        px, py = P(x, y)
        if right:
            px -= d.textlength(text, font=font)
        d.text((px, py), text, fill=color, font=font)
    return image


def render_side_by_side(scenes, titles, path, max_size=7000):
    from PIL import Image, ImageDraw, ImageFont
    widest = max(max(s.bounds[2] - s.bounds[0], s.bounds[3] - s.bounds[1]) for s in scenes)
    scale = min(1.0, max_size / max(widest, 1))
    images = [draw_png(s, scale=scale) for s in scenes]
    header, gap = 64, 12
    total = Image.new("RGB", (max(sum(i.width for i in images) + gap, 900), max(i.height for i in images) + header), (25, 25, 25))
    d = ImageDraw.Draw(total)
    try:
        font = ImageFont.truetype("segoeuib.ttf", 22)
    except OSError:
        font = ImageFont.load_default(22)
    x = 0
    for image, title in zip(images, titles):
        total.paste(image, (x, header))
        d.text((x + 10, 4), title, fill=(255, 255, 255), font=font)
        x += image.width + gap
    x = 10
    for status, color in STATUS_COLORS.items():
        d.rectangle([x, 40, x + 18, 56], outline=color, width=4)
        d.text((x + 26, 34), status, fill=color, font=font)
        x += 140
    total.save(path)
    return total.size


def hex_color(color):
    return "none" if color is None else "#%02x%02x%02x" % color


def svg_of(scene, view):
    def esc(value):
        return html.escape(str(value), quote=True)

    def tip_attr(tip):
        return ' data-tip="%s"' % esc(tip) if tip else ""

    x0, y0, x1, y1 = view
    out = ['<svg viewBox="%g %g %g %g" xmlns="http://www.w3.org/2000/svg">' % (x0, y0, x1 - x0, y1 - y0)]

    def rect(r, fill, outline, tip, width):
        out.append('<rect x="%g" y="%g" width="%g" height="%g" fill="%s" stroke="%s" stroke-width="%g"%s/>' % (
            r[0], r[1], max(r[2], 0), max(r[3], 0), hex_color(fill), hex_color(outline), width, tip_attr(tip)))

    for r, fill, outline, tip in scene.boxes:
        rect(r, fill, outline, tip, 2)
    for start, end, color, width, tip in scene.lines:
        a, c1, c2, b = link_points(start, end)
        out.append('<path d="M%g %gC%g %g %g %g %g %g" fill="none" stroke="%s" stroke-width="%g"%s/>' % (
            a + c1 + c2 + b + (hex_color(color), width, tip_attr(tip))))
    for r, fill, outline, tip in scene.rects:
        rect(r, fill, outline, tip, 3 if fill is None else 1)
    for x, y, text, width, style, color, tip, right in scene.texts:
        size = FONT_SIZES[style]
        shown = fitted(text, width, lambda t: text_width(t, size / 13.0))
        if shown != text and not tip:
            tip = text
        out.append('<text x="%g" y="%g" font-size="%g"%s%s fill="%s"%s>%s</text>' % (
            x, y + size * 0.95, size, ' font-weight="bold"' if style != "normal" else "",
            ' text-anchor="end"' if right else "", hex_color(color), tip_attr(tip), esc(shown)))
    out.append("</svg>")
    return "\n".join(out)


HTML_PAGE = """<!DOCTYPE html>
<html lang="en">
<head>
<meta charset="utf-8">
<title>%(title)s</title>
<style>
html, body { margin: 0; height: 100%%; background: #3a3a3a; color: #eee; font: 13px "Segoe UI", sans-serif; overflow: hidden; }
body { display: flex; flex-direction: column; }
header { padding: 6px 10px; background: #222; }
header span { margin-left: 14px; }
details pre { max-height: 30vh; overflow: auto; margin: 6px 0 0; }
main { flex: 1; display: flex; min-height: 0; gap: 3px; background: #191919; }
section { flex: 1; display: flex; flex-direction: column; min-width: 0; background: #3a3a3a; }
h2 { margin: 0; padding: 3px 10px; font-size: 14px; background: #2b2b2b; }
svg { flex: 1; min-height: 0; width: 100%%; cursor: grab; user-select: none; }
#tip { position: fixed; display: none; max-width: 480px; padding: 6px 9px; background: #111; border: 1px solid #888;
  white-space: pre-wrap; word-break: break-word; pointer-events: none; }
</style>
</head>
<body>
<header><b>%(title)s</b><span>drag to pan, wheel to zoom, hover for details, double click to reset</span>%(legend)s%(summary)s</header>
<main>%(panels)s</main>
<div id="tip"></div>
<script>
var views = Array.prototype.slice.call(document.querySelectorAll("main svg"));
var home = views[0].getAttribute("viewBox").split(" ").map(Number), box = home.slice(), drag = null;
function show() { views.forEach(function (v) { v.setAttribute("viewBox", box.join(" ")); }); }
function toGraph(svg, x, y) { var p = svg.createSVGPoint(); p.x = x; p.y = y; return p.matrixTransform(svg.getScreenCTM().inverse()); }
var tip = document.getElementById("tip");
views.forEach(function (svg) {
  svg.addEventListener("wheel", function (e) {
    e.preventDefault();
    var p = toGraph(svg, e.clientX, e.clientY), k = e.deltaY < 0 ? 0.85 : 1 / 0.85;
    box = [p.x - (p.x - box[0]) * k, p.y - (p.y - box[1]) * k, box[2] * k, box[3] * k];
    show();
  }, { passive: false });
  svg.addEventListener("pointerdown", function (e) { drag = { x: e.clientX, y: e.clientY }; svg.setPointerCapture(e.pointerId); });
  svg.addEventListener("pointerup", function () { drag = null; });
  svg.addEventListener("dblclick", function () { box = home.slice(); show(); });
  svg.addEventListener("pointermove", function (e) {
    if (drag) {
      var k = 1 / svg.getScreenCTM().a;
      box[0] -= (e.clientX - drag.x) * k; box[1] -= (e.clientY - drag.y) * k;
      drag = { x: e.clientX, y: e.clientY };
      tip.style.display = "none";
      show();
      return;
    }
    var hit = document.elementFromPoint(e.clientX, e.clientY);
    var text = hit && hit.getAttribute("data-tip");
    if (!text) { tip.style.display = "none"; return; }
    tip.textContent = text;
    tip.style.display = "block";
    tip.style.left = Math.min(e.clientX + 14, window.innerWidth - tip.offsetWidth - 6) + "px";
    tip.style.top = Math.min(e.clientY + 14, window.innerHeight - tip.offsetHeight - 6) + "px";
  });
  svg.addEventListener("pointerleave", function () { tip.style.display = "none"; });
});
</script>
</body>
</html>
"""


def write_html(path, title, scenes, titles, summary=None):
    view = (min(s.bounds[0] for s in scenes), min(s.bounds[1] for s in scenes),
            max(s.bounds[2] for s in scenes), max(s.bounds[3] for s in scenes))
    panels = "".join("<section>%s%s</section>" % ("<h2>%s</h2>" % html.escape(t) if t else "", svg_of(s, view))
                     for s, t in zip(scenes, titles))
    legend = extra = ""
    if summary:
        legend = "".join('<span style="color:%s">&#9633; %s</span>' % (hex_color(c), s) for s, c in STATUS_COLORS.items())
        extra = "<details><summary>%s</summary><pre>%s</pre></details>" % (html.escape(summary[0]), html.escape("\n".join(summary[1:])))
    page = HTML_PAGE % dict(title=html.escape(title), legend=legend, summary=extra, panels=panels)
    with open(path, "w", encoding="utf-8", errors="replace", newline="\n") as f:
        f.write(page)


def write_diff(before, after, catalog, entity_names, out):
    """Writes the before/after views named by out and returns the change summary."""
    difference = Difference(before, after)
    summary = difference.summary()
    scenes = [Scene(before, catalog, entity_names, *difference.statuses("before")),
              Scene(after, catalog, entity_names, *difference.statuses("after"))]
    lower = out.lower()
    targets = [out] if lower.endswith((".png", ".html", ".htm")) else [out + ".png", out + ".html"]
    for target in targets:
        if target.lower().endswith(".png"):
            render_side_by_side(scenes, ["Before", "After"], target)
        else:
            write_html(target, "Changes of " + os.path.basename(before.path), scenes, ["Before", "After"], summary)
        summary.append("wrote " + target)
    return summary


# ----------------------------------------------------------------------------------------------------------------------
# Editor bridge
# ----------------------------------------------------------------------------------------------------------------------

def bridge(project, command, arguments, timeout):
    """Sends one command to the editor plugin and returns its answer."""
    if os.path.isfile(project):
        project = os.path.dirname(os.path.abspath(project))
    if not os.path.isdir(project):
        raise SystemExit("bridge: project folder not found: %s" % project)
    root = os.path.join(os.path.abspath(project), "user", "flowgraph_ai")
    requests, responses = os.path.join(root, "requests"), os.path.join(root, "responses")
    os.makedirs(requests, exist_ok=True)
    name = "%d_%d.json" % (time.time_ns(), os.getpid())
    request, response = os.path.join(requests, name), os.path.join(responses, name)
    # The plugin only picks up *.json, so the rename makes the request appear complete.
    with open(request + ".tmp", "w", encoding="utf-8") as f:
        json.dump({"command": command, "args": arguments}, f)
    os.replace(request + ".tmp", request)
    deadline = time.monotonic() + timeout
    while True:
        if os.path.isfile(response):
            try:
                with open(response, "r", encoding="utf-8-sig") as f:
                    answer = json.load(f)
                os.remove(response)
                return answer
            except (OSError, ValueError):
                pass
        if time.monotonic() >= deadline:
            break
        time.sleep(0.1)
    try:
        # An unclaimed request is withdrawn, so an editor started later does not run a stale edit.
        os.remove(request)
    except OSError:
        raise SystemExit("bridge: the editor took '%s' but gave no answer within %g s; it may still be working on it. "
                         "Look for %s before sending it again." % (command, timeout, response))
    raise SystemExit("bridge: no editor answered within %g s. Open this project in Sandbox with the FlowGraph AI Control "
                     "plugin (CVar fg_ai_bridge 1), outside game mode and with no dialog open. Project: %s. "
                     "The request was withdrawn." % (timeout, os.path.abspath(project)))


def bridge_arguments(a):
    arguments = {}
    try:
        if a.args_file:
            with open(a.args_file, "r", encoding="utf-8-sig") as f:
                arguments = json.load(f)
        if a.args:
            arguments.update(json.loads(a.args))
    except ValueError as error:
        raise SystemExit("bridge: --args must be a JSON object (%s)" % error)
    if not isinstance(arguments, dict):
        raise SystemExit("bridge: arguments must be a JSON object")
    for pair in a.extra:
        key, separator, value = pair.partition("=")
        if not separator:
            raise SystemExit("bridge: expected name=value, got %s" % pair)
        try:
            arguments[key] = json.loads(value)
        except ValueError:
            arguments[key] = value
    # Names stay text even when they look like numbers.
    for key in ("graph", "name", "object", "filter", "class", "group", "type"):
        if key in arguments and not isinstance(arguments[key], str):
            arguments[key] = fmt(arguments[key])
    # The editor resolves relative paths against its own folder, not the caller's.
    if isinstance(arguments.get("path"), str):
        arguments["path"] = os.path.abspath(arguments["path"]).replace("\\", "/")
    return arguments


# ----------------------------------------------------------------------------------------------------------------------

def backup_file(path, folder):
    os.makedirs(folder, exist_ok=True)
    stamp = datetime.datetime.now().strftime("%Y%m%d-%H%M%S-%f")
    target = os.path.join(folder, "%s.%s.bak" % (os.path.basename(path), stamp))
    shutil.copy2(path, target)
    return target


def commit(gf, a):
    """Writes the graph to its file (with a backup) or to --out."""
    target = a.out or gf.path
    data = gf.bytes()
    if os.path.isfile(target) and os.path.samefile(target, gf.path):
        if data == gf.document.data:
            print("no change, %s left untouched" % target)
            return
        print("backup", backup_file(gf.path, a.backup))
    write_atomic(target, data)
    print("wrote", target)


def run(a):
    catalog = Catalog(a.catalog)
    if a.command == "bridge":
        if not a.file or not a.project:
            raise SystemExit("bridge needs a command name and --project DIR")
        extra = ([a.arg] if a.arg else []) + a.extra
        a.extra = extra
        answer = bridge(a.project, a.file, bridge_arguments(a), a.timeout)
        print(json.dumps(answer, indent=1, ensure_ascii=False))
        return 0 if answer.get("ok") else 1

    if not a.file:
        raise SystemExit("%s needs a file" % a.command)
    if a.command == "new":
        if os.path.exists(a.file):
            raise SystemExit("%s already exists" % a.file)
        with open(a.file, "w", encoding="utf-8", newline="") as f:
            f.write('<Graph Description="" Group="%s" enabled="1" MultiPlayer="ClientServer">\n <Nodes />\n <Edges />\n <GraphTokens />\n</Graph>\n'
                    % escape_attribute(a.group))
        print("created", a.file)
        return 0

    if a.command == "list":
        document = XmlDocument(a.file)
        if document.root.tag in ("Graph", "FlowGraph"):
            gf = GraphFile(a.file)
            print("%s group=%s nodes=%d links=%d" % (a.file, gf.graph.get("Group", ""), len(gf.nodes()), len(gf.edges())))
            return 0
        rows = list_graphs(a.file)
        for prefab, name, cls, guid, group, nodes, edges in rows:
            print("%sentity=%s class=%s guid=%s group=%s nodes=%d links=%d" % (
                "prefab=%s " % prefab if prefab else "", name, cls, guid, group, nodes, edges))
        if not rows:
            print("no flow graphs")
        return 0

    layers = a.layers or (os.path.dirname(os.path.abspath(a.file)) if a.file.lower().endswith(".lyr") else a.file)
    entity_names = load_entity_names(layers)

    if a.command == "diff":
        if not a.arg or not a.extra:
            raise SystemExit("diff needs <before> <after> <out>")
        before = GraphFile(a.file, a.entity, create=a.create)
        after = GraphFile(a.arg, a.entity, create=a.create)
        print("\n".join(write_diff(before, after, catalog, entity_names, a.extra[0])))
        return 0

    creating = a.command == "apply" and a.create
    gf = GraphFile(a.file, a.entity, create=creating)
    if a.command == "show":
        show(gf, catalog, entity_names, sys.stdout)
    elif a.command == "check":
        return 1 if check(gf, catalog, sys.stdout) else 0
    elif a.command == "render":
        if not a.arg:
            raise SystemExit("render needs an output .png")
        image = draw_png(Scene(gf, catalog, entity_names))
        image.save(a.arg)
        print("wrote %s (%dx%d)" % (a.arg, image.width, image.height))
    elif a.command == "preview":
        if not a.arg or not a.arg.lower().endswith((".html", ".htm")):
            raise SystemExit("preview needs an output .html")
        write_html(a.arg, "%s (%s)" % (os.path.basename(a.file), gf.kind), [Scene(gf, catalog, entity_names)], [""])
        print("wrote", a.arg)
    elif a.command in ("apply", "arrange"):
        if a.preview and not a.preview.lower().endswith((".html", ".htm", ".png")):
            raise SystemExit("--preview needs a .html or .png file")
        known = {n.get("Class") for n in gf.nodes()}
        old_problems = validate(gf, catalog, known)
        editor = Editor(gf, catalog, entity_names)
        if a.command == "apply":
            if not a.arg:
                raise SystemExit("apply needs an edits .json")
            with open(a.arg, "r", encoding="utf-8-sig") as f:
                edits = json.load(f)
            editor.apply(edits)
        else:
            only = [n.strip() for n in a.nodes.split(",") if n.strip()] if a.nodes else None
            editor.log, editor.warnings = arrange(gf, catalog, entity_names, only)
        # Only problems the edit introduced block it, so a graph that already has some can still be worked on.
        remaining = list(old_problems)
        problems = []
        for p in validate(gf, catalog, known):
            if p in remaining:
                remaining.remove(p)
            else:
                problems.append(p)
        if problems:
            raise SystemExit("Edits produce an invalid graph, nothing written:\n  " + "\n  ".join(problems))
        for line in editor.log:
            print(line)
        if a.command == "apply":
            touched = Difference(GraphFile(a.file, a.entity, create=creating), gf)
            ids = set(touched.added) | set(touched.moved)
            if ids and not any(line.startswith("arranged") for line in editor.log):
                shapes = build_shapes(gf, catalog, entity_names)
                parents, _ = box_structure(shapes)
                editor.warnings += [p for p in layout_problems(shapes, parents, ids) if p.startswith("nodes ")]
        for line in editor.warnings[:20]:
            print("warning:", line)
        if a.preview:
            before = GraphFile(a.file, a.entity, create=creating)
            print("\n".join(write_diff(before, gf, catalog, entity_names, a.preview)))
            print("preview only, %s was not modified" % a.file)
        else:
            commit(gf, a)
    return 0


def main(argv=None):
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("command", choices=["list", "show", "render", "preview", "diff", "apply", "arrange", "new", "check", "bridge"])
    ap.add_argument("file", nargs="?")
    ap.add_argument("arg", nargs="?")
    ap.add_argument("extra", nargs="*")
    ap.add_argument("--entity")
    ap.add_argument("--catalog", default=DEFAULT_CATALOG)
    ap.add_argument("--layers")
    ap.add_argument("--out")
    ap.add_argument("--create", action="store_true")
    ap.add_argument("--group", default="")
    ap.add_argument("--backup", default=None)
    ap.add_argument("--nodes")
    ap.add_argument("--preview")
    ap.add_argument("--project")
    ap.add_argument("--timeout", type=float, default=15.0)
    ap.add_argument("--args")
    ap.add_argument("--args-file")
    a = ap.parse_intermixed_args(argv)
    a.backup = a.backup or default_backup()
    for stream in (sys.stdout, sys.stderr):
        if hasattr(stream, "reconfigure"):
            stream.reconfigure(encoding="utf-8", errors="replace")
    try:
        return run(a)
    except (OSError, ValueError, xml.parsers.expat.ExpatError) as error:
        raise SystemExit("error: %s" % error)


if __name__ == "__main__":
    sys.exit(main())
