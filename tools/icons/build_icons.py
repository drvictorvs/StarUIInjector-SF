"""Builds StarUI Injector's icon library: a SWF of icon classes for StarUI Inventory.

    python build_icons.py "<out>/StarUIInjectorSF Icons.swf"

Needs shapely. Each glyph in glyphs.GLYPHS becomes the class StarUIInjector.<Name>, a sprite holding
one white shape, extending StarUI's M8r.Starfield.Gfx.IconBaseAdapt as StarUI's own 64-unit icons
do. The plugin loads the library into the application domain of StarUI's icon library, where that
base class lives, so StarUI's FormTags.getIconByTag can build these icons like its own.
"""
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
def build_abc(class_names, package=PACKAGE):
    strings, namespaces, multinames = [None], [None], [None]

    def s(x):
        if x not in strings:
            strings.append(x)
        return strings.index(x)

    def ns(kind, name):
        k = (kind, s(name))
        if k not in namespaces:
            namespaces.append(k)
        return namespaces.index(k)

    def qname(package, name):
        k = (ns(0x16, package), s(name))
        if k not in multinames:
            multinames.append(k)
        return multinames.index(k)

    chain = [qname(p, n) for p, n in BASE_CHAIN]
    base = chain[-1]
    depth = len(chain)
    methods, bodies, instances, classes, scripts = 0, [], [], [], []
    for index, name in enumerate(class_names):
        cls = qname(package, name)
        protected = ns(0x18, f"{package}:{name}")
        iinit, cinit, sinit = methods, methods + 1, methods + 2
        methods += 3
        instances.append(u30(cls) + u30(base) + bytes([0x09]) + u30(protected) + u30(0) + u30(iinit) + u30(0))
        classes.append(u30(cinit) + u30(0))
        # Script: the base classes as the class's scope chain, then newclass (as Flash's compiler does).
        code = bytearray([0xD0, 0x30, 0x5D]) + u30(cls)
        for m in chain:
            code += bytes([0x60]) + u30(m) + bytes([0x30])
        code += bytes([0x60]) + u30(base) + bytes([0x58]) + u30(index)
        code += bytes([0x1D]) * depth
        code += bytes([0x68]) + u30(cls) + bytes([0x47])
        scripts.append(u30(sinit) + u30(1) + u30(cls) + bytes([0x04]) + u30(1) + u30(index))
        bodies.append((iinit, 1, 1, depth + 3, depth + 4, bytes([0xD0, 0x30, 0xD0, 0x49, 0x00, 0x47])))
        bodies.append((cinit, 1, 1, depth + 2, depth + 3, bytes([0xD0, 0x30, 0x47])))
        bodies.append((sinit, 2, 1, 1, depth + 2, bytes(code)))

    out = bytearray(struct.pack("<HH", 16, 46))
    out += u30(0) + u30(0) + u30(0)  # int, uint and double pools
    out += u30(len(strings))
    for x in strings[1:]:
        b = x.encode("utf8")
        out += u30(len(b)) + b
    out += u30(len(namespaces))
    for kind, name in namespaces[1:]:
        out += bytes([kind]) + u30(name)
    out += u30(0)  # namespace sets
    out += u30(len(multinames))
    for n, name in multinames[1:]:
        out += bytes([0x07]) + u30(n) + u30(name)
    out += u30(methods)
    for _ in range(methods):
        out += u30(0) + u30(0) + u30(0) + bytes([0])
    out += u30(0)  # metadata
    out += u30(len(instances))
    for x in instances:
        out += x
    for x in classes:
        out += x
    out += u30(len(scripts))
    for x in scripts:
        out += x
    out += u30(len(bodies))
    for method, max_stack, locals_, init_scope, max_scope, code in bodies:
        out += u30(method) + u30(max_stack) + u30(locals_) + u30(init_scope) + u30(max_scope) + u30(len(code)) + code + u30(0) + u30(0)
    return bytes(out)


# ------------------------------------------------------------------ SWF
def build(path, glyphs=None, package=PACKAGE):
    """Writes the library: each entry of glyphs (name -> function returning a shapely shape in the
    64 grid; GLYPHS by default) becomes the class <package>.<name>."""
    glyphs = GLYPHS if glyphs is None else glyphs
    names = list(glyphs)
    body = bytearray()
    w = BitWriter()
    rect(w, 0, 64 * TWIPS, 0, 64 * TWIPS)
    body += w.bytes() + bytes([0x00, 0x3C]) + struct.pack("<H", 1)  # 60 fps, one frame
    body += tag(69, struct.pack("<I", 0x09))  # FileAttributes: ActionScript 3, use network
    body += tag(9, bytes([0, 0, 0]))  # background
    symbols = []
    next_id = 1
    for name in names:
        geom = glyphs[name]().intersection(box(0, 0, 64, 64))
        body += define_shape3(next_id, geom)
        body += define_sprite(next_id + 1, next_id)
        symbols.append((next_id + 1, f"{package}.{name}"))
        next_id += 2
    listing = struct.pack("<H", len(symbols)) + b"".join(struct.pack("<H", i) + n.encode() + b"\0" for i, n in symbols)
    body += tag(56, listing)  # ExportAssets
    body += tag(82, struct.pack("<I", 1) + package.encode() + b"\0" + build_abc(names, package))  # DoABC, lazy
    body += tag(76, listing)  # SymbolClass
    body += tag(1, b"") + tag(0, b"")
    data = b"CWS" + bytes([10]) + struct.pack("<I", 8 + len(body)) + zlib.compress(bytes(body), 9)
    with open(path, "wb") as f:
        f.write(data)
    return names


if __name__ == "__main__":
    built = build(sys.argv[1])
    print(f"{len(built)} icons: " + ", ".join(f"{PACKAGE}.{n}" for n in built))
