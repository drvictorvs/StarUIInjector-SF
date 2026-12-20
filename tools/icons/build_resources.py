"""Build the StarUIResources library and FormID rules. Requires Shapely 2."""
import csv
import re
from pathlib import Path

from shapely.affinity import rotate, scale, translate
from shapely.geometry import box, Polygon
from shapely.ops import unary_union as union

from build_icons import build
from build_misc import DATA, burst, path, ring, ticks, turn
from glyphs import arc_pts, circ, drop, rbox, stroke

PACKAGE = "StarUIResources"
FALLBACK = dict(rflo="Tags.Leaf", rorg="Tags.Leaf", rgas="Tags.GasCylinder",
                rliq="Tags.MedFlask", rman="Tags.WrenchHammer", rsol="Tags.Ingot")


def poly(*xy):
    return Polygon(list(zip(xy[::2], xy[1::2])))


def oval(x, y, w, h, angle=0):
    return rotate(scale(circ(x, y, 1), w, h), angle)


def arc(x, y, r, a, b, width=6):
    return stroke(arc_pts(x, y, r, a, b), width)


def dots(*centers, r=5):
    return union([circ(x, y, r) for x, y in centers])


def orbit(shape, count):
    return union([turn(shape, i * 360 / count) for i in range(count)])


def flask():
    return (box(20, 4, 44, 10) | box(24, 8, 40, 27)
            | poly(24, 23, 40, 23, 60, 54, 56, 60, 8, 60, 4, 54)) - poly(
                30, 12, 34, 12, 34, 25, 42, 37, 22, 37, 30, 25)


def organic():
    bottle = rbox(13, 20, 51, 60, 8) | box(21, 12, 43, 22) | box(18, 4, 46, 10)
    leaf = oval(32, 32, 16, 32, 45) - path((12, 52), (40, 24), w=5)
    cross = box(27, 16, 37, 48) | box(16, 27, 48, 37)
    bolt = poly(36, 3, 12, 36, 29, 36, 23, 61, 53, 24, 36, 24, 46, 3)
    yield "Resin", drop(32, 42, 19) - poly(20, 39, 31, 24, 25, 44, 31, 54, 21, 49)
    yield "Toxin", ((oval(32, 26, 26, 22) | rbox(17, 37, 47, 58, 5))
                    - dots((21, 26), (43, 26), r=7) - poly(32, 32, 26, 42, 38, 42)
                    - box(24, 49, 29, 60) - box(35, 49, 40, 60))
    yield "Adhesive", (rbox(12, 25, 52, 60, 7) | box(18, 15, 46, 22)
                       | poly(23, 15, 29, 3, 35, 3, 41, 15)) - drop(32, 46, 8)
    yield "Sealant", turn((poly(20, 9, 44, 9, 41, 45, 23, 45) | box(18, 4, 46, 11)
                            | poly(25, 48, 39, 48, 35, 62, 29, 62)) - box(27, 18, 37, 34), 35)
    yield "AminoAcids", (path((10, 43), (31, 29), (54, 43)) | box(28, 11, 34, 31)
                         | dots((10, 43), (54, 43), (31, 29), (31, 11), r=9))
    yield "Analgesic", turn(rbox(16, 2, 48, 62, 15) - box(14, 29, 50, 35)
                             - rbox(23, 9, 41, 28, 8), 42)
    yield "Antimicrobial", ((ticks(8) | circ(32, 32, 20)) - dots((24, 24), (40, 40))
                             - path((9, 55), (55, 9), w=10)) | path((12, 52), (52, 12), w=4)
    yield "Aromatic", (orbit(oval(32, 16, 8, 14), 6) - circ(32, 32, 9)) | circ(32, 32, 4)
    yield "Biosuppressant", circ(32, 32, 27) - rbox(13, 27, 51, 37, 4)
    yield "Cosmetic", (rbox(9, 24, 55, 60, 8) - box(19, 35, 45, 42)) | rbox(7, 10, 57, 20, 4)
    yield "Fiber", union([path((8, y), (23, y-8), (41, y+6), (56, y-2), w=7) for y in (16, 33, 50)])
    yield "GastronomicDelight", (dots((16, 26), (32, 18), (48, 26), r=13)
                                  | box(13, 26, 51, 44) | box(13, 49, 51, 58))
    yield "Hallucinogen", (oval(32, 32, 30, 19) - circ(32, 32, 13)) | circ(32, 32, 7)
    yield "HighTensileSpidroin", (turn(ticks(6), 30) | (burst(6, 25, 20) - burst(6, 17, 14))
                                   | orbit(box(29, 10, 35, 33), 6))
    yield "Hypercatalyst", bolt | poly(7, 7, 10, 15, 18, 18, 10, 21, 7, 29, 4, 21, 0, 18, 4, 15)
    yield "Immunostimulant", poly(32, 3, 58, 12, 54, 40, 32, 61, 10, 40, 6, 12) - cross
    yield "Lubricant", (rbox(6, 27, 42, 56, 6) | poly(38, 30, 61, 13, 42, 47)
                        | box(20, 14, 28, 29) | box(12, 10, 36, 16)) - drop(24, 44, 7)
    yield "LuxuryTextile", (poly(4, 16, 39, 4, 59, 18, 52, 46, 22, 59, 6, 45)
                            - path((3, 17), (23, 32), (60, 18), w=5) - path((23, 32), (21, 60), w=5))
    yield "Membrane", union([ring(x, y, 13, 5) for x, y in [(18, 21), (46, 21), (32, 44)]]) | circ(32, 44, 5)
    yield "MemorySubstrate", (rbox(5, 10, 59, 49, 5) - box(13, 18, 51, 28)
                              | union([box(x, 45, x+6, 57) for x in range(11, 54, 12)]))
    yield "MetabolicAgent", (arc(32, 32, 24, 40, 155) | arc(32, 32, 24, 220, 335)
                              | path((5, 33), (18, 33), (26, 18), (36, 46), (44, 32), (59, 32)))
    yield "Neurologic", (circ(32, 32, 11) | orbit(path((32, 32), (31, 14), (24, 7)) | circ(24, 7, 5), 5)) - circ(32, 32, 5)
    yield "Nutrient", leaf | path((5, 59), (24, 40), w=5)
    yield "Ornamental", burst(5, 30, 15) - circ(32, 32, 7)
    yield "Pigment", (oval(32, 32, 29, 25, -22) - circ(51, 46, 12)
                     - dots((14, 31), (26, 19), (42, 17), (26, 45), r=5))
    yield "Polymer", turn(union([ring(32, y, 12, 6) for y in (15, 32, 49)]), 45)
    yield "QuarkDegenerateTissues", (burst(7, 30, 20) - dots((27, 21), (42, 34), (23, 40), r=6))
    yield "Sedative", circ(31, 32, 27) - circ(44, 23, 23)
    yield "Solvent", flask() - dots((25, 49), (39, 46), r=4)
    yield "Spice", (turn(rbox(14, 19, 50, 58, 8) | rbox(14, 6, 50, 15, 4), -22)
                    - dots((23, 39), (38, 45), (33, 29), r=4))
    yield "Stimulant", bottle - translate(scale(bolt, .52, .55), yoff=8)
    yield "Structural", box(7, 6, 57, 16) | box(25, 14, 39, 50) | box(7, 48, 57, 58)


def inorganic():
    bar = poly(3, 37, 17, 16, 48, 16, 61, 37, 56, 49, 8, 49)
    yield "Ingot", bar - path((7, 30), (53, 30), (61, 37), w=5) - path((43, 31), (48, 50), w=5)
    yield "Crystal", (poly(5, 19, 23, 3, 52, 9, 59, 32, 33, 61, 9, 46)
                      - path((5, 17), (26, 25), (52, 8), w=5) - path((26, 25), (33, 61), w=5))
    yield "Water", drop(32, 42, 19) - arc(32, 42, 11, 85, 175, 5)
    yield "LiquidMetal", drop(32, 41, 18) - poly(11, 42, 51, 33, 52, 40, 11, 49)
    yield "Acid", (turn(rbox(25, 5, 39, 44, 6), 57) | box(4, 50, 60, 58)
                   | drop(17, 41, 5))
    yield "Ions", (drop(31, 41, 19) - box(21, 37, 41, 43) - box(28, 30, 34, 50))
    yield "Chlorosilanes", flask() - box(18, 45, 46, 51)
    yield "Tasine", (drop(32, 41, 18) - translate(burst(4, 15, 6), yoff=9))
    yield "Gas", union([ring(x, y, r, 6) for x, y, r in [(20, 42, 16), (46, 21, 13), (15, 12, 9)]])
    yield "Helium", orbit(oval(32, 32, 29, 12) - oval(32, 32, 24, 7), 3) | circ(32, 32, 4)
    yield "Alkanes", path((9, 42), (24, 21), (40, 42), (55, 21)) | dots((9, 42), (24, 21), (40, 42), (55, 21), r=8)
    yield "Benzene", (burst(6, 30, 26) - burst(6, 22, 19)) | ring(32, 32, 12, 5)
    yield "Tetrafluorides", ticks(4) | orbit(circ(32, 10, 8), 4) | circ(32, 32, 13)
    yield "Halogen", (rbox(15, 11, 49, 61, 10) | box(25, 3, 39, 15)) - ring(32, 37, 12, 6)


def manufactured():
    frame = (rbox(4, 5, 60, 59, 4) - box(11, 12, 53, 52)) | path((8, 54), (55, 10), w=7)
    yield "AdaptiveFrame", frame | path((9, 9), (56, 54), w=7)
    # Cut a gap in the lower strand at each alternating over/under crossing.
    strands = []
    for i, x in enumerate((9, 27, 45)):
        vertical = box(x, 3, x+10, 61)
        horizontal = box(3, x, 61, x+10)
        for j, y in enumerate((9, 27, 45)):
            if (i+j) % 2:
                vertical -= box(x, y-4, x+10, y+14)
            else:
                horizontal -= box(y-4, x, y+14, x+10)
        strands.extend([vertical, horizontal])
    yield "Polytextile", union(strands)
    yield "TeaPack", (poly(10, 22, 22, 8, 42, 8, 54, 22, 54, 58, 10, 58)
                      - circ(32, 18, 4) - oval(32, 38, 8, 15, 42))
    yield "BulkTea", (rbox(5, 14, 59, 59, 5) | box(3, 5, 61, 12)) - oval(32, 35, 10, 18, 42)
    yield "CoffeeBag", oval(32, 32, 22, 30, 37) - path((47, 7), (28, 27), (33, 39), (15, 58), w=5)
    yield "ChasmbassOil", (oval(36, 32, 23, 16) | poly(5, 14, 24, 32, 5, 50)) - circ(46, 29, 4)
    drill = (box(15, 6, 49, 16) | box(20, 19, 44, 42) | poly(20, 42, 44, 42, 32, 61))
    drill -= union([path((17, y), (46, y-9), w=5) for y in (32, 45)])
    yield "DrillingRig", drill
    yield "AldumiteDrillingRig", drill | box(6, 11, 12, 47) | box(52, 11, 58, 47)
    pipe = (box(5, 24, 59, 42) | box(4, 17, 12, 49) | box(52, 17, 60, 49)
            | box(24, 9, 40, 30) | box(19, 5, 45, 12))
    yield "AusteniticManifold", pipe - circ(32, 33, 6)
    yield "VerylTreatedManifold", pipe | box(24, 40, 40, 55) | box(19, 52, 45, 59)
    yield "CommRelay", (turn(arc(32, 27, 22, 0, 180, 8) | box(29, 22, 35, 47)
                             | circ(32, 19, 6), -38) | box(29, 41, 35, 56) | box(13, 53, 51, 60))
    yield "ControlRod", box(8, 4, 56, 14) | union([box(x, 11, x+8, 59) for x in (12, 28, 44)])
    yield "DeformableNozzle", (box(12, 5, 52, 13) | poly(16, 17, 48, 17, 40, 34, 53, 57, 11, 57, 24, 34)) - box(25, 41, 39, 60)
    yield "ElectronPump", (ring(30, 33, 24, 9) | circ(30, 33, 8) | box(30, 9, 61, 20) | box(43, 47, 53, 60))
    yield "GraviticLaminate", union([poly(3, y, 32, y+11, 61, y, 61, y+8, 32, y+19, 3, y+8) for y in (7, 23, 39)])
    yield "GravityInducer", ring(32, 32, 26, 6) | circ(32, 32, 10) | ticks(4)
    yield "HelicalEqualizer", union([oval(32,y,24,10) - oval(32,y,17,4) for y in (14, 32, 50)])
    wafer = circ(32, 32, 27) - box(8, 53, 56, 65)
    yield "IndiciteWafer", wafer - path((9, 33), (27, 33), (27, 15)) - path((39, 49), (39, 31), (57, 31))
    yield "SemimetalWafer", wafer - union([box(i, 3, i+5, 54) | box(4, i, 60, i+5) for i in (20, 39)])
    magnet = (arc(32, 33, 19, 0, 180, 14) | box(6, 6, 20, 34) | box(44, 6, 58, 34)) - box(4, 16, 60, 21)
    yield "IsocenteredMagnet", magnet
    yield "RothiciteMagnet", magnet | poly(32, 7, 40, 21, 32, 35, 24, 21)
    yield "SupercooledMagnet", turn(magnet, 180) | translate(scale(ticks(6) | circ(32, 32, 15), .42, .42), yoff=9)
    yield "IsotopicCoolant", orbit(box(29, 3, 35, 34) | path((23, 11), (32, 20), (41, 11), w=5), 6)
    yield "MagPressureTank", (rbox(13, 12, 51, 61, 13) | box(28, 4, 36, 15) | box(21, 3, 43, 9)) - box(11, 28, 53, 34)
    yield "MicrosecondRegulator", (ring(32, 36, 23, 7) | box(28, 6, 36, 14) | box(21, 2, 43, 8)
                                   | path((32, 36), (41, 25)) | circ(32, 36, 5))
    holes = union([circ(x,y,4.5) for x in (17,32,47) for y in (17,32,47)])
    yield "MolecularSieve", rbox(5, 5, 59, 59, 9) - holes
    yield "SubstrateMoleculeSieve", circ(32, 32, 29) - holes
    yield "Monopropellant", (poly(30, 4, 43, 22, 38, 30, 49, 22, 58, 42, 47, 58, 18, 58, 6, 42, 14, 24, 20, 35)
                            - drop(31, 51, 10))
    yield "NeutralCapacitor", (box(6, 7, 58, 14) | box(9, 18, 55, 43) | box(16, 40, 23, 61)
                               | box(41, 40, 48, 54)) - box(20, 27, 44, 34)
    yield "NuclearFuelRod", (orbit(Polygon([(32,32)]+arc_pts(32,32,29,-30,30)),3)-circ(32,32,12)) | circ(32,32,7)
    yield "VytiniumFuelRod", (box(16, 4, 48, 12) | box(16, 52, 48, 60)
                               | union([box(x, 16, x+6, 48) for x in (18, 29, 40)]))
    yield "ParamagnonConductor", (path((6, 32), (58, 32), w=8)
                                   | union([rbox(x, 10, x+8, 54, 3) for x in (13, 28, 43)]))
    yield "PlasmaIgniter", burst(8, 29, 14) - circ(32, 32, 6)
    yield "PositronBattery", (rbox(12, 10, 52, 60, 6) | box(22, 3, 42, 11)) - box(19, 30, 45, 38) - box(28, 21, 36, 47)
    yield "PowerCircuit", (ticks(8) | rbox(11, 11, 53, 53, 6)) - poly(34, 15, 20, 35, 30, 35, 27, 49, 45, 27, 34, 27)
    yield "QuasiNeutralizer", ring(32, 32, 27, 8) | box(18, 28, 46, 36)
    yield "ReactiveGauge", arc(32, 36, 25, 145, 395, 8) | circ(32, 36, 8) | path((32, 36), (44, 24)) | box(14, 53, 50, 59)
    yield "RegenerativeIlluminator", (circ(32, 24, 21) | box(20, 37, 44, 49) | box(23, 53, 41, 60)) - path((23, 22), (32, 32), (41, 22))
    yield "SterileNanotubes", union([turn(ring(32, 15, 11, 5) | box(27, 27, 37, 33), a) for a in (0, 120, 240)])
    shield = poly(6, 12, 32, 4, 58, 12, 54, 39, 32, 61, 10, 39)
    yield "StimulatedShielding", shield - path((17, 31), (28, 42), (47, 20), w=7)
    yield "StochasticEmitter", circ(12, 52, 8) | union([arc(12, 52, r, -90, 0, 7) for r in (20, 33, 46)])
    yield "TasineSuperconductor", union([turn(box(8, y, 56, y+7), -32) for y in (13, 28, 43)])
    yield "TauGradeRheostat", (ring(32, 32, 23, 10) | path((32,32),(48,16),w=7)) - box(24,48,40,60)
    yield "ThreadLogicCircuit", union([turn(path((6, 10), (30, 34), (30, 54)) | circ(30, 54, 7), 180*i) for i in (0,1)])
    yield "VacGradeExplosive", (circ(30, 38, 22) | box(22, 10, 38, 21) | path((30,14),(41,6),(55,12)))
    yield "VerylExplosive", burst(10, 31, 18) - box(28, 17, 36, 35) - circ(32, 43, 4)
    yield "ZeroWire", union([oval(32,y,23,12)-oval(32,y,16,6) for y in (19,32,45)]) | path((53, 45),(59, 56))
    yield "ZeroGGimbal", ring(32, 32, 28, 6) | turn(oval(32,32,12,25)-oval(32,32,6,19), 35)


def main():
    glyphs = {}
    for group in (organic, inorganic, manufactured):
        for name, shape in group():
            assert name not in glyphs and shape.is_valid and box(0, 0, 64, 64).covers(shape), name
            glyphs[name] = lambda shape=shape: shape

    lines = [
        "; Generated by tools/icons/build_resources.py from resources.csv.",
        "; Each material keeps its StarUI tag. Harvest variants share the material's icon.",
        "[Variants]",
        "rorg|rflo|rsol|rman|misc + type:MISC & name:Resin|Resin (*) = StarUIResources.Resin | Tags.Leaf, F5AC42",
        "",
        "[ItemIcons]",
    ]
    ids = set()
    used = {"Resin"}
    with Path(__file__).with_name("resources.csv").open(encoding="utf8", newline="") as source:
        for row in csv.DictReader(source):
            form = int(row["FormID"], 16)
            icon = row["Icon"]
            color = row["Color"]
            assert 0 < form < 0x1000000 and form not in ids, row
            assert icon in glyphs and re.fullmatch("[0-9A-F]{6}", color), row
            ids.add(form)
            used.add(icon)
            fallback = FALLBACK[row["Tag"]]
            lines.append(f"Starfield.esm|{form:X} = {PACKAGE}.{icon} | {fallback}, {color} ; {row['Name']}")
    assert len(ids) == 407, "Check the resource manifest for missing or additional forms"
    assert used == set(glyphs), set(glyphs) - used
    build(DATA / f"Interface/StarUIInjector/{PACKAGE}.swf", glyphs, PACKAGE)
    output = DATA / "SFSE/Plugins/StarUIInjector/Resources.ini"
    output.write_text("\n".join(lines) + "\n", encoding="utf8", newline="\n")
    print(f"{len(glyphs)} icons, {len(ids)} resources")


if __name__ == "__main__":
    main()
