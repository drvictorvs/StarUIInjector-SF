"""Generate standalone 64-unit HUD movies. Run with Python + shapely, no Flash SDK."""
from pathlib import Path
import struct
import sys

from shapely.geometry import Polygon, box
from shapely.affinity import rotate, scale, translate
from shapely.ops import unary_union
from glyphs import circ as c, rbox as r, stroke
from build_icons import BitWriter, rect, tag, define_shape3, TWIPS


def line(*coords, w=6):
    return stroke(list(zip(coords[::2], coords[1::2])), w)


def poly(*coords):
    return Polygon(list(zip(coords[::2], coords[1::2])))


def spark(x, y, s):
    return Polygon([(x + u*s, y + v*s) for u, v in
                    [(0,-1),(.35,-.35),(1,0),(.35,.35),(0,1),(-.35,.35),(-1,0),(-.35,-.35)]])


def ring(x, y, a, b):
    return c(x, y, a) - c(x, y, b)


def legs(x, y):
    return box(x, y, x+7, 58) | box(57-x, y, 64-x, 58)


def normalize(shape):
    """Center silhouettes and use the entire 64-unit StarUI slot without stretching."""
    x0, y0, x1, y1 = shape.bounds
    factor = 64 / max(x1 - x0, y1 - y0)
    centered = translate(shape, 32 - (x0+x1)/2, 32 - (y0+y1)/2)
    return scale(centered, factor, factor, origin=(32, 32)).intersection(box(0, 0, 64, 64))


def stations():
    # A heavy work surface and paired feet stay distinct at small HUD sizes.
    bench = r(2, 41, 62, 49, 2) | box(7, 47, 15, 62) | box(49, 47, 57, 62)
    # Scoped long gun secured to a vise, separate from the pickup pistol.
    rifle = (poly(3, 15, 45, 15, 45, 25, 33, 25, 35, 32, 27, 32,
                  24, 25, 16, 25, 9, 31, 3, 31) | box(41, 16, 61, 22)
             | r(19, 3, 39, 10, 2) | box(25, 9, 32, 17)
             | box(40, 29, 56, 36) | box(45, 34, 51, 43))
    helmet = ((c(32, 21, 19) | r(9, 16, 55, 30, 4)) - r(19, 13, 45, 27, 6)) & box(8, 0, 56, 36)
    flask = (poly(24, 6, 40, 6, 40, 15, 54, 35, 10, 35, 24, 15)
             | r(20, 1, 44, 7, 2)) - poly(29, 9, 35, 9, 35, 17, 40, 24, 24, 24, 29, 17)
    pot = (r(11, 20, 53, 36, 5) | line(6, 21, 58, 21)
           | unary_union([line(x, 3, x-2, 8, x, 12, w=5) for x in (20, 32, 44)]))
    gear = (c(32, 18, 14) | unary_union([rotate(box(28, 0, 36, 9), a, (32, 18))
                                        for a in range(0, 360, 45)])) - c(32, 18, 6)
    microscope = (line(20, 6, 35, 21, w=10) | line(13, 10, 23, 0, w=5)
                  | line(35, 7, 45, 10, 50, 19, 48, 29, 38, 38, 38, 42, w=7)
                  | line(11, 32, 32, 32, w=6) | box(18, 32, 24, 44))
    return {name: bench | mark for name, mark in (
        ("Weapon", rifle), ("Suit", helmet), ("Tools", gear), ("Chem", flask),
        ("Cooking", pot), ("Research", microscope))}


def artwork():
    monitor = r(4, 7, 60, 47, 5) - box(10, 13, 54, 40) | box(26, 45, 38, 54) | r(15, 52, 49, 58, 2)
    bed = r(5, 12, 12, 56, 3) | r(52, 29, 59, 56, 3) | box(8, 39, 57, 47)
    kiosk = (r(6, 2, 58, 49, 6) - r(12, 8, 52, 43, 2)
             | box(25, 47, 39, 56) | r(13, 55, 51, 62, 2))
    parcel = poly(17, 18, 32, 11, 47, 18, 32, 25) | poly(17, 23, 30, 29, 30, 39, 17, 33) | poly(34, 29, 47, 23, 47, 33, 34, 39)
    shapes = {
        **stations(),
        "Constellation": kiosk | spark(32, 21, 11) | ((c(32, 58, 26) & box(16, 30, 48, 39))),
        "Requisition": kiosk | parcel,
        "Medical": r(8, 11, 56, 55, 6) - (box(27, 18, 37, 48) | box(17, 28, 47, 38)),
        "Missions": (r(10,9,54,59,5) - r(20,4,44,19,3) - line(21,30,43,30) - line(21,43,35,43)) | r(24,4,40,15,3),
        "Bounty": ring(32,32,24,18) | c(32,32,6) | unary_union([rotate(box(29,3,35,17),i*90,(32,32)) for i in range(4)]),
        "Supply": (r(5,13,59,55,4) - box(3,24,61,29) - box(16,36,48,42)) | r(26,20,38,33,2),
        "Trade": line(8,20,55,20,43,8) | line(55,44,8,44,20,56),
        "Navigation": ring(32,32,28,23) | poly(32,11,49,46,32,38,15,46),
        "Intercom": poly(6,22,16,22,31,10,31,54,16,42,6,42) | ((ring(28,32,19,13) | ring(28,32,30,24)) & poly(31,32,61,2,61,62)),
        "Vending": r(10,4,54,60,4) - box(17,11,37,36) - box(42,15,49,25) - box(17,43,47,52) | box(14,21,39,26),
        "Button": ring(32,32,27,21) | c(32,32,14),
        "Shutter": box(5,7,59,57) - box(11,13,53,59) | unary_union([box(9,y,55,y+6) for y in (17,27,37,47)]),
        "Solar": c(32,32,13) | unary_union([rotate(line(32,5,32,12),i*45,(32,32)) for i in range(8)]),
        "Terminal": monitor | line(18,20,25,27,18,34,w=5) | line(33,34,44,34,w=5),
        "Elevator": line(12,24,32,7,52,24,w=8) | line(12,40,32,57,52,40,w=8),
        "Airlock": ring(32,32,28,21) | ring(32,32,15,9) | line(32,18,32,46) | line(18,32,46,32),
        "Light": (c(32,23,19) | box(21,32,43,46)) - line(23,21,27,16,w=5) | r(22,50,42,58,3),
        "Power": (ring(32,34,25,18) - box(22,4,42,31)) | line(32,6,32,31,w=8),
        "Extractor": r(9,7,55,19,3) | poly(14,23,50,23,32,60) - line(10,40,54,25,w=5) - line(17,51,50,39,w=5),
        "Ladder": box(12,5,19,59) | box(45,5,52,59) | unary_union([box(18,y,46,y+6) for y in (10,23,36,49)]),
        "Access": r(4,11,60,53,5) - c(20,26,6) - r(11,35,29,45,4) - box(35,23,53,28) - box(35,35,48,40),
        "Use": r(17,31,57,59,12) | r(17,5,25,42,4) | r(28,20,36,39,4) | r(39,23,47,39,4) | r(50,28,57,42,3) | line(22,51,6,36,w=9),
        "Pilot": ring(32,32,28,22) | c(32,32,9) | line(7,24,32,32,57,24) | line(32,32,32,56),
        "Bed": bed | c(21,29,7) | r(30,23,56,36,4),
        "Sofa": r(11,11,53,30,6) | r(4,25,12,50,4) | r(52,25,60,50,4) | r(8,34,56,51,5) | legs(11,47),
        "Stool": r(10,9,54,21,5) | line(22,21,14,56) | line(42,21,50,56) | box(18,39,46,45),
        "Chair": r(11,6,19,43,4) | r(12,32,53,42,4) | legs(12,40),
        "Furniture": r(4,13,60,24,3) | legs(10,24) | box(14,26,50,32),
        "Door": (box(10,5,54,58) - box(16,11,48,60)) | (poly(16,11,40,17,40,61,16,55) - c(33,37,3)),
        "Safe": r(6,7,58,57,5) - ring(28,32,15,9) - c(28,32,4) - box(47,21,52,43),
    }
    return {name: normalize(shape) for name, shape in shapes.items()}


def movie(shape):
    w = BitWriter()
    rect(w, 0, 64*TWIPS, 0, 64*TWIPS)
    # One white shape at the origin. Identity MATRIX, no script or StarUI superclass.
    body = w.bytes() + struct.pack("<HH", 24 << 8, 1) + tag(69, struct.pack("<I", 8))
    body += define_shape3(1, shape) + tag(26, struct.pack("<BHHB", 6, 1, 1, 0))
    body += tag(1, b"") + tag(0, b"")
    return b"FWS\x0a" + struct.pack("<I", len(body)+8) + body


if __name__ == "__main__":
    out = Path(sys.argv[1]) if len(sys.argv) > 1 else Path(__file__).resolve().parents[2] / "dist/Data/Interface/StarUIInjector/HUD"
    out.mkdir(parents=True, exist_ok=True)
    for name, shape in artwork().items():
        assert shape.is_valid and box(0, 0, 64, 64).covers(shape), name
        (out / (name + ".swf")).write_bytes(movie(shape))

