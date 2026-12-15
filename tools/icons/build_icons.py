"""Builds StarUI Injector's icon library: a SWF of icon classes for StarUI Inventory.

    python build_icons.py "<out>/StarUIInjectorSF Icons.swf"

Needs shapely. Each glyph in glyphs.GLYPHS becomes the class StarUIInjector.<Name>, a sprite holding
one white shape, extending StarUI's M8r.Starfield.Gfx.IconBaseAdapt as StarUI's own 64-unit icons
do. The plugin loads the library into the application domain of StarUI's icon library, where that
base class lives, so StarUI's FormTags.getIconByTag can build these icons like its own.
"""
import json
import os
import struct
import sys
import zlib

from shapely.geometry import Polygon, box
from shapely.geometry.polygon import orient

from glyphs import GLYPHS

PACKAGE = "StarUIInjector"
TWIPS = 20  # design units (StarUI's 64x64 grid) -> twips
BASE_CHAIN = [
    ("", "Object"), ("flash.events", "EventDispatcher"), ("flash.display", "DisplayObject"),
    ("flash.display", "InteractiveObject"), ("flash.display", "DisplayObjectContainer"), ("flash.display", "Sprite"),
    ("M8r.Starfield.Gfx", "SpriteExtended"), ("M8r.Starfield.Gfx", "IconBase"), ("M8r.Starfield.Gfx", "IconBaseAdapt"),
]


# ------------------------------------------------------------------ bits and numbers
class BitWriter:
    def __init__(self):
        self.bits = []

    def ub(self, n, v):
        for i in range(n - 1, -1, -1):
            self.bits.append((v >> i) & 1)

    def sb(self, n, v):
        self.ub(n, v & ((1 << n) - 1))

    def bytes(self):
        while len(self.bits) % 8:
            self.bits.append(0)
        out = bytearray()
        for i in range(0, len(self.bits), 8):
            b = 0
            for k in range(8):
                b = (b << 1) | self.bits[i + k]
            out.append(b)
        return bytes(out)


def nbits(*values):
    n = 1
    for v in values:
        while not (-(1 << (n - 1)) <= v < (1 << (n - 1))):
            n += 1
    return n


def rect(w, xmin, xmax, ymin, ymax):
    n = nbits(xmin, xmax, ymin, ymax)
    w.ub(5, n)
    for v in (xmin, xmax, ymin, ymax):
        w.sb(n, v)


def u30(v):
    out = bytearray()
    while True:
        b = v & 0x7F
        v >>= 7
        if v:
            out.append(b | 0x80)
        else:
            out.append(b)
            return bytes(out)


def tag(code, data):
    if len(data) >= 0x3F or code in (32, 39, 82):
        return struct.pack("<HI", (code << 6) | 0x3F, len(data)) + data
    return struct.pack("<H", (code << 6) | len(data)) + data


# ------------------------------------------------------------------ shapes
def polygons(geom):
    if isinstance(geom, Polygon):
        return [geom]
    return [g for g in geom.geoms if isinstance(g, Polygon)]


def rings(geom):
    """Rings in twips; outer rings and holes wound oppositely, all filled with fill style 0 (as StarUI's shapes)."""
    out = []
    for p in polygons(geom):
        p = orient(p, sign=-1.0)
        for ring in [p.exterior] + list(p.interiors):
            pts = [(round(x * TWIPS), round(y * TWIPS)) for x, y in ring.coords]
            clean = [pts[0]]
            for q in pts[1:]:
                if q != clean[-1]:
                    clean.append(q)
            if clean[-1] != clean[0]:
                clean.append(clean[0])
            if len(clean) >= 4:
                out.append(clean)
    return out


def define_shape3(shape_id, geom):
    rs = rings(geom)
    xs = [x for r in rs for x, _ in r]
    ys = [y for r in rs for _, y in r]
    w = BitWriter()
    rect(w, min(xs), max(xs), min(ys), max(ys))
    data = struct.pack("<H", shape_id) + w.bytes()
    data += bytes([1, 0x00, 255, 255, 255, 255]) + bytes([0])  # one solid white fill, no line styles
    w = BitWriter()
    w.ub(4, 1)
    w.ub(4, 0)
    for ring in rs:
        x0, y0 = ring[0]
        w.ub(1, 0); w.ub(1, 0); w.ub(1, 0); w.ub(1, 0); w.ub(1, 1); w.ub(1, 1)  # style change: fill0, moveTo
        n = nbits(x0, y0)
        w.ub(5, n); w.sb(n, x0); w.sb(n, y0)
        w.ub(1, 1)
        for (ax, ay), (bx, by) in zip(ring, ring[1:]):
            dx, dy = bx - ax, by - ay
            n = max(2, nbits(dx, dy))
            w.ub(1, 1); w.ub(1, 1); w.ub(4, n - 2)  # straight edge
            if dx and dy:
                w.ub(1, 1); w.sb(n, dx); w.sb(n, dy)
            elif dx:
                w.ub(1, 0); w.ub(1, 0); w.sb(n, dx)
            else:
                w.ub(1, 0); w.ub(1, 1); w.sb(n, dy)
    w.ub(1, 0); w.ub(5, 0)  # end of shape
    return tag(32, data + w.bytes())


def define_sprite(sprite_id, shape_id):
    place = bytes([0x06]) + struct.pack("<HH", 1, shape_id) + bytes.fromhex("c9000040000100")  # as StarUI's icons
    body = struct.pack("<HH", sprite_id, 1) + tag(26, place) + tag(1, b"") + tag(0, b"")
    return tag(39, body)


# ------------------------------------------------------------------ ABC
class Abc:
    """A small ABC (ActionScript 3 bytecode) writer: constant pools, classes, scripts, method bodies."""

    def __init__(self):
        self.strings, self.namespaces, self.multinames = [None], [None], [None]
        self.ints, self.doubles = [None], [None]
        self.methods, self.bodies, self.instances, self.classes, self.scripts = [], [], [], [], []

    def s(self, x):
        if x not in self.strings:
            self.strings.append(x)
        return self.strings.index(x)

    def ns(self, kind, name):
        k = (kind, self.s(name))
        if k not in self.namespaces:
            self.namespaces.append(k)
        return self.namespaces.index(k)

    def qname(self, package, name):
        k = (self.ns(0x16, package), self.s(name))
        if k not in self.multinames:
            self.multinames.append(k)
        return self.multinames.index(k)

    def public(self, name):
        return self.qname("", name)

    def int_(self, v):
        if v not in self.ints:
            self.ints.append(v)
        return self.ints.index(v)

    def double(self, v):
        v = float(v)
        if v not in self.doubles:
            self.doubles.append(v)
        return self.doubles.index(v)

    def method(self, params=(), returns=0):
        self.methods.append(u30(len(params)) + u30(returns) + b"".join(u30(p) for p in params) + u30(0) + bytes([0]))
        return len(self.methods) - 1

    def body(self, method, max_stack, locals_, scope, code):
        """scope: the class's scope depth (as the existing icons use: init +1, max +2)."""
        self.bodies.append(u30(method) + u30(max_stack) + u30(locals_) + u30(scope[0]) + u30(scope[1]) + u30(len(code)) + bytes(code)
                           + u30(0) + u30(0))

    def add_class(self, package, name, chain, iinit_code, iinit_stack=1, iinit_locals=1, traits=b"", trait_count=0):
        """chain: the base classes as qnames, Object first, the direct base last. Returns the class's qname."""
        cls = self.qname(package, name)
        depth = len(chain)
        index = len(self.instances)
        protected = self.ns(0x18, f"{package}:{name}")
        iinit, cinit, sinit = self.method(), self.method(), self.method()
        self.instances.append(u30(cls) + u30(chain[-1]) + bytes([0x09]) + u30(protected) + u30(0) + u30(iinit)
                              + u30(trait_count) + traits)
        self.classes.append(u30(cinit) + u30(0))
        # Script: the base classes as the class's scope chain, then newclass (as Flash's compiler does).
        code = bytearray([0xD0, 0x30, 0x5D]) + u30(cls)
        for m in chain:
            code += bytes([0x60]) + u30(m) + bytes([0x30])
        code += bytes([0x60]) + u30(chain[-1]) + bytes([0x58]) + u30(index)
        code += bytes([0x1D]) * depth
        code += bytes([0x68]) + u30(cls) + bytes([0x47])
        self.scripts.append(u30(sinit) + u30(1) + u30(cls) + bytes([0x04]) + u30(1) + u30(index))
        self.body(iinit, iinit_stack, iinit_locals, (depth + 3, depth + 4), iinit_code)
        self.body(cinit, 1, 1, (depth + 2, depth + 3), bytes([0xD0, 0x30, 0x47]))
        self.body(sinit, 2, 1, (1, depth + 2), code)
        return cls

    def bytes(self):
        out = bytearray(struct.pack("<HH", 16, 46))
        out += u30(len(self.ints)) if len(self.ints) > 1 else u30(0)
        for v in self.ints[1:]:
            out += u30(v & 0xFFFFFFFF) if v >= 0 else u30(v & 0xFFFFFFFF)
        out += u30(0)  # uint pool
        out += u30(len(self.doubles)) if len(self.doubles) > 1 else u30(0)
        for v in self.doubles[1:]:
            out += struct.pack("<d", v)
        out += u30(len(self.strings))
        for x in self.strings[1:]:
            b = x.encode("utf8")
            out += u30(len(b)) + b
        out += u30(len(self.namespaces))
        for kind, name in self.namespaces[1:]:
            out += bytes([kind]) + u30(name)
        out += u30(0)  # namespace sets
        out += u30(len(self.multinames))
        for n, name in self.multinames[1:]:
            out += bytes([0x07]) + u30(n) + u30(name)
        out += u30(len(self.methods))
        for m in self.methods:
            out += m
        out += u30(0)  # metadata
        out += u30(len(self.instances))
        for x in self.instances:
            out += x
        for x in self.classes:
            out += x
        out += u30(len(self.scripts))
        for x in self.scripts:
            out += x
        out += u30(len(self.bodies))
        for x in self.bodies:
            out += x
        return bytes(out)


# IconSortingTags' icons, drawn by a text field in its fonts. The field's font size and the 2-pixel
# gutter above and left of a text field's text leave room for the icons that reach above the font's
# ascent; the field is then scaled and placed so the icon's ink is centered in the 64-unit grid.
IST_FONT = "$MAIN_Font"  # fontconfig_en.txt: NB Architekt Light, the font ist_glyphs.json measures
IST_SIZE = 5             # font size of the field, in its own pixels (its ascent, 4, is whole)
IST_FIELD = (12.0, 10.0)  # field width and height, in its own pixels: room for the widest and deepest icons
IST_INK = 56.0           # the icon's longer side, in grid units
GUTTER = 2.0


def ist_place(box_, ascent):
    """Scale and position of the field so the icon's ink box (ems from the pen) is centered in the grid."""
    left, top, right, bottom = box_
    scale = IST_INK / (max(right - left, bottom - top) * IST_SIZE)
    x = 32 - scale * (GUTTER + (left + right) / 2 * IST_SIZE)
    y = 32 - scale * (GUTTER + (ascent + (top + bottom) / 2) * IST_SIZE)
    return round(scale, 4), round(x, 3), round(y, 3)


def ist_glyphs():
    path = os.path.join(os.path.dirname(os.path.abspath(__file__)), "ist_glyphs.json")
    if not os.path.exists(path):
        return 0.8, {}
    data = json.load(open(path))
    return data["ascent"], data["glyphs"]


def build_abc(class_names, ist):
    abc = Abc()
    chain = [abc.qname(p, n) for p, n in BASE_CHAIN]
    depth = len(chain)
    for name in class_names:
        abc.add_class(PACKAGE, name, chain, bytes([0xD0, 0x30, 0xD0, 0x49, 0x00, 0x47]))
    ascent, glyphs = ist
    if not glyphs:
        return abc.bytes()

    # StarUIInjector.GlyphIcon: one text field with one character of IconSortingTags' fonts. Its size
    # in StarUI's sense (width, height) is the 64-unit grid, whatever the field's own bounds are.
    P = abc.public
    number, void = P("Number"), P("void")
    draw_name = P("__suiiGlyph")
    text_field, text_format = abc.qname("flash.text", "TextField"), abc.qname("flash.text", "TextFormat")
    draw = abc.method(params=(0, 0, 0, 0))
    get_w, set_w, get_h, set_h = abc.method(returns=number), abc.method((number,), void), abc.method(returns=number), abc.method((number,), void)

    def setp(prop, value):  # getlocal 5; <value>; setproperty prop
        return bytes([0x62, 5]) + value + bytes([0x61]) + u30(P(prop))

    code = bytearray([0xD0, 0x30, 0x5D]) + u30(text_field) + bytes([0x4A]) + u30(text_field) + bytes([0, 0x63, 5])
    code += setp("embedFonts", bytes([0x26])) + setp("selectable", bytes([0x27])) + setp("mouseEnabled", bytes([0x27]))
    code += setp("width", bytes([0x2F]) + u30(abc.double(IST_FIELD[0]))) + setp("height", bytes([0x2F]) + u30(abc.double(IST_FIELD[1])))
    code += setp("defaultTextFormat", bytes([0x5D]) + u30(text_format) + bytes([0x2C]) + u30(abc.s(IST_FONT)) + bytes([0x24, IST_SIZE, 0x2D])
                 + u30(abc.int_(0xFFFFFF)) + bytes([0x4A]) + u30(text_format) + bytes([3]))
    code += setp("text", bytes([0xD1])) + setp("scaleX", bytes([0xD2])) + setp("scaleY", bytes([0xD2]))
    code += setp("x", bytes([0xD3])) + setp("y", bytes([0x62, 4]))
    code += bytes([0xD0, 0x62, 5, 0x4F]) + u30(P("addChild")) + bytes([1, 0x47])
    scope = (depth + 3, depth + 4)  # as the class's own iinit
    abc.body(draw, 5, 6, scope, code)
    for getter, setter, scale in ((get_w, set_w, "scaleX"), (get_h, set_h, "scaleY")):
        abc.body(getter, 2, 1, scope, bytes([0xD0, 0x30, 0x24, 64, 0xD0, 0x66]) + u30(P(scale)) + bytes([0xA2, 0x48]))
        abc.body(setter, 3, 2, scope, bytes([0xD0, 0x30, 0xD0, 0xD1, 0x24, 64, 0xA3, 0x61]) + u30(P(scale)) + bytes([0x47]))
    traits = (u30(draw_name) + bytes([0x01]) + u30(0) + u30(draw)
              + u30(P("width")) + bytes([0x22]) + u30(0) + u30(get_w) + u30(P("width")) + bytes([0x23]) + u30(0) + u30(set_w)
              + u30(P("height")) + bytes([0x22]) + u30(0) + u30(get_h) + u30(P("height")) + bytes([0x23]) + u30(0) + u30(set_h))
    glyph_icon = abc.add_class(PACKAGE, "GlyphIcon", chain, bytes([0xD0, 0x30, 0xD0, 0x49, 0x00, 0x47]), traits=traits, trait_count=5)

    # StarUIInjector.IST_XXXX: IconSortingTags' character U+XXXX, placed by its measured ink.
    chain2 = chain + [glyph_icon]
    for code_hex, box_ in glyphs.items():
        scale, x, y = ist_place(box_, ascent)
        iinit = bytearray([0xD0, 0x30, 0xD0, 0x49, 0x00, 0xD0, 0x2C]) + u30(abc.s(chr(int(code_hex, 16))))
        for v in (scale, x, y):
            iinit += bytes([0x2F]) + u30(abc.double(v))
        iinit += bytes([0x4F]) + u30(draw_name) + bytes([4, 0x47])
        abc.add_class(PACKAGE, "IST_" + code_hex, chain2, iinit, iinit_stack=5)
    return abc.bytes()


# ------------------------------------------------------------------ SWF
def build(path):
    names = list(GLYPHS)
    body = bytearray()
    w = BitWriter()
    rect(w, 0, 64 * TWIPS, 0, 64 * TWIPS)
    body += w.bytes() + bytes([0x00, 0x3C]) + struct.pack("<H", 1)  # 60 fps, one frame
    body += tag(69, struct.pack("<I", 0x09))  # FileAttributes: ActionScript 3, use network
    body += tag(9, bytes([0, 0, 0]))  # background
    symbols = []
    next_id = 1
    for name in names:
        geom = GLYPHS[name]().intersection(box(0, 0, 64, 64))
        body += define_shape3(next_id, geom)
        body += define_sprite(next_id + 1, next_id)
        symbols.append((next_id + 1, f"{PACKAGE}.{name}"))
        next_id += 2
    listing = struct.pack("<H", len(symbols)) + b"".join(struct.pack("<H", i) + n.encode() + b"\0" for i, n in symbols)
    body += tag(56, listing)  # ExportAssets
    body += tag(82, struct.pack("<I", 1) + PACKAGE.encode() + b"\0" + build_abc(names, ist_glyphs()))  # DoABC, lazy
    body += tag(76, listing)  # SymbolClass
    body += tag(1, b"") + tag(0, b"")
    data = b"CWS" + bytes([10]) + struct.pack("<I", 8 + len(body)) + zlib.compress(bytes(body), 9)
    with open(path, "wb") as f:
        f.write(data)
    return names


if __name__ == "__main__":
    built = build(sys.argv[1])
    print(f"{len(built)} icons: " + ", ".join(f"{PACKAGE}.{n}" for n in built))
