"""Build the self-contained StarUIMisc library from 64-unit monochrome silhouettes."""
from pathlib import Path
import math
import re
from shapely.geometry import box, Polygon
from shapely.ops import unary_union
from shapely.affinity import rotate, scale, translate

from build_icons import build
from glyphs import arc_pts, circ, drop, rbox, stroke

DATA = Path(__file__).resolve().parents[2] / "dist/Data"
PACKAGE = "StarUIMisc"


def path(*points, w=6):
    return stroke(points, w)


def ring(x, y, r, width=6):
    return circ(x, y, r) - circ(x, y, r - width)


def turn(shape, angle):
    return rotate(shape, angle, origin=(32, 32))


def burst(n, outer, inner):
    points = []
    for i in range(2 * n):
        angle = i * math.pi / n
        radius = inner if i % 2 else outer
        points.append((32 + radius * math.cos(angle), 32 + radius * math.sin(angle)))
    return Polygon(points)


def ticks(count):
    return unary_union([turn(box(29, 2, 35, 15), i * 360 / count) for i in range(count)])


def silhouettes():
    bolt = Polygon([(34, 10), (18, 36), (30, 36), (26, 55), (47, 26), (35, 26), (41, 10)])
    chip = rbox(10, 10, 54, 54, 6) | unary_union(
        [turn(box(x, 3, x + 6, 12), a) for a in range(0, 360, 90) for x in (17, 29, 41)])
    gear = (ticks(8) | circ(32, 32, 24)) - circ(32, 32, 13)
    case = (rbox(4, 16, 60, 55, 6) | rbox(19, 6, 45, 22, 4)) - box(25, 11, 39, 16)
    yield "Credit", (rbox(3, 14, 61, 50, 6) - box(10, 20, 16, 44)
                     - (ring(37, 32, 13, 5) - box(37, 28, 53, 36)))
    yield "Neuroamp", (path((7, 47), (7, 22), (19, 11), (44, 11), (56, 23), (56, 43), w=8)
                        | circ(8, 47, 6) | circ(55, 44, 7) | path((32, 12), (32, 29))
                        | ring(32, 39, 13, 7))
    yield "Circuit", (chip - box(18, 18, 46, 46)) | box(24, 24, 40, 40)
    yield "Radio", unary_union([stroke(arc_pts(32, 27, r, a, a + 88), 6)
                                for a in (-44, 136) for r in (16, 27)]) | circ(32, 27, 7) | Polygon(
                                    [(22, 59), (32, 24), (42, 59)])
    yield "Keepsake", (ring(32, 12, 10, 5) | ring(32, 38, 23, 5) | Polygon(
        [(18, 35), (25, 28), (32, 34), (39, 28), (46, 35), (32, 49)]))
    yield "Case", case - box(13, 26, 19, 46) - box(45, 26, 51, 46)
    yield "Robot", ((rbox(5, 15, 59, 54, 10) | box(29, 6, 35, 19) | circ(32, 7, 5))
                    - circ(21, 32, 6) - circ(43, 32, 6) - box(22, 43, 42, 48))
    yield "XTech", chip - path((22, 22), (42, 42), w=8) - path((22, 42), (42, 22), w=8)
    yield "Extractor", (path((9, 7), (9, 32), (22, 47), w=8)
                        | path((55, 7), (55, 32), (42, 47), w=8)
                        | box(26, 41, 38, 61) | Polygon([(32, 5), (42, 20), (32, 34), (22, 20)]))
    yield "PowerCell", (rbox(12, 10, 52, 60, 6) | box(23, 3, 41, 14)) - bolt
    yield "GravDrive", gear | circ(32, 32, 6)
    yield "LargePrimer", ring(32, 32, 28, 8) | circ(32, 32, 13)
    yield "SmallPrimer", unary_union([ring(x, y, 13) for x, y in [(18, 19), (46, 19), (32, 44)]])
    yield "ChargedDiode", (rbox(8, 4, 56, 46, 5) | box(18, 42, 25, 61) | box(39, 42, 46, 61)) - translate(
        scale(bolt, .85, .72), yoff=-7)
    yield "MagneticDiode", (stroke(arc_pts(32, 34, 20, 0, 180), 14)
                            | box(5, 21, 19, 35) | box(45, 21, 59, 35)
                            | box(5, 6, 19, 16) | box(45, 6, 59, 16))

    # Stat modules use the stat itself as the silhouette.
    shield = Polygon([(32, 3), (57, 11), (55, 37), (47, 50), (32, 62), (17, 50), (9, 37), (7, 11)])
    yield "EnergyResist", shield - bolt
    yield "PhysicalResist", shield - (shield.buffer(-8) - shield.buffer(-14))
    yield "EMResist", shield - path((14, 30), (22, 30), (28, 20), (35, 41), (41, 28), (50, 28), w=5)
    yield "Accuracy", ring(32, 32, 23) | ticks(4) | circ(32, 32, 5)
    arrow = path((23, 16), (37, 32), (23, 48), w=7)
    yield "AimSpeed", translate(arrow, xoff=-16) | ring(44, 32, 16) | circ(44, 32, 5)
    yield "AttackSpeed", translate(arrow, xoff=-17) | arrow | translate(arrow, xoff=17)
    yield "Range", (box(4, 13, 10, 51) | box(54, 13, 60, 51) | box(16, 29, 47, 35)
                    | path((35, 21), (46, 32), (35, 43)))
    yield "Recoil", (path((7, 16), (26, 16), (42, 36), (57, 36), w=8)
                     | path((16, 6), (6, 16), (16, 26)) | box(6, 48, 58, 56))
    yield "RangedDamage", burst(9, 30, 18) - circ(32, 32, 9)
    yield "MeleeDamage", turn(Polygon([(32, 1), (41, 13), (39, 40), (25, 40), (23, 13)])
                              | box(15, 37, 49, 44) | box(28, 43, 36, 60), 40)
    yield "Magazine", (rbox(13, 4, 51, 60, 4) - unary_union([box(21, y, 43, y+5) for y in (13, 25, 37)]))
    yield "FireRate", unary_union([Polygon([(x, 52), (x, 20), (x+6, 8), (x+12, 20), (x+12, 52)])
                                   | box(x, 56, x+12, 61) for x in (8, 26, 44)])
    yield "Reload", (stroke(arc_pts(32, 32, 22, -54, 223), 8)
                     | Polygon([(6, 31), (28, 23), (9, 8)]))

    bottle = rbox(14, 21, 50, 60, 9) | box(22, 10, 42, 25) | rbox(18, 3, 46, 11, 2)
    yield "Formula", (bottle - box(14, 32, 30, 37) - box(14, 43, 30, 48))
    yield "Serum", bottle - drop(32, 43, 9)
    yield "Specimen", ((scale(circ(35, 26, 14), 1, .85) | path((37, 26), (30, 50), w=17)
                        | circ(30, 51, 10)) | unary_union([circ(17 + i * 8, y, 3.2) for i,y in enumerate((15, 10, 7, 7, 11))]))
    yield "Pet", (rbox(13, 33, 51, 56, 11) | circ(32, 36, 12)
                  | unary_union([scale(circ(x,y,6),1,1.3) for x,y in [(9,26),(23,15),(41,15),(55,26)]]))
    yield "Kibble", (Polygon([(3, 29), (61, 29), (52, 53), (12, 53)])
                     | circ(15, 20, 6) | circ(32, 14, 7) | circ(49, 20, 6))
    yield "Wheat", (box(29, 15, 35, 61) | scale(circ(32, 12, 6),1,1.55)
                    | unary_union([Polygon([(32,y), (32+19*s,y-8), (32+21*s,y-20), (32,y-10)])
                                   for s in (-1,1) for y in (36,52)]))
    yield "Brochure", (Polygon([(4, 14), (23, 6), (41, 14), (60, 6), (60, 49), (41, 57), (23, 49), (4, 57)])
                       - box(20, 5, 25, 51) - box(39, 12, 44, 60))
    yield "KeyParts", (ring(19, 20, 15, 8) | path((28, 29), (34, 35), w=10)
                       | path((43, 43), (56, 56), w=10) | path((47, 48), (55, 40)))
    yield "Interlock", turn(ring(32, 20, 15, 7) | ring(32, 44, 15, 7), 45)
    yield "Fracture", (ring(32, 32, 26, 12) - path((42, 2), (29, 23), (37, 39), (22, 62), w=8))
    yield "Shard", (Polygon([(7, 26), (44, 3), (56, 31), (32, 61), (14, 51)])
                    - path((44, 1), (27, 31), (32, 63), w=5) - path((27,31),(3,25),w=5))
    yield "Ichor", drop(32, 41, 19) - stroke(arc_pts(32, 41, 11, 80, 180), 5)
    yield "Cyst", (burst(8, 30, 21) - circ(24, 25, 6) - circ(41, 29, 5) - circ(31, 42, 5))
    yield "Effigy", (circ(32, 10, 8) | Polygon([(6, 14), (29, 23), (35, 23), (58, 14), (42, 35),
                                              (47, 51), (17, 51), (22, 35)]) | box(11, 55, 53, 61))


if __name__ == "__main__":
    glyphs = {}
    for name, shape in silhouettes():
        assert name not in glyphs and shape.is_valid and box(0, 0, 64, 64).covers(shape), name
        glyphs[name] = lambda shape=shape: shape
    rules = (DATA / "SFSE/Plugins/StarUIInjector/Misc.ini").read_text(encoding="utf8")
    refs = set(re.findall(r"StarUIMisc\.(\w+)", rules))
    assert refs == glyphs.keys(), refs ^ glyphs.keys()
    print(len(build(DATA / "Interface/StarUIInjector/StarUIMisc.swf", glyphs, PACKAGE)), "icons")
