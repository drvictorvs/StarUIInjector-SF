"""The icons of StarUI Injector's icon library, as shapely silhouettes in StarUI's 64x64 design grid (y down)."""
import math
from shapely.geometry import Polygon, Point, LineString, box, MultiPolygon
from shapely.ops import unary_union
from shapely import affinity

R = 16  # circle resolution (segments per quarter)


def rbox(x0, y0, x1, y1, r):
    return box(x0 + r, y0 + r, x1 - r, y1 - r).buffer(r, quad_segs=R)


def circ(x, y, r):
    return Point(x, y).buffer(r, quad_segs=R)


def stroke(pts, w, cap="round"):
    return LineString(pts).buffer(w / 2, quad_segs=R, cap_style=cap, join_style="round")


def arc_pts(cx, cy, r, a0, a1, n=24):
    return [(cx + r * math.cos(math.radians(a0 + (a1 - a0) * i / n)), cy + r * math.sin(math.radians(a0 + (a1 - a0) * i / n))) for i in range(n + 1)]


def drop(cx, cy, r):
    """Liquid drop: circle of radius r centered at (cx, cy) with a point above."""
    tip = (cx, cy - r * 2.15)
    c = circ(cx, cy, r)
    a = math.asin(r / (r * 2.15))  # tangent angle
    t1 = (cx - r * math.cos(a), cy - r * math.sin(a))
    t2 = (cx + r * math.cos(a), cy - r * math.sin(a))
    return unary_union([c, Polygon([tip, t1, (cx, cy), t2])])


# ------------------------------------------------------------------ fuel
def jerry_can():
    body = Polygon([(16, 16), (26, 8), (50, 8), (54, 12), (54, 58), (50, 62), (18, 62), (14, 58), (14, 18)]).buffer(2, quad_segs=R).buffer(-2, quad_segs=R)
    spout = stroke([(19, 15), (10, 6)], 7, cap="flat")
    cap = rbox(4, 1, 13, 7, 2)
    cap = affinity.rotate(cap, -45, origin=(9, 5))
    handle_out = rbox(30, 2, 50, 14, 4)
    handle_in = rbox(34, 5.5, 46, 10.5, 2)
    can = unary_union([body, spout, cap, handle_out]).difference(handle_in)
    return can


def fuel_can():
    can = jerry_can()
    return can.difference(drop(34, 43, 8.5))


def fuel_can_empty():
    can = jerry_can()
    body_in = Polygon([(19.5, 19), (27.5, 13), (49.5, 13), (49.5, 57.5), (18.5, 57.5), (18.5, 20)]).buffer(1.5, quad_segs=R).buffer(-1.5, quad_segs=R)
    return can.difference(body_in)


# ------------------------------------------------------------------ siphon case
def fuel_case():
    body = rbox(4, 18, 60, 56, 6)
    handle = rbox(22, 8, 42, 22, 4).difference(rbox(26.5, 12, 37.5, 22.5, 1.5))
    latches = [rbox(11, 15, 17, 22, 1.5), rbox(47, 15, 53, 22, 1.5)]
    case = unary_union([body, handle] + latches)
    seam = box(4, 29, 60, 31.5)
    case = case.difference(seam)
    return case.difference(drop(32, 44, 6.5))


# ------------------------------------------------------------------ payloads
def flame():
    pts = []
    # outer flame outline (polar-ish hand shape)
    outer = [(32, 2), (38, 14), (47, 22), (52, 32), (52, 44), (46, 55), (36, 61), (28, 61), (18, 55), (12, 44), (12, 34), (16, 24), (21, 30), (23, 22), (27, 12)]
    f = Polygon(outer).buffer(3, quad_segs=R).buffer(-3, quad_segs=R)
    inner = Polygon([(32, 30), (37, 38), (41, 45), (40, 53), (34, 57), (30, 57), (24, 53), (23, 46), (27, 40), (29, 44)]).buffer(1.5, quad_segs=R).buffer(-1.5, quad_segs=R)
    return f.difference(inner)


def snowflake():
    parts = []
    for k in range(6):
        a = math.radians(90 + k * 60)
        ux, uy = math.cos(a), -math.sin(a)
        parts.append(stroke([(32, 32), (32 + 28 * ux, 32 + 28 * uy)], 5.5))
        for d, l in ((14, 9), (21, 7)):
            bx, by = 32 + d * ux, 32 + d * uy
            for s in (-1, 1):
                b = a + s * math.radians(45)
                parts.append(stroke([(bx, by), (bx + l * math.cos(b), by - l * math.sin(b))], 4.5))
    return unary_union(parts).union(circ(32, 32, 6))


def hazard():
    tri = Polygon([(32, 5), (61, 57), (3, 57)]).buffer(4, quad_segs=R, join_style="round").buffer(-1, quad_segs=R)
    bang = unary_union([rbox(28.5, 20, 35.5, 42, 3.5), circ(32, 49, 4)])
    return tri.difference(bang)


# ------------------------------------------------------------------ claim beacon
def claim_beacon():
    pole = rbox(15, 10, 21, 58, 2)
    base = rbox(6, 54, 30, 61, 3)
    flag = Polygon([(21, 11), (48, 11), (41, 21), (48, 31), (21, 31)]).buffer(1.2, quad_segs=R).buffer(-1.2, quad_segs=R)
    tip = circ(18, 7, 4.5)
    arcs = []
    for r, w in ((10, 4), (18, 4)):
        arcs.append(stroke(arc_pts(18, 7, r, -60, -5, 16), w))
    shape = unary_union([pole, base, flag, tip])
    # keep arcs clear of the flag with a small gap
    arcs_u = unary_union(arcs).difference(shape.buffer(2.5, quad_segs=R))
    return unary_union([shape, arcs_u])


# ------------------------------------------------------------------ ship remote
def ship_remote():
    ship = Polygon([(24, 12), (29, 22), (30, 34), (40, 42), (40, 50), (30, 48), (28, 56), (20, 56), (18, 48), (8, 50), (8, 42), (18, 34), (19, 22)]).buffer(1.5, quad_segs=R).buffer(-1.5, quad_segs=R)
    window = Polygon([(24, 20), (26.5, 26), (21.5, 26)])
    ship = ship.difference(window)
    flames = unary_union([rbox(19, 57.5, 23, 62, 2), rbox(25, 57.5, 29, 62, 2)])
    arcs = [stroke(arc_pts(40, 24, r, -90, 0, 18), 4.5) for r in (8, 16)]
    dot = circ(40, 24, 3.5)
    return unary_union([ship, flames, dot] + arcs)


# ------------------------------------------------------------------ crew
def person(cx, top, s):
    head = circ(cx, top + 9 * s, 8 * s)
    body = Polygon([(cx - 15 * s, top + 40 * s), (cx - 15 * s, top + 31 * s), (cx - 11 * s, top + 22 * s), (cx + 11 * s, top + 22 * s), (cx + 15 * s, top + 31 * s), (cx + 15 * s, top + 40 * s)]).buffer(4 * s, quad_segs=R).buffer(-4 * s, quad_segs=R)
    return unary_union([head, body])


def crew():
    left = person(14, 12, 0.82)
    right = person(50, 12, 0.82)
    mid = person(32, 18, 1.08)
    gap = mid.buffer(3, quad_segs=R)
    return unary_union([left.difference(gap), right.difference(gap), mid])


# ------------------------------------------------------------------ ray gun
def ray_gun():
    body = Polygon([(10, 22), (30, 18), (40, 22), (40, 36), (30, 40), (10, 36), (6, 29)]).buffer(3, quad_segs=R).buffer(-3, quad_segs=R)
    dome = circ(22, 21, 8)
    barrel = rbox(38, 25, 54, 33, 2)
    rings = unary_union([rbox(42, 21, 45, 37, 1.2), rbox(48, 22.5, 51, 35.5, 1.2)])
    emitter = unary_union([Polygon([(53, 24), (60, 20), (60, 38), (53, 34)]), circ(61, 29, 2.5)])
    grip = Polygon([(14, 34), (26, 34), (24, 56), (12, 56)]).buffer(2.5, quad_segs=R).buffer(-2.5, quad_segs=R)
    guard = stroke([(26, 37), (31, 46), (24, 48)], 3.5)
    gun = unary_union([body, dome, barrel, rings, emitter, grip, guard])
    window = circ(22, 21, 3.5)
    groove = box(8, 28.5, 38, 30.5)
    return gun.difference(window).difference(groove)


# ------------------------------------------------------------------ sliders
def sliders():
    parts = []
    for y, k in ((14, 40), (32, 20), (50, 32)):
        bar = rbox(6, y - 3, 58, y + 3, 3)
        knob = circ(k, y, 8.5)
        parts.append(bar.difference(circ(k, y, 11.5)))
        parts.append(knob.difference(circ(k, y, 4)))
    return unary_union(parts)


# ------------------------------------------------------------------ apparel
def pants():
    waist = rbox(13, 4, 51, 12, 1.5)
    legs = Polygon([(13, 14), (51, 14), (55, 60), (37.5, 60), (32, 27), (26.5, 60), (9, 60)])
    legs = legs.buffer(1.2, quad_segs=R).buffer(-1.2, quad_segs=R)
    fly = stroke([(32, 14), (32, 22)], 2.4, cap="flat")
    return unary_union([waist, legs]).difference(fly)


def shirt():
    outline = [(23, 4), (6, 12), (2, 26), (12, 30), (15, 23), (15, 60), (49, 60), (49, 23), (52, 30), (62, 26), (58, 12), (41, 4)]
    body = Polygon(outline).buffer(1.5, quad_segs=R).buffer(-1.5, quad_segs=R)
    neck = Point(32, 2).buffer(9.5, quad_segs=R)
    return body.difference(neck)


def hat():
    brim = affinity.scale(Point(32, 45).buffer(1, quad_segs=R * 2), 30, 7)
    crown = Polygon([(16, 44), (18, 22), (24, 15), (32, 19), (40, 15), (46, 22), (48, 44)])
    crown = crown.buffer(3, quad_segs=R).buffer(-3, quad_segs=R)
    band = Polygon([(10, 35), (54, 35), (54, 38.5), (10, 38.5)])
    return unary_union([brim, crown]).difference(band)


def watch():
    strap_top = Polygon([(23, 2), (41, 2), (42, 17), (22, 17)])
    strap_bottom = Polygon([(22, 47), (42, 47), (41, 62), (23, 62)])
    case = circ(32, 32, 18)
    crown = rbox(48, 28.5, 54, 35.5, 1.5)
    face = circ(32, 32, 13.5)
    hands = unary_union([stroke([(32, 32), (32, 22)], 3.2), stroke([(32, 32), (39.5, 32)], 3.2), circ(32, 32, 2.6)])
    return unary_union([strap_top, strap_bottom, case, crown]).difference(face).union(hands)


def glasses():
    def lens(x0, x1):
        outer = rbox(x0, 23, x1, 43, 7)
        inner = rbox(x0 + 4, 27, x1 - 4, 39, 3.5)
        return outer.difference(inner)
    bridge = stroke(arc_pts(32, 30, 5.5, 200, 340), 3.6, cap="flat")
    temple_l = stroke([(3, 27), (1, 22)], 3.6)
    temple_r = stroke([(61, 27), (63, 22)], 3.6)
    return unary_union([lens(2, 28.5), lens(35.5, 62), bridge, temple_l, temple_r])



BOOT_SVG_PATH = (
    "M512,325.646c0-45.698-37.178-82.876-82.876-82.876h-27.106v64.415c0,10.191-8.262,18.453-18.453,18.453"
    "c-10.191,0-18.453-8.262-18.453-18.453V242.77h-36.905v64.415c0,10.191-8.262,18.453-18.453,18.453"
    "c-10.191,0-18.453-8.262-18.453-18.453c0-8.429,0-118.222,0-163.047h7.504c10.191,0,18.453-8.262,18.453-18.453V34.571"
    "c0-10.191-8.262-18.453-18.453-18.453H18.453C8.262,16.118,0,24.38,0,34.571v91.115c0,10.191,8.262,18.453,18.453,18.453h7.504"
    "v84.264l157.671,157.671h-52.191L25.957,280.592c0,10.946,0,187.661,0,196.838c0,10.191,8.262,18.453,18.453,18.453h449.14"
    "c10.191,0,18.453-8.262,18.453-18.453C512,473.67,512,329.22,512,325.646z M36.905,107.233v-54.21h243.449v54.21"
    "C272.228,107.233,54.963,107.233,36.905,107.233z M475.096,458.979h-0.001H62.862v-36c6.741,0,404.573,0,412.235,0V458.979z"
)


def svg_shape(path_d, size, margin=2.0, samples=24):
    """An SVG path (even-odd fill) as a silhouette in the 64 grid: fitted into [margin, 64 - margin], centered."""
    from svgpathtools import parse_path
    path = parse_path(path_d)
    shape = None
    for sub in path.continuous_subpaths():
        pts = []
        for seg in sub:
            n = 1 if seg.__class__.__name__ == "Line" else samples
            pts.extend((seg.point(t / n).real, seg.point(t / n).imag) for t in range(n))
        poly = Polygon(pts).buffer(0)
        shape = poly if shape is None else shape.symmetric_difference(poly)
    x0, y0, x1, y1 = shape.bounds
    scale = (64 - 2 * margin) / max(x1 - x0, y1 - y0)
    shape = affinity.scale(shape, scale, scale, origin=(0, 0))
    x0, y0, x1, y1 = shape.bounds
    return affinity.translate(shape, 32 - (x0 + x1) / 2, 32 - (y0 + y1) / 2)


def boots():
    # SVG Repo's "boot boots" icon (512x512): its outline minus the cuff and sole bands, scaled into
    # the 64 grid.
    return svg_shape(BOOT_SVG_PATH, 512.0, margin=3)


# ------------------------------------------------------------------ AI Settled Systems
def sparkle(cx, cy, r, waist=0.28):
    """Four-pointed star."""
    pts = []
    for k in range(8):
        a = math.radians(-90 + k * 45)
        rr = r if k % 2 == 0 else r * waist
        pts.append((cx + rr * math.cos(a), cy + rr * math.sin(a)))
    return Polygon(pts).buffer(0.8, quad_segs=R).buffer(-0.8, quad_segs=R)


def bubble(x0, y0, x1, y1, r, tail):
    """Speech bubble: a rounded box with a tail (three points, the middle one the tip)."""
    return unary_union([rbox(x0, y0, x1, y1, r), Polygon(tail).buffer(1, quad_segs=R).buffer(-1, quad_segs=R)])


def ai_chat():
    b = bubble(3, 5, 61, 47, 12, [(13, 44), (9, 60), (29, 44)])
    stars = unary_union([sparkle(29, 26, 15), sparkle(47, 15, 6.5)])
    return b.difference(stars.buffer(0.6, quad_segs=R))


def chat_log():
    back = bubble(18, 3, 61, 33, 9, [(46, 31), (55, 42), (53, 31)])
    front = bubble(3, 17, 47, 50, 10, [(11, 48), (8, 61), (25, 48)])
    lines = unary_union([rbox(11, 26.5, 39, 30.5, 2), rbox(11, 35, 31, 39, 2)])
    return unary_union([back.difference(front.buffer(3, quad_segs=R)), front.difference(lines)])


def parcel():
    top, right, bottom, left = (32, 4), (60, 18), (32, 32), (4, 18)
    drop_ = 28
    box_ = Polygon([top, right, (60, 18 + drop_), (32, 32 + drop_), (4, 18 + drop_), left]).buffer(1.5, quad_segs=R).buffer(-1.5, quad_segs=R)
    edges = stroke([left, bottom, right], 2.6).union(stroke([bottom, (32, 32 + drop_)], 2.6))
    # tape over the lid, down the front
    tape = unary_union([Polygon([(15, 12.5), (21, 9.5), (49, 23.5), (43, 26.5)]),
                        Polygon([(43, 26.5), (49, 23.5), (49, 37.5), (43, 40.5)])])
    tape_edges = unary_union([stroke([(15, 12.5), (43, 26.5), (43, 40.5)], 1.6), stroke([(21, 9.5), (49, 23.5), (49, 37.5)], 1.6)])
    return box_.difference(edges).difference(tape_edges).union(tape.difference(edges))


# ------------------------------------------------------------------ jetpack
def jetpack():
    tanks = unary_union([rbox(6, 4, 24, 42, 9), rbox(40, 4, 58, 42, 9)])
    plate = rbox(21, 10, 43, 38, 4)
    pack = unary_union([tanks, plate]).difference(unary_union([box(23.2, 6, 24.8, 40), box(39.2, 6, 40.8, 40)]))
    pack = pack.difference(rbox(27, 16, 37, 21, 1.5)).difference(rbox(27, 25, 37, 30, 1.5))
    nozzles = unary_union([Polygon([(9, 42), (21, 42), (19, 48), (11, 48)]), Polygon([(43, 42), (55, 42), (53, 48), (45, 48)])])
    flames = unary_union([affinity.rotate(drop(15, 51, 4.5), 180, origin=(15, 51)), affinity.rotate(drop(49, 51, 4.5), 180, origin=(49, 51))])
    return unary_union([pack, nozzles, flames])


# ------------------------------------------------------------------ more apparel
def jacket():
    outline = [(22, 4), (8, 10), (3, 24), (2, 57), (12, 59), (14, 30), (15, 60), (49, 60), (50, 30), (52, 59), (62, 57), (61, 24), (56, 10), (42, 4)]
    body = Polygon(outline).buffer(1.5, quad_segs=R).buffer(-1.5, quad_segs=R)
    neck = Polygon([(24, 2), (40, 2), (32, 26)])                       # V neck down to the closure
    opening = box(31, 24, 33, 61)                                       # the open front
    lapels = unary_union([stroke([(22, 5), (29, 25)], 2.2), stroke([(42, 5), (35, 25)], 2.2)])
    arms = unary_union([stroke([(14, 30), (13.5, 58)], 1.8), stroke([(50, 30), (50.5, 58)], 1.8)])
    pockets = unary_union([rbox(19, 44, 27, 46.5, 1), rbox(37, 44, 45, 46.5, 1)])
    return body.difference(unary_union([neck, opening, lapels, arms, pockets]))


def necklace():
    chain = stroke([(9 + 46 * i / 32, 5 + 34 * math.sin(math.pi * i / 32)) for i in range(33)], 3.6)
    clasp = rbox(28, 38, 36, 44, 2)
    gem = affinity.rotate(rbox(23, 44, 41, 62, 3), 45, origin=(32, 53))
    gem = affinity.scale(gem, 0.78, 1.0, origin=(32, 53))
    facet = Polygon([(32, 46), (38, 53), (32, 60), (26, 53)]).exterior.buffer(0.9)
    return unary_union([chain.difference(rbox(27, 36, 37, 46, 2).buffer(1.6)), clasp, gem.difference(facet)])


def mask():
    face = unary_union([affinity.scale(circ(32, 27, 1), 24, 24), Polygon([(10, 30), (54, 30), (44, 52), (20, 52)])]).buffer(2, quad_segs=R).buffer(-2, quad_segs=R)
    eyes = unary_union([affinity.rotate(affinity.scale(circ(21, 24, 1), 7.5, 6), -12, origin=(21, 24)),
                        affinity.rotate(affinity.scale(circ(43, 24, 1), 7.5, 6), 12, origin=(43, 24))])
    snout = rbox(22, 40, 42, 63, 6)
    filt = circ(32, 53, 5.5)
    straps = unary_union([stroke([(9, 22), (2, 18)], 4), stroke([(55, 22), (62, 18)], 4)])
    head = unary_union([face, straps]).difference(eyes).difference(snout.buffer(2.2, quad_segs=R))
    return unary_union([head, snout.difference(filt.exterior.buffer(1.1)).difference(rbox(30, 51, 34, 55, 1))])


def headphones():
    band = stroke(arc_pts(32, 36, 25, 180, 360, 32), 5.5, cap="flat")
    cups = unary_union([rbox(4, 32, 18, 60, 5), rbox(46, 32, 60, 60, 5)])
    pads = unary_union([rbox(17, 36, 21, 56, 1.5), rbox(43, 36, 47, 56, 1.5)])
    return unary_union([band, cups, pads])


def belt():
    strap = rbox(1, 25, 63, 39, 3)
    frame = rbox(20, 17, 44, 47, 5)
    hole = rbox(25, 22, 39, 42, 2.5)
    prong = rbox(30, 30, 46, 34, 1.5)
    holes = unary_union([circ(x, 32, 2) for x in (51, 57)])
    shape = strap.difference(frame.buffer(1.6)).difference(holes)
    return unary_union([shape, frame.difference(hole), prong])


def gloves():
    palm = rbox(14, 28, 46, 52, 7)
    fingers = unary_union([rbox(x, top, x + 7, 34, 3.5) for x, top in ((14.5, 10), (22.5, 5), (30.5, 6), (38.5, 12))])
    thumb = affinity.rotate(rbox(44, 24, 52, 44, 4), -35, origin=(46, 42))
    cuff = rbox(13, 50, 45, 62, 2)
    gaps = unary_union([box(x - 0.7, 8, x + 0.7, 30) for x in (22, 30, 38)])
    hand = unary_union([palm, fingers, thumb]).difference(gaps)
    return unary_union([hand.difference(cuff.buffer(1.8)), cuff])


def backpack():
    body = rbox(12, 12, 52, 62, 9)
    handle = rbox(24, 3, 40, 16, 5).difference(rbox(28, 7, 36, 16, 2))
    pocket = rbox(18, 36, 46, 56, 5)
    flap = stroke([(18, 42), (46, 42)], 2.2, cap="flat")
    straps = unary_union([rbox(17, 12, 21, 34, 1.5), rbox(43, 12, 47, 34, 1.5)])
    bag = unary_union([body, handle]).difference(pocket.exterior.buffer(1.1)).difference(flap)
    return bag.difference(straps.exterior.buffer(0.9) if hasattr(straps, "exterior") else unary_union([g.exterior.buffer(0.9) for g in straps.geoms]))


def cyber_arm():
    forearm = rbox(20, 36, 44, 63, 5)
    plates = unary_union([box(18, y, 46, y + 2) for y in (44, 52)])
    wrist = circ(32, 33, 9)
    socket = circ(32, 33, 4)
    def finger(x0, y0, x1, y1, x2, y2):
        seg = unary_union([stroke([(x0, y0), (x1, y1)], 6.5), stroke([(x1, y1), (x2, y2)], 5.5)])
        knuckle = circ(x1, y1, 1.6)
        return seg.difference(knuckle)
    fingers = unary_union([finger(25, 28, 16, 16, 15, 6), finger(32, 25, 32, 12, 32, 2), finger(39, 28, 48, 16, 49, 6)])
    thumb = finger(41, 36, 52, 32, 60, 24)
    hand = unary_union([fingers, thumb]).difference(wrist.buffer(1.8))
    return unary_union([forearm.difference(plates).difference(wrist.buffer(1.8)), wrist.difference(socket), hand])


# ------------------------------------------------------------------ status
def blocked():
    ring = circ(32, 32, 29).difference(circ(32, 32, 21.5))
    bar = affinity.rotate(rbox(6, 28.25, 58, 35.75, 1.5), -45, origin=(32, 32))
    return unary_union([ring, bar.intersection(circ(32, 32, 26))])


# ------------------------------------------------------------------ weapons by damage
# A silhouette per weapon kind (facing right, leaving the bottom right corner free) and a badge per
# damage family in that corner: physical (a cartridge), energy (a bolt), particle (an atom), EM (a magnet).
def smooth(geom, r=1.2):
    return geom.buffer(r, quad_segs=R).buffer(-r, quad_segs=R)


def pistol_shape():
    slide = rbox(5, 11, 58, 23, 2.5)
    frame = rbox(18, 20, 50, 28, 2)
    grip = smooth(Polygon([(10, 21), (27, 21), (20, 54), (3, 52)]), 2.5)
    guard = stroke([(27, 27), (28, 35), (37, 35), (39, 27)], 3.2)
    body = unary_union([slide, frame, grip, guard])
    cuts = unary_union([box(44, 14.5, 55, 16.5), box(9, 15, 11.5, 19), box(13.5, 15, 16, 19)])
    return body.difference(cuts)


def rifle_shape():
    stock = smooth(Polygon([(1, 18), (14, 19), (16, 28), (14, 35), (1, 40)]), 1.5)
    receiver = rbox(12, 18, 44, 30, 2.5)
    handguard = rbox(40, 18.5, 55, 29.5, 2)
    barrel = rbox(52, 21.5, 63.5, 26.5, 1.5)
    mag = smooth(Polygon([(26, 29), (34, 29), (32, 45), (23, 43)]), 1.2)
    grip = smooth(Polygon([(15, 29), (22, 29), (19, 41), (12, 41)]), 1.5)
    scope = rbox(17, 8, 39, 15, 3)
    mount = box(24, 14, 32, 19)
    body = unary_union([stock, receiver, handguard, barrel, mag, grip, scope, mount])
    cuts = unary_union([box(43, 22, 52, 23.6), box(43, 25, 52, 26.6), box(14.5, 23, 15.8, 31)])
    return body.difference(cuts)


def shotgun_shape():
    stock = smooth(Polygon([(1, 25), (14, 21), (16, 30), (2, 39)]), 1.5)
    receiver = rbox(12, 19, 33, 31, 2.5)
    barrel = rbox(30, 19.5, 63.5, 24.5, 1.5)
    tube = rbox(30, 25.5, 58, 29.5, 1.5)
    pump = rbox(36, 24, 51, 33, 2.5)
    grip = smooth(Polygon([(14, 30), (21, 30), (18, 41), (11, 41)]), 1.5)
    body = unary_union([stock, receiver, barrel, tube, pump, grip])
    cuts = unary_union([box(38.5, 26, 39.7, 31.5), box(42, 26, 43.2, 31.5), box(45.5, 26, 46.7, 31.5)])
    return body.difference(cuts)


def heavy_shape():
    tube = rbox(5, 13, 55, 29, 7)
    flare = smooth(Polygon([(51, 13), (63.5, 9), (63.5, 33), (51, 29)]), 1)
    rear = rbox(0.5, 15, 9, 27, 2)
    grips = unary_union([smooth(Polygon([(19, 27), (26, 27), (25, 41), (18, 41)]), 1.5),
                         smooth(Polygon([(33, 27), (40, 27), (39, 38), (32, 38)]), 1.5)])
    sight = rbox(27, 6, 36, 14, 1.5)
    body = unary_union([tube, flare, rear, grips, sight])
    cuts = unary_union([box(12, 14.5, 13.4, 27.5), box(44, 14.5, 45.4, 27.5)])
    return body.difference(cuts)


BADGE = (52, 51)


def badge_physical():
    cx, cy = BADGE
    tip = affinity.scale(circ(cx, cy - 5, 1), 5.5, 9).intersection(box(cx - 6, cy - 14, cx + 6, cy - 5))
    bullet = unary_union([tip, box(cx - 5.5, cy - 5.5, cx + 5.5, cy - 3)])
    case = unary_union([box(cx - 5.5, cy - 1.5, cx + 5.5, cy + 9), rbox(cx - 6.5, cy + 8, cx + 6.5, cy + 12, 1)])
    return unary_union([bullet, case])


def badge_energy():
    cx, cy = BADGE
    return smooth(Polygon([(cx + 4, cy - 13), (cx - 8, cy + 2), (cx - 1, cy + 2), (cx - 5, cy + 12),
                           (cx + 9, cy - 4), (cx + 1.5, cy - 4), (cx + 6, cy - 13)]), 0.8)


def badge_particle():
    cx, cy = BADGE
    ring = lambda a: affinity.rotate(affinity.scale(circ(cx, cy, 1), 12, 5), a, origin=(cx, cy))
    orbit = lambda a: ring(a).difference(affinity.rotate(affinity.scale(circ(cx, cy, 1), 9.6, 2.8), a, origin=(cx, cy)))
    return unary_union([orbit(45), orbit(-45), circ(cx, cy, 3.6)])


def badge_em():
    cx, cy = BADGE
    u = stroke(arc_pts(cx, cy - 3, 7.5, 0, 180), 6.5, cap="flat")
    legs = unary_union([box(cx - 10.75, cy - 12, cx - 4.25, cy - 3), box(cx + 4.25, cy - 12, cx + 10.75, cy - 3)])
    magnet = unary_union([u, legs])
    poles = unary_union([box(cx - 11, cy - 9.5, cx - 4, cy - 8), box(cx + 4, cy - 9.5, cx + 11, cy - 8)])
    return magnet.difference(poles)


def with_badge(shape, badge):
    return unary_union([shape.difference(badge.buffer(3, quad_segs=R)), badge])


WEAPONS = {"Pistol": pistol_shape, "Rifle": rifle_shape, "Shotgun": shotgun_shape, "Heavy": heavy_shape}
BADGES = {"Physical": badge_physical, "Energy": badge_energy, "Particle": badge_particle, "EM": badge_em}


# ------------------------------------------------------------------ drugs, by what they do
def heart_plus():
    heart = unary_union([circ(20, 22, 13), circ(44, 22, 13), Polygon([(8.5, 28), (55.5, 28), (32, 56)])])
    heart = smooth(heart.intersection(box(0, 0, 64, 64)), 1.5)
    plus = unary_union([box(29, 16, 35, 40), box(20, 25, 44, 31)])
    return heart.difference(plus)


def kettlebell():
    handle = rbox(16, 4, 48, 30, 11).difference(rbox(23, 11, 41, 32, 6))
    bell = circ(32, 40, 19)
    base = box(18, 54, 46, 60)
    body = unary_union([handle, bell, base]).intersection(box(0, 0, 64, 60))
    return body.difference(rbox(24, 36, 40, 42, 3))


def crosshair():
    ring = circ(32, 32, 24).difference(circ(32, 32, 18))
    ticks = unary_union([box(29, 2, 35, 20), box(29, 44, 35, 62), box(2, 29, 20, 35), box(44, 29, 62, 35)])
    return unary_union([ring.difference(unary_union([box(29.5, 0, 34.5, 64), box(0, 29.5, 64, 34.5)]).buffer(1.5)), ticks, circ(32, 32, 4)])


def fist():
    knuckles = unary_union([rbox(x, 12, x + 11, 32, 5) for x in (12, 22, 32, 42)])
    palm = rbox(12, 24, 53, 50, 7)
    thumb = affinity.rotate(rbox(5, 29, 33, 40, 5.5), 8, origin=(19, 34))
    wrist = rbox(18, 48, 47, 62, 3)
    gaps = unary_union([box(x - 0.8, 10, x + 0.8, 27) for x in (22, 32, 42)])
    hand = unary_union([knuckles, palm]).difference(gaps).difference(thumb.buffer(2))
    return unary_union([hand, thumb, wrist.difference(palm.buffer(1.8))])


def shield():
    outline = smooth(Polygon([(32, 3), (56, 11), (55, 34), (46, 50), (32, 61), (18, 50), (9, 34), (8, 11)]), 3)
    inner = smooth(Polygon([(32, 10), (49, 16), (48, 33), (41, 45), (32, 53)]), 1)
    return outline.difference(inner)


def eye():
    lid = affinity.scale(circ(32, 32, 1), 29, 17).intersection(
        unary_union([affinity.scale(circ(32, 50, 1), 40, 34), affinity.scale(circ(32, 14, 1), 40, 34)]))
    lens = unary_union([circ(32, 32, 30).intersection(circ(32, 72, 52)).intersection(circ(32, -8, 52))])
    white = lens.difference(lens.buffer(-4.5))
    iris = circ(32, 32, 10).difference(circ(32, 32, 4))
    return unary_union([white, iris])


def oxygen():
    o = circ(24, 30, 19).difference(circ(24, 30, 12.5))
    two = stroke([(42, 45), (44.5, 41), (49, 40), (53, 42), (53, 46), (43, 58), (55, 58)], 4.6)
    return unary_union([o, two])


def chevrons():
    def chevron(x):
        return smooth(Polygon([(x, 10), (x + 12, 10), (x + 28, 32), (x + 12, 54), (x, 54), (x + 16, 32)]), 1)
    return unary_union([chevron(2), chevron(20), chevron(38)]).intersection(box(0, 0, 64, 64))


def eye_slash():
    e = eye()
    bar = affinity.rotate(rbox(4, 29, 60, 35, 2), -40, origin=(32, 32))
    return unary_union([e.difference(bar.buffer(3.2)), bar])


def hourglass():
    caps = unary_union([rbox(12, 3, 52, 9, 2), rbox(12, 55, 52, 61, 2)])
    glass = smooth(Polygon([(16, 9), (48, 9), (48, 14), (35, 31), (35, 33), (48, 50), (48, 55), (16, 55), (16, 50), (29, 33), (29, 31), (16, 14)]), 1.5)
    inside = smooth(Polygon([(21, 13), (43, 13), (32, 28), (32, 36), (43, 51), (21, 51), (32, 36), (32, 28)]), 0.5)
    sand = unary_union([Polygon([(25, 18), (39, 18), (32, 27)]), Polygon([(32, 40), (42, 51), (22, 51)])])
    return unary_union([caps, glass.difference(inside), sand])


def speech():
    b = bubble(3, 6, 61, 46, 12, [(14, 43), (10, 59), (28, 43)])
    dots = unary_union([circ(x, 26, 4.2) for x in (19, 32, 45)])
    return b.difference(dots)


def lightbulb():
    bulb = unary_union([circ(32, 24, 19), smooth(Polygon([(19, 34), (45, 34), (40, 46), (24, 46)]), 1)])
    base = unary_union([rbox(23, 46, 41, 51, 2), rbox(24, 53, 40, 57, 2), rbox(27, 58.5, 37, 62, 1.5)])
    filament = stroke([(26, 26), (29, 32), (32, 26), (35, 32), (38, 26)], 2.6)
    return unary_union([bulb.difference(filament.buffer(0.8)).difference(stroke([(32, 32), (32, 44)], 2.6)), base])


def pill_slash():
    pill = affinity.rotate(rbox(4, 21, 60, 43, 11), -40, origin=(32, 32))
    split = affinity.rotate(box(31, 18, 33, 46), -40, origin=(32, 32))
    bar = affinity.rotate(rbox(1, 28.5, 63, 35.5, 1.5), 50, origin=(32, 32))
    return unary_union([pill.difference(split).difference(bar.buffer(3.5)), bar]).intersection(box(0, 0, 64, 64))


def heater_shield(top=6.0, dip=4.5, half=22.0, shoulder=33.0, tip=61.0):
    """A shield with a dipping top edge, straight sides and a rounded point (as IconSortingTags' shields)."""
    left, right = 32 - half, 32 + half
    edge = [(left + 2 * half * i / 24, top + dip * math.sin(math.pi * i / 24)) for i in range(25)]
    side = []
    for i in range(1, 25):  # right side: down, then a curve into the point
        t = i / 24
        x = (1 - t) ** 2 * right + 2 * (1 - t) * t * (right - 2) + t * t * 32
        y = (1 - t) ** 2 * shoulder + 2 * (1 - t) * t * (tip - 9) + t * t * tip
        side.append((x, y))
    pts = edge + [(right, shoulder)] + side + [(64 - x, y) for x, y in reversed(side[:-1])] + [(left, shoulder)]
    return smooth(Polygon(pts), 1.5)


def energy_shield():
    """Energy resistance: the shield's rim, then a filled shield with a lightning bolt cut out of it."""
    outer = heater_shield()
    rim = outer.difference(outer.buffer(-4, quad_segs=R))
    inside = outer.buffer(-7, quad_segs=R)
    bolt = smooth(Polygon([(37, 14), (23, 37), (31, 37), (26, 54), (42, 29), (34, 29), (40, 14)]), 0.8)
    return unary_union([rim, inside.difference(bolt.buffer(1.6, quad_segs=R))])


def bandage():
    """An adhesive bandage, corner to corner: the pad outlined, holes in the ends."""
    strip = rbox(2, 21, 62, 43, 11)
    pad = rbox(22, 21, 42, 43, 1)
    holes = unary_union([circ(x, y, 1.9) for x in (10, 15) for y in (27.5, 36.5)] + [circ(x, y, 1.9) for x in (49, 54) for y in (27.5, 36.5)])
    cut = unary_union([box(19.8, 16, 22.2, 48), box(41.8, 16, 44.2, 48)])
    shape = strip.difference(cut).difference(holes)
    return affinity.rotate(shape, -45, origin=(32, 32)).intersection(box(0, 0, 64, 64))


def antibiotic():
    """Antibiotics: a pill bottle with a capsule cut out of its label."""
    cap = rbox(17, 3, 47, 13, 2.5)
    body = rbox(13, 15, 51, 61, 6)
    capsule = affinity.rotate(rbox(19, 32, 45, 44, 6), -40, origin=(32, 38))
    half = affinity.rotate(rbox(32, 34.6, 42.4, 41.4, 3.4), -40, origin=(32, 38))
    return unary_union([cap, body.difference(capsule.buffer(2.2, quad_segs=R)).union(half)])


def astra():
    """Astra: a coin with a four-pointed star."""
    ring = circ(32, 32, 29).difference(circ(32, 32, 24.5))
    return unary_union([ring, sparkle(32, 32, 20, 0.3)])


# ------------------------------------------------------------------ ammo
SEAM = 1.6  # the cut between a bullet and its case


def half_ellipse(cx, base, w, h, n=24):
    """A nose: half an ellipse w wide and h tall, standing on y = base."""
    return Polygon([(cx - w / 2 * math.cos(math.pi * i / n), base - h * math.sin(math.pi * i / n)) for i in range(n + 1)])


def ogive(cx, base, w, h, n=24):
    """A pointed (spitzer) nose: two arcs meeting at a point h above base."""
    left = [(cx - w / 2 + w / 2 * (1 - math.cos(math.pi / 2 * i / n)) ** 1.6, base - h * math.sin(math.pi / 2 * i / n)) for i in range(n + 1)]
    return Polygon(left + [(2 * cx - x, y) for x, y in reversed(left)])


def pistol_round(cx, top, bottom, w=13.0):
    """A pistol cartridge: straight case with a groove near the base, round-nose bullet."""
    seam = top + (bottom - top) * 0.42
    bullet = unary_union([half_ellipse(cx, seam - 4, w - 1.5, seam - 4 - top), box(cx - (w - 1.5) / 2, seam - 4, cx + (w - 1.5) / 2, seam)])
    case = box(cx - w / 2, seam + SEAM, cx + w / 2, bottom).difference(box(cx - w / 2 - 1, bottom - 6, cx + w / 2 + 1, bottom - 4.4))
    rim = box(cx - w / 2 + 1, bottom - 4.4, cx + w / 2 - 1, bottom - 6)
    return unary_union([bullet, case, rim])


def rifle_round(cx, top, bottom, w=12.0):
    """A rifle cartridge: bottlenecked case, pointed bullet."""
    neck_w, shoulder = w * 0.58, top + (bottom - top) * 0.40
    neck_top = shoulder - 6
    bullet = ogive(cx, neck_top - SEAM, neck_w, neck_top - SEAM - top)
    case = Polygon([(cx - w / 2, bottom), (cx - w / 2, shoulder + 3), (cx - neck_w / 2, shoulder - 1), (cx - neck_w / 2, neck_top),
                    (cx + neck_w / 2, neck_top), (cx + neck_w / 2, shoulder - 1), (cx + w / 2, shoulder + 3), (cx + w / 2, bottom)])
    case = case.difference(box(cx - w / 2 - 1, bottom - 5.6, cx + w / 2 + 1, bottom - 4.2))
    return unary_union([bullet, case])


def ammo_pistol():
    """Pistol ammo (.27, .43 Ultramag, .45 ACP, 7.5mm Whitehot): three round-nose cartridges."""
    return unary_union([pistol_round(x, 12, 58) for x in (14, 32, 50)])


def ammo_rifle():
    """Rifle ammo (7.62x39mm, 9x39mm): three bottlenecked, pointed cartridges."""
    return unary_union([rifle_round(x, 3, 61) for x in (14, 32, 50)])


def caseless_round(cx, top, bottom, w=14.0):
    """A caseless round: a square-cornered block of propellant, the bullet's tip at its top, a cap band."""
    block = box(cx - w / 2, top + 8, cx + w / 2, bottom).difference(box(cx - w / 2 - 1, top + 15, cx + w / 2 + 1, top + 16.6))
    tip = half_ellipse(cx, top + 8 - SEAM, w * 0.5, 8 - SEAM)
    return unary_union([block, tip])


def ammo_caseless():
    """Caseless ammo (7.77mm, 11mm, .50 caseless): three square blocks with the bullet's tip showing."""
    return unary_union([caseless_round(x, 8, 58) for x in (14, 32, 50)])


def ammo_ct():
    """Cased telescoped ammo (6.5mm CT): round-shouldered cylinders, the bullet's tip just showing."""
    def ct(cx, w=14.0):
        body = rbox(cx - w / 2, 16, cx + w / 2, 58, 4.5).difference(box(cx - w / 2 - 1, 50, cx + w / 2 + 1, 51.6))
        tip = half_ellipse(cx, 16 - SEAM + 0.6, 5.5, 6)
        return unary_union([body, tip])
    return unary_union([ct(x) for x in (14, 32, 50)])


def ammo_mag():
    """Magnetic accelerator ammo (the MI Arrays): three finned darts."""
    def dart(cx):
        shaft = Polygon([(cx, 3), (cx + 2.6, 12), (cx + 2.6, 46), (cx - 2.6, 46), (cx - 2.6, 12)])
        fins = Polygon([(cx - 2.6, 38), (cx - 8, 54), (cx - 8, 61), (cx + 8, 61), (cx + 8, 54), (cx + 2.6, 38)])
        fins = fins.difference(box(cx - 1.1, 50, cx + 1.1, 62))
        band = box(cx - 4.2, 22, cx + 4.2, 27)
        return unary_union([shaft, fins, band])
    return unary_union([dart(x) for x in (14, 32, 50)])


def ammo_shell():
    """Shotgun shells (12G, 15x25 CLL, caseless shells): two shells, rolled tops, brass heads."""
    def shell(cx, w=20.0):
        hull = rbox(cx - w / 2, 6, cx + w / 2, 44, 4).difference(box(cx - w / 2 - 1, 11, cx + w / 2 + 1, 12.6))
        head = unary_union([box(cx - w / 2, 44 + SEAM, cx + w / 2, 55), rbox(cx - w / 2 - 1.2, 55, cx + w / 2 + 1.2, 60, 1)])
        return unary_union([hull, head.difference(box(cx - w / 2 - 1, 50, cx + w / 2 + 1, 51.4))])
    return unary_union([shell(19), shell(45)])


def ammo_rivet():
    """Rivets (12.5mm ST Rivet): two blind rivets, mandrel, flange and sleeve."""
    def rivet(cx, top):
        pin = unary_union([box(cx - 1.8, top, cx + 1.8, top + 20), circ(cx, top + 1.5, 3)])
        flange = rbox(cx - 13, top + 20, cx + 13, top + 26, 2.5)
        sleeve = rbox(cx - 6.5, top + 26, cx + 6.5, top + 50, 2)
        return unary_union([pin, flange, sleeve.difference(box(cx - 7.5, top + 33, cx + 7.5, top + 34.4))])
    return unary_union([rivet(18, 7), rivet(46, 7)])


def ammo_grenade():
    """40mm grenades (40MM XPL): one fat round, banded projectile on a short case."""
    cx = 32
    nose = half_ellipse(cx, 26, 30, 20)
    body = box(cx - 15, 26, cx + 15, 38)
    bands = unary_union([box(cx - 16, 29, cx + 16, 30.6), box(cx - 16, 34, cx + 16, 35.6)])
    case = unary_union([box(cx - 14, 38 + SEAM, cx + 14, 55), rbox(cx - 16, 55, cx + 16, 61, 1.5)])
    return unary_union([nose, body.difference(bands), case])


def ammo_cell():
    """Laser cartridges (1.5KV and 3KV LZR): a power cell with a lightning bolt cut out."""
    cell = unary_union([rbox(14, 9, 50, 61, 5), rbox(24, 3, 40, 10, 1.5)])
    bolt = smooth(Polygon([(36, 15), (21, 38), (30, 38), (26, 56), (43, 31), (34, 31), (39, 15)]), 0.8)
    return cell.difference(bolt.buffer(1.0, quad_segs=R))


def fuse(cx, cy, length, w, angle, blades=False):
    """A cartridge fuse: a tube with a filament, capped at both ends (blade contacts on heavy ones)."""
    half = length / 2
    cap = 8.5 if not blades else 7.0
    tube = rbox(cx - half + cap - 1, cy - w / 2 + 1.5, cx + half - cap + 1, cy + w / 2 - 1.5, 1.5)
    window = rbox(cx - half + cap + 1.5, cy - w / 2 + 4, cx + half - cap - 1.5, cy + w / 2 - 4, 1)
    wire = stroke([(cx - half + cap, cy), (cx - 4, cy - w * 0.12), (cx + 4, cy + w * 0.12), (cx + half - cap, cy)], 1.6)
    caps = unary_union([rbox(cx - half + (5 if blades else 0), cy - w / 2, cx - half + cap + (5 if blades else 0), cy + w / 2, 1.5),
                        rbox(cx + half - cap - (5 if blades else 0), cy - w / 2, cx + half - (5 if blades else 0), cy + w / 2, 1.5)])
    parts = [tube.difference(window).union(wire.intersection(window)), caps]
    if blades:
        parts += [rbox(cx - half - 1, cy - w * 0.18, cx - half + 6, cy + w * 0.18, 1), rbox(cx + half - 6, cy - w * 0.18, cx + half + 1, cy + w * 0.18, 1)]
    return affinity.rotate(unary_union(parts), angle, origin=(cx, cy))


def ammo_fuse_light():
    """Light particle fuses: a slim cartridge fuse."""
    return fuse(32, 32, 74, 20, -45)


def ammo_fuse_heavy():
    """Heavy particle fuses: a thick fuse with blade contacts."""
    return fuse(32, 32, 76, 30, -45, blades=True)


def ammo_rocket():
    """Rockets (20mm Particle Rocket): a finned rocket, nose up and to the right."""
    cx = 32
    body = rbox(cx - 7, 16, cx + 7, 50, 1.5)
    nose = ogive(cx, 16 - SEAM, 14, 14)
    fins = unary_union([Polygon([(cx - 7, 38), (cx - 15, 52), (cx - 15, 60), (cx - 7, 54)]),
                        Polygon([(cx + 7, 38), (cx + 15, 52), (cx + 15, 60), (cx + 7, 54)])])
    nozzle = Polygon([(cx - 5, 50), (cx + 5, 50), (cx + 6.5, 58), (cx - 6.5, 58)])
    band = box(cx - 8, 22, cx + 8, 23.6)
    rocket = unary_union([body.difference(band), nose, fins, nozzle])
    return affinity.rotate(rocket, -45, origin=(32, 34))


# ------------------------------------------------------------------ grenades and mines
def emblem(shape, size, cx=32, cy=32):
    """A 64-unit drawing scaled to about size units across, centered on (cx, cy)."""
    x0, y0, x1, y1 = shape.bounds
    k = size / max(x1 - x0, y1 - y0)
    return affinity.translate(affinity.scale(shape, k, k, origin=((x0 + x1) / 2, (y0 + y1) / 2)), cx - (x0 + x1) / 2, cy - (y0 + y1) / 2)


def burst(cx, cy, r_out, r_in, points=8):
    pts = []
    for i in range(points * 2):
        a = math.pi * i / points - math.pi / 2
        r = r_out if i % 2 == 0 else r_in
        pts.append((cx + r * math.cos(a), cy + r * math.sin(a)))
    return smooth(Polygon(pts), 0.6)


def trefoil(cx, cy, r):
    """Three lobes round a hole, like a hazard sign: for toxic gas."""
    lobes = [circ(cx + r * 0.55 * math.cos(math.radians(a)), cy + r * 0.55 * math.sin(math.radians(a)), r * 0.42) for a in (-90, 30, 150)]
    cuts = [circ(cx + r * 0.82 * math.cos(math.radians(a)), cy + r * 0.82 * math.sin(math.radians(a)), r * 0.24) for a in (-90, 30, 150)]
    return unary_union(lobes).difference(unary_union(cuts)).difference(circ(cx, cy, r * 0.22)).union(
        circ(cx, cy, r * 0.12)).difference(unary_union([stroke([(cx, cy), (cx + r * math.cos(math.radians(a)), cy + r * math.sin(math.radians(a)))], r * 0.07) for a in (90, 210, 330)]))


def grenade_body():
    """A hand grenade, fuse up: an egg-shaped body, the fuse head, the lever down its right side and the ring."""
    body = affinity.scale(circ(30, 41, 1), 17, 20)
    head = rbox(23, 11, 37, 21, 2)
    lever = unary_union([rbox(35, 12, 47, 17, 2), Polygon([(42, 15), (47, 15), (49, 36), (45, 40), (44, 22)])])
    ring = circ(17, 13, 7).difference(circ(17, 13, 4.3))
    return unary_union([body, head, lever, ring, box(19, 14, 24, 17)])


def grenade_frag():
    """Frag grenades: the pineapple, its body cut into segments."""
    cuts = unary_union([box(10, y, 50, y + 1.6) for y in (30, 39.5, 49)] + [box(x, 20, x + 1.6, 62) for x in (21.5, 29.2, 36.9)])
    return grenade_body().difference(cuts.intersection(affinity.scale(circ(30, 41, 1), 17, 20)))


def grenade_impact():
    """Impact grenades: a banded canister under a fuse block with a red button, a guard bar running
    down its left side and round under its base."""
    body = rbox(23, 20, 47, 55, 4).difference(unary_union([box(22, 27, 48, 28.6), box(22, 47, 48, 48.6)]))
    window = rbox(28, 32, 42, 43, 1.5).difference(stroke([(29, 42), (41, 33)], 2.2))
    fuse = unary_union([rbox(26, 6, 44, 18.5, 2), Polygon([(23, 20), (47, 20), (44, 17), (26, 17)])])
    button = rbox(39, 2.5, 45, 8, 1.2)
    bar = stroke([(27, 9), (18, 13), (15, 22), (15, 50), (20, 59), (32, 62), (44, 59), (48, 54)], 3.4)
    return unary_union([body.difference(window), fuse.difference(box(24, 10, 46, 11.4)), button, bar])


def grenade_shrapnel():
    """Shrapnel grenades: a smooth grenade with a burst cut into it."""
    return grenade_body().difference(burst(30, 42, 12, 5.5))


def grenade_vortex():
    """Vortex grenades (Shattered Space): a smooth grenade with a spiral cut into it."""
    spiral = [(30 + (1.5 + 1.25 * t) * math.cos(t), 42 + (1.5 + 1.25 * t) * math.sin(t)) for t in [i * 0.15 for i in range(70)]]
    return grenade_body().difference(stroke(spiral, 2.2))


def regular(cx, cy, r, n, rot=0.0):
    return Polygon([(cx + r * math.cos(math.radians(rot + 360 * i / n)), cy + r * math.sin(math.radians(rot + 360 * i / n))) for i in range(n)])


def hex_holes(region, r, pitch):
    """A honeycomb of hexagonal holes that fit inside region."""
    cells = []
    x0, y0, x1, y1 = region.bounds
    row = 0
    y = y0
    while y <= y1:
        x = x0 + (pitch / 2 if row % 2 else 0)
        while x <= x1:
            cell = regular(x, y, r, 6, 30)
            if region.contains(cell):
                cells.append(cell)
            x += pitch
        y += pitch * math.sqrt(3) / 2
        row += 1
    return unary_union(cells)


def mine_round(top):
    """The round mines (inferno, toxic gas, stun), seen from above: a domed disc with its rim, the
    carrying handle looping out at the front left, and the top's pattern cut in."""
    cx, cy = 35, 29
    disc = circ(cx, cy, 26)
    rim = circ(cx, cy, 20.5).difference(circ(cx, cy, 18.9))
    loop = circ(cx, cy, 33).difference(circ(cx, cy, 28.6))
    handle = loop.intersection(Polygon([(cx, cy), (cx - 40, cy + 6), (cx - 26, cy + 40), (cx + 2, cy + 40)]))
    feet = unary_union([stroke([(cx + 26 * math.cos(math.radians(a)), cy + 26 * math.sin(math.radians(a))),
                                (cx + 31 * math.cos(math.radians(a)), cy + 31 * math.sin(math.radians(a)))], 3.4) for a in (95, 165)])
    return unary_union([disc.difference(rim).difference(top), handle, feet])


def mine_inferno():
    """Inferno mines: the round mine, a ring of vents round a long port on top."""
    vents = unary_union([circ(35 + 11.5 * math.cos(math.radians(a)), 29 + 11.5 * math.sin(math.radians(a)), 2.4) for a in range(0, 360, 60)])
    port = affinity.scale(circ(35, 29, 1), 5.5, 3.2)
    return mine_round(unary_union([vents, port]))


def mine_toxic():
    """Toxic gas mines: the round mine, a gas port in the middle with a curved slot beside it."""
    port = circ(35, 29, 6.5).difference(circ(35, 29, 4.2)).union(circ(35, 29, 2))
    slot = stroke(arc_pts(35, 29, 12.5, 150, 250), 3.2)
    return mine_round(unary_union([port, slot]))


def mine_stun():
    """Stun mines (EM): the round mine with a magnet cut in, as on the EM weapons."""
    return mine_round(emblem(badge_em(), 17, 35, 29))


def mine_octagon(top):
    """The eight-sided mines (fragmentation, Tesla pylon), from above: a flat octagon with four clamps
    at its corners and a raised top plate."""
    body = smooth(regular(32, 32, 26, 8, 22.5), 1.5)
    clamps = unary_union([affinity.rotate(rbox(29, 1.5, 35, 9, 1.5), a, origin=(32, 32)) for a in (45, 135, 225, 315)])
    plate = smooth(regular(32, 32, 19.5, 8, 22.5), 1.0)
    gap = plate.buffer(1.6).difference(plate)
    return unary_union([body, clamps]).difference(gap).difference(top.intersection(plate))


def mine_frag():
    """Fragmentation mines: the eight-sided mine, a diamond lattice on its plate, a button in the middle."""
    lines = unary_union([affinity.rotate(box(-10, y, 74, y + 1.5), a, origin=(32, 32)) for a in (45, -45) for y in range(5, 64, 7)])
    button = circ(32, 32, 5.5)
    return mine_octagon(lines.difference(button).union(button.difference(circ(32, 32, 3.8))))


def tesla_pylon():
    """Tesla pylons: the eight-sided mine with a coil of rings on its plate."""
    rings = unary_union([circ(32, 32, r + 0.8).difference(circ(32, 32, r - 0.8)) for r in (6, 10.5, 15)])
    return mine_octagon(rings)


def mine_cryo():
    """Cryo mines: a rounded triangle with a stud at each corner and a honeycomb on top."""
    tri = Polygon([(4, 9), (60, 9), (32, 58)])
    body = tri.buffer(4, quad_segs=R).buffer(-4, quad_segs=R)
    inner = Polygon([(16, 15), (48, 15), (32, 43)]).buffer(2, quad_segs=R)
    rim = inner.buffer(1.6).difference(inner)
    cells = hex_holes(inner.buffer(-0.5), 3.3, 7.6)
    studs = unary_union([circ(x, y, 3.6).difference(circ(x, y, 1.6)) for x, y in ((9.5, 12.5), (54.5, 12.5), (32, 51.5))])
    holes = unary_union([circ(x, y, 4.8) for x, y in ((9.5, 12.5), (54.5, 12.5), (32, 51.5))])
    return body.difference(rim).difference(cells).difference(holes).union(studs)


# Class name (in the package StarUIInjector) -> builder. Every glyph is clipped to the 64x64 grid.
# ------------------------------------------------------------------ aid items, after their models in the game
GAP = 2.2  # a cut between two parts of a model


def fit_box(shape, margin=2.0):
    """Scales and centers a shape into [margin, 64 - margin]."""
    x0, y0, x1, y1 = shape.bounds
    s = (64 - 2 * margin) / max(x1 - x0, y1 - y0)
    shape = affinity.scale(shape, s, s, origin=(0, 0))
    x0, y0, x1, y1 = shape.bounds
    return affinity.translate(shape, 32 - (x0 + x1) / 2, 32 - (y0 + y1) / 2)


def aid_inhaler():
    """The chems' inhaler (Amp, Boudicca, Red Trench...): a canister with chamfered corners held in a
    clip, standing in a body that flares into a mouthpiece with a grille."""
    canister = Polygon([(25, 7), (28, 3), (40, 3), (43, 7), (43, 27), (25, 27)])
    clip = rbox(22, 14, 46, 20.5, 1.2).difference(box(25.5, 16.4, 42.5, 18.6))  # a band round the canister
    body = unary_union([box(24, 29.5, 44, 46),
                        Polygon([(24, 44), (44, 44), (47.5, 50), (47.5, 58.5), (45, 61), (23, 61), (20.5, 58.5), (20.5, 50)])])
    molding = stroke([(23, 45.5), (34, 50.5), (45, 45.5)], GAP)
    grille = rbox(24, 52, 44, 58.5, 1).difference(unary_union([box(33, 51, 35, 60), box(23, 54.3, 45, 56.2)]))
    return unary_union([canister.difference(box(24, 15, 44, 20)), clip, body.difference(molding).difference(grille)])


def pen_horizontal(button=True):
    """Heart+ and Addichrone: a long flat injector with a button near its tip and a pronged tip."""
    body = Polygon([(9, 25), (60, 23.5), (62, 25), (62, 37.5), (60, 39), (9, 39.5), (7.5, 38), (7.5, 26.5)]).buffer(0.8, quad_segs=R)
    seam = box(48, 22, 50.2, 41)  # the end cap
    groove = stroke([(14, 34.5), (46, 34)], GAP)
    tip = unary_union([rbox(2.5, 28, 8, 36.5, 1.2), stroke([(-1, 29.5), (3, 29.5)], 1.6, "flat"), stroke([(-1, 35), (3, 35)], 1.6, "flat")])
    parts = [body.difference(seam).difference(groove), tip]
    if button:
        parts.append(rbox(15, 19, 27, 26, 3))
    return unary_union(parts)


def aid_injector_pen():
    return fit_box(affinity.rotate(pen_horizontal(), -35, origin=(32, 32)))


def aid_auto_injector():
    """Infantry Alpha and Synapse Alpha: a round tube with a collar and a fluted cap at one end."""
    body = rbox(21.5, 22, 63, 42, 5)
    seam = box(54, 20, 56.2, 44)
    collar = rbox(16, 20.5, 19.5, 43.5, 1)
    neck = box(11.5, 26.5, 17, 37.5)
    cap = rbox(1, 23, 13.5, 41, 5.5).difference(unary_union([box(0, y, 4.5, y + 2.2) for y in (28.2, 33.6)]))
    shape = unary_union([body.difference(seam), collar, neck, cap])
    return fit_box(affinity.rotate(shape, -35, origin=(32, 32)))


def aid_med_gun():
    """Med packs, trauma packs and emergency kits: NeuroDyne's injector gun, seen from its left: the
    head with its nozzle face, a vial on top at the back, the round hub over the grip, which bends
    forward at the bottom."""
    head = unary_union([rbox(9, 9.5, 50, 28.5, 3.5), rbox(18, 6.5, 34, 11, 1.5)])
    face = box(15.2, 5, 17.4, 30)  # the nozzle face, in front
    slots = unary_union([box(10.6, y, 13.4, y + 2.2) for y in (13, 18, 23)])
    split = box(17, 20.6, 40, 22.8)  # where the white top meets the colored bottom
    vial = rbox(35, 1.5, 54, 7.3, 2.9)
    hub = circ(47.5, 20, 8.8).difference(circ(47.5, 20, 5.4).difference(circ(47.5, 20, 3.2)))
    grip = Polygon([(34, 26), (50, 25), (48.5, 31), (46, 53.5), (43.5, 58.5), (39, 61.5), (30, 62), (25.5, 61), (22.5, 57.5),
                    (22.5, 53.5), (25.5, 50.5), (33.5, 49)]).buffer(1.5, quad_segs=R).buffer(-1.5)
    seam = stroke([(33, 46.5), (47, 45)], GAP, "flat")
    return unary_union([head.difference(face).difference(slots).difference(split), vial, hub, grip.difference(seam)])


def pouch(picture):
    """The treatments' foil pouch: sealed bands at the top (with its hang hole) and the bottom, the
    picture on its label cut out."""
    bag = Polygon([(12, 3), (52, 3), (52.5, 12), (51, 33), (52.5, 61), (11.5, 61), (13, 33), (11.5, 12)]).buffer(1, quad_segs=R).buffer(-1)
    hole = unary_union([circ(32, 7.5, 2.3), box(30.8, 3, 33.2, 7.5)])
    seals = unary_union([box(10, 11.5, 54, 13.7), box(10, 53, 54, 55.2)])
    return bag.difference(hole).difference(seals).difference(picture)


def roll_picture():
    """A bandage roll lying on its side, its end showing on the right, the loose end running out
    to the bottom left."""
    side = rbox(22, 24, 44, 38, 7)
    end = Polygon([(37 + 4.2 * math.cos(t / 12 * math.pi), 31 + 7 * math.sin(t / 12 * math.pi)) for t in range(24)])
    spiral = end.buffer(-1.6).difference(end.buffer(-3.8)).union(end.buffer(-5.4))  # the layers seen on the end
    strip = Polygon([(23, 33), (31, 37.5), (25, 47), (15, 44)])
    return unary_union([side, strip]).difference(spiral)


def syringe_picture():
    barrel = rbox(24, 27, 42, 35, 1.2)
    plunger = unary_union([box(42, 29.5, 49, 32.5), box(48.5, 26, 51, 36)])
    needle = unary_union([Polygon([(24, 28.5), (19, 30.5), (19, 31.5), (24, 33.5)]), stroke([(19, 31), (12, 31)], 1.4, "flat")])
    flange = box(40.5, 25, 42.5, 37)
    return affinity.rotate(unary_union([barrel, plunger, needle, flange]), -40, origin=(32, 31))


def inhaler_picture():
    can = rbox(33, 17, 41, 34, 1.5)
    mouth = Polygon([(31, 33), (43, 33), (43, 44), (22, 44), (21, 40), (31, 38)])
    return affinity.rotate(unary_union([can, mouth]), 12, origin=(32, 31))


def spray_picture():
    bottle = rbox(26, 28, 38, 47, 3)
    neck = box(29, 23.5, 35, 28.5)
    head = unary_union([rbox(27.5, 18, 36.5, 24, 1.5), Polygon([(28, 19), (18, 17.5), (18, 20.5), (28, 22.5)])])
    return unary_union([bottle, neck, head])


def pen_picture():
    return affinity.rotate(affinity.scale(pen_horizontal(button=False), 0.42, 0.55, origin=(32, 32)), 40, origin=(32, 32))


def aid_pouch_bandage():
    return pouch(roll_picture())


def aid_pouch_syringe():
    return pouch(syringe_picture())


def aid_pouch_inhaler():
    return pouch(inhaler_picture())


def aid_pouch_spray():
    return pouch(spray_picture())


def aid_pouch_pen():
    return pouch(pen_picture().buffer(0.6))


def aid_pill_bottle():
    """Hippolyta and CQB-X: a pill bottle with a ribbed cap and a label with a round logo."""
    cap = rbox(15, 3, 49, 18, 2.5).difference(unary_union([box(x, 5.5, x + 1.8, 15.5) for x in (19.5, 25, 30.5, 36, 41.5)]))
    body = rbox(16.5, 20.2, 47.5, 61, 4)
    label = unary_union([box(15, 27, 49, 29), box(15, 52, 49, 54)])
    logo = circ(32, 40.5, 5.5).difference(circ(32, 40.5, 3.2))
    return unary_union([cap, body.difference(label).difference(logo)])


def aid_aurora_vial():
    """Aurora: a vial with dark caps and a window onto the crystals on their holder, a round button
    below."""
    top = rbox(21, 2.5, 43, 11.5, 3)
    rails = unary_union([box(21.5, 11, 24.5, 31), box(39.5, 11, 42.5, 31)])
    holder = unary_union([box(27, 13.5, 37, 19.5), Polygon([(25.5, 19.5), (38.5, 19.5), (37, 21), (27, 21)])])
    crystals = Polygon([(26.5, 23), (37.5, 23), (38.5, 28.5), (25.5, 28.5)]).buffer(1, quad_segs=R)
    lower = rbox(21, 32, 43, 55.5, 1.5).difference(circ(32, 46, 3.8))
    base = rbox(22, 57.5, 42, 61.5, 2)
    return unary_union([top, rails, holder, crystals, lower, base])


def aid_whiteout():
    """Whiteout: a tapering vial under a little peaked cap, a collar with two blades, and a ribbed base."""
    peak = Polygon([(32, 2), (27, 6.5), (37, 6.5)])
    tube = rbox(29, 7.5, 35, 21, 1.5)
    shoulder = Polygon([(29, 20), (35, 20), (40, 30), (40, 37), (24, 37), (24, 30)])
    collar = box(23, 39, 41, 43)
    blades = unary_union([Polygon([(23, 40), (4, 42), (2, 40), (4, 43.5), (23, 44)]), Polygon([(41, 40), (60, 42), (62, 40), (60, 43.5), (41, 44)])])
    base = rbox(23.5, 45.5, 40.5, 62, 2).difference(unary_union([box(25.5, y, 38.5, y + 1.8) for y in (51, 55, 59)]))
    return unary_union([peak, tube, shoulder, collar, blades, base])


def aid_stim():
    """Battlestim and Reconstim: a capsule with ringed ends, a domed button on top, a curved lip under
    its front and a short stem below."""
    body = rbox(5, 24, 59, 38.5, 7.25).difference(unary_union([box(13.5, 22, 15.7, 41), box(48.3, 22, 50.5, 41)]))
    button = Polygon([(23.5, 22), (24.5, 17.5), (28, 15), (36, 15), (39.5, 17.5), (40.5, 22)])
    lip = Polygon([(9, 40.5), (35, 40.5), (37.5, 43), (35, 46.5), (17, 46.5), (11, 44)]).buffer(1, quad_segs=R)
    stem = rbox(29, 40.5, 45, 53, 2.5)
    return fit_box(unary_union([body, button, stem.difference(lip.buffer(GAP)), lip]))


# ------------------------------------------------------------------ melee weapons, after their models in the game
# Outlines taken from pictures of the models (seen from the side, turned to point up and right like
# StarUI's knife), cleaned up and written out here, so the icons don't depend on the pictures. The
# Tanto, the Wakizashi and the Osmium Dagger, much alike at list size, are drawn instead, with what
# tells them apart made larger (guards, grips, the Tanto's point, the Wakizashi's curve).
MELEE_OUTLINES = {
    "MeleeCombatKnife": ([(1.8, 51.5), (4.4, 56.2), (5.8, 57.2), (10.7, 56.5), (12.2, 54.1), (12.6, 52.8), (13.7, 51.4), (14.5, 51.3), (15.5, 50.0), (16.9, 49.5), (17.7, 48.5), (18.7, 48.2), (19.6, 46.9), (20.4, 46.8), (21.4, 45.6), (22.1, 45.5), (23.3, 44.0), (24.6, 43.7), (25.2, 42.5), (26.3, 42.4), (26.8, 41.4), (28.0, 41.0), (28.7, 39.8), (32.2, 38.3), (32.7, 37.7), (32.4, 35.5), (32.7, 34.8), (34.6, 32.7), (36.0, 32.4), (36.9, 32.4), (37.5, 33.0), (38.3, 32.9), (39.0, 33.8), (39.4, 35.1), (40.2, 35.7), (41.1, 35.1), (41.9, 34.2), (41.9, 33.3), (42.6, 32.5), (43.0, 31.1), (44.9, 28.7), (48.9, 25.4), (51.1, 23.0), (53.4, 21.4), (54.7, 19.8), (57.3, 17.8), (60.9, 14.1), (60.8, 13.3), (62.0, 9.2), (62.2, 7.4), (61.4, 6.8), (60.8, 7.0), (59.9, 6.8), (55.7, 10.3), (53.0, 12.0), (52.2, 13.0), (50.9, 13.9), (50.1, 14.0), (49.1, 15.2), (46.6, 16.7), (44.2, 18.8), (43.3, 19.1), (42.4, 20.2), (40.5, 21.3), (39.9, 22.2), (36.6, 23.7), (36.1, 24.3), (34.5, 25.2), (33.2, 25.0), (32.9, 25.4), (32.1, 25.5), (31.8, 26.3), (30.4, 27.2), (26.7, 31.1), (15.6, 39.5), (14.6, 40.0), (13.0, 41.5), (11.2, 42.5), (9.7, 44.0), (3.8, 48.1), (2.6, 49.6)],
        [[(18.6, 43.0), (18.4, 42.8), (19.9, 41.4), (20.8, 41.1)], [(12.9, 47.2), (12.8, 47.0), (14.0, 45.9), (16.5, 44.3), (15.6, 45.6)], [(10.0, 49.6), (8.5, 49.8), (11.1, 48.6)]]),
    "MeleeRescueAxe": ([(4.7, 45.5), (2.1, 47.3), (1.8, 48.4), (2.7, 49.0), (3.4, 48.9), (3.8, 49.3), (4.4, 49.4), (4.8, 50.1), (5.3, 50.0), (5.9, 50.6), (6.6, 50.4), (10.4, 46.8), (10.7, 46.0), (11.5, 46.0), (14.4, 44.2), (15.0, 44.2), (17.4, 42.8), (18.4, 42.6), (19.1, 42.1), (20.2, 41.8), (21.4, 40.7), (21.8, 39.4), (28.6, 36.7), (41.0, 33.6), (42.0, 32.7), (43.4, 32.6), (44.6, 34.1), (45.6, 33.5), (46.0, 33.6), (45.6, 37.7), (46.0, 38.1), (49.3, 38.2), (50.1, 38.5), (50.4, 38.2), (52.0, 38.4), (57.0, 37.2), (60.4, 35.0), (62.0, 33.5), (62.2, 32.9), (60.9, 30.2), (60.1, 29.6), (59.8, 28.5), (59.1, 27.7), (59.0, 26.7), (54.8, 20.2), (50.1, 14.9), (47.9, 13.4), (47.4, 14.0), (47.8, 14.7), (53.4, 23.1), (53.5, 23.6), (53.0, 24.1), (50.8, 25.3), (50.0, 25.4), (47.7, 21.5), (46.7, 20.4), (46.8, 19.6), (46.3, 19.1), (45.6, 19.3), (44.7, 20.1), (42.8, 21.1), (41.1, 22.7), (41.5, 23.3), (44.2, 22.8), (46.2, 25.8), (46.2, 26.5), (45.6, 27.1), (44.7, 27.4), (43.9, 28.4), (42.2, 29.4), (42.5, 30.3), (41.8, 30.2), (42.1, 29.4), (41.7, 29.0), (41.1, 29.0), (40.5, 28.4), (39.7, 28.4), (27.4, 32.2), (21.1, 35.6), (19.5, 36.0), (16.8, 37.7), (15.6, 38.0), (11.7, 40.2), (9.9, 41.0), (8.3, 41.1), (7.6, 41.8), (7.7, 43.1), (6.3, 43.3)],
        [[(52.9, 27.6), (52.8, 27.1), (55.0, 26.0), (55.4, 26.4), (55.0, 27.5), (55.5, 28.5), (54.8, 28.6), (53.8, 27.6)], [(6.1, 47.7), (6.8, 48.0), (6.6, 48.8), (5.8, 48.6)]]),
    "MeleeBarrowKnife": ([(2.8, 56.0), (2.8, 56.9), (3.8, 57.9), (4.0, 58.7), (5.0, 59.4), (6.2, 59.0), (7.1, 57.8), (7.7, 55.3), (8.9, 54.9), (13.4, 51.3), (15.0, 50.4), (15.6, 49.5), (18.5, 47.2), (22.9, 42.0), (24.2, 41.8), (26.0, 42.4), (27.9, 43.6), (28.7, 43.2), (29.1, 42.5), (26.8, 40.0), (27.0, 39.5), (30.0, 38.9), (31.9, 36.5), (33.0, 36.0), (41.1, 28.3), (42.2, 27.7), (43.6, 26.0), (44.6, 25.4), (54.7, 16.4), (57.9, 12.7), (58.2, 12.6), (61.2, 8.3), (62.2, 5.0), (61.5, 4.5), (58.4, 7.0), (51.9, 10.8), (46.5, 13.0), (44.9, 14.3), (43.0, 16.6), (40.2, 18.4), (36.6, 22.2), (35.7, 22.5), (35.0, 23.7), (33.5, 24.4), (33.1, 25.0), (32.0, 25.6), (30.1, 28.0), (29.0, 28.6), (27.8, 30.0), (26.5, 30.4), (25.8, 31.3), (22.8, 33.9), (22.2, 34.2), (20.6, 32.4), (19.3, 31.7), (18.7, 32.6), (19.7, 37.5), (18.8, 38.8), (15.5, 40.8), (15.1, 41.5), (12.1, 43.4), (11.5, 44.3), (9.6, 45.7), (8.5, 47.2), (7.3, 48.1), (4.1, 51.8), (2.7, 52.5), (1.8, 54.5), (2.2, 55.5)],
        [[(46.2, 18.2), (45.5, 19.3), (43.6, 20.2), (41.8, 20.2), (42.2, 19.4), (45.9, 16.2), (46.5, 16.2)], [(38.9, 25.1), (38.2, 25.8), (35.1, 26.2), (35.8, 25.0), (36.8, 24.4), (38.1, 23.0), (39.0, 22.6), (39.6, 21.7), (39.6, 23.7)], [(28.0, 32.4), (29.1, 31.0), (31.0, 29.7), (32.2, 28.3), (32.8, 28.3), (32.8, 29.3), (32.2, 31.1), (31.0, 32.1)]]),
    "MeleeRipshank": ([(2.6, 53.7), (4.3, 55.0), (5.1, 54.7), (10.2, 49.5), (12.8, 47.9), (13.7, 46.7), (18.0, 43.8), (19.0, 42.6), (21.1, 41.6), (22.2, 40.2), (22.9, 40.1), (23.6, 39.3), (26.0, 37.9), (26.6, 37.1), (28.0, 36.8), (28.9, 37.2), (30.3, 37.1), (31.0, 36.1), (30.5, 34.6), (32.3, 32.4), (36.6, 31.9), (43.2, 27.1), (43.9, 26.1), (44.7, 26.0), (45.5, 25.0), (47.2, 24.0), (48.7, 22.5), (53.8, 19.0), (58.1, 15.2), (61.4, 11.1), (62.3, 9.3), (61.1, 9.0), (59.6, 9.9), (58.0, 11.6), (56.9, 12.1), (56.3, 12.9), (53.2, 15.1), (52.4, 16.1), (51.5, 16.4), (50.0, 17.9), (48.3, 18.8), (47.3, 20.0), (44.7, 21.2), (43.9, 22.3), (42.3, 23.5), (41.5, 23.6), (40.5, 24.9), (37.9, 26.5), (37.3, 27.2), (35.6, 27.6), (32.6, 27.2), (30.9, 27.4), (28.9, 29.1), (27.6, 29.1), (26.8, 29.8), (24.9, 30.0), (24.3, 30.8), (23.6, 30.9), (22.4, 31.9), (21.7, 32.0), (20.5, 33.1), (19.6, 33.4), (17.3, 35.5), (16.6, 35.5), (14.6, 36.7), (8.0, 42.6), (6.3, 44.7), (5.0, 45.6), (2.6, 48.5), (2.6, 49.8), (1.7, 50.9), (2.9, 52.3), (3.0, 53.1)],
        []),
    "MeleeCutlass": ([(2.7, 51.0), (4.6, 55.1), (7.2, 56.2), (8.3, 56.3), (17.0, 51.3), (18.2, 49.5), (18.1, 45.0), (19.3, 43.5), (21.2, 42.1), (26.0, 39.6), (42.1, 29.9), (56.5, 19.4), (60.7, 15.2), (61.5, 12.7), (61.4, 11.3), (61.8, 10.8), (62.2, 8.0), (61.1, 7.7), (59.1, 8.4), (51.0, 15.9), (41.8, 23.1), (35.4, 27.0), (34.1, 28.2), (32.5, 28.9), (25.8, 33.5), (24.2, 34.2), (23.7, 34.8), (18.4, 37.9), (17.2, 37.8), (13.0, 41.0), (2.9, 47.8), (1.8, 49.0), (1.9, 50.0)],
        [[(6.4, 54.5), (5.1, 52.8), (5.2, 51.8), (6.6, 51.4), (7.6, 50.2), (9.1, 49.6), (12.1, 46.8), (13.6, 46.3), (14.5, 44.1), (16.0, 43.7), (16.4, 44.0), (16.8, 48.8), (15.5, 50.6), (8.2, 54.9)]]),
}


def melee_outline(name):
    shell, holes = MELEE_OUTLINES[name]
    return Polygon(shell, holes)


def diamond(cx, cy, w, h):
    return Polygon([(cx - w / 2, cy), (cx, cy - h / 2), (cx + w / 2, cy), (cx, cy + h / 2)])

def wrapped(x0, x1, y0, y1, step, r=2):
    """A wrapped grip: the wrap's diamonds cut out along it."""
    grip = rbox(x0, y0, x1, y1, r)
    holes = unary_union([diamond(x, (y0 + y1) / 2, step * 0.62, (y1 - y0) * 0.62) for x in [x0 + step * (i + 0.5) for i in range(int((x1 - x0) / step))]])
    return grip.difference(holes)

def upright(shape):
    """Drawn lying down, tip to the right: turned to point up and right like StarUI's knife."""
    return fit_box(affinity.rotate(shape, -35, origin=(32, 32)))

def melee_tanto():
    """The Tanto: a short straight blade with the tanto's angular point (and the ridge where it
    starts), an oval guard, a long wrapped grip with an end cap."""
    cap = rbox(1, 27.5, 5, 36.5, 1.2)
    grip = wrapped(5.8, 27, 28, 36, 4.2)
    collar = box(27, 28.5, 29.5, 35.5)
    guard = rbox(29.5, 23, 33.5, 41, 1.8)
    blade = Polygon([(33.5, 28.6), (63, 28.6), (56.5, 35.8), (33.5, 35.8)])
    ridge = stroke([(54.5, 28), (53, 36.5)], 1.6, "flat")
    return upright(unary_union([cap, grip, collar, guard, blade.difference(ridge)]))

def melee_wakizashi():
    """The Wakizashi: a long, curved blade with a fine point, a tall round guard, a long wrapped grip."""
    cap = rbox(0, 27, 3.5, 36, 1.2)
    grip = wrapped(4, 21, 27.5, 35.5, 4.2)
    guard = rbox(21, 22, 24.5, 41, 1.6)
    collar = box(24.5, 28, 27, 35)
    top, bottom = [], []
    for i in range(0, 21):
        t = i / 20
        x = 27 + t * 37
        rise = 7.0 * t * t  # the curve: the tip rises
        half = 3.0 * (1 - 0.42 * t)
        y = 31.5 - rise
        top.append((x, y - half)); bottom.append((x, y + half))
    tip = (66.5, 31.5 - 7.0 - 1.2)
    blade = Polygon(top + [tip] + bottom[::-1])
    return upright(unary_union([cap, grip, guard, collar, blade]))

def melee_osmium_dagger():
    """The Osmium Dagger: a long double-edged blade with a ridge down its middle, a diamond guard with
    its window, a ringed grip and a round pommel."""
    pommel = circ(3.5, 32, 3.4)
    grip = rbox(5.5, 28.5, 24, 35.5, 1.5).difference(unary_union([box(x, 27, x + 1.4, 37) for x in (9.5, 13.5, 17.5)]))
    guard = diamond(28.5, 32, 10, 17).difference(diamond(28.5, 32, 4.4, 8.5))
    blade = Polygon([(33, 28.3), (55, 28.8), (64, 32), (55, 35.2), (33, 35.7)])
    ridge = stroke([(36, 32), (55, 32)], 1.4, "flat")
    return upright(unary_union([pommel, grip, guard, blade.difference(ridge)]))


def melee_painblade():
    """The Va'ruun Painblade: a flat, keeled blade with a stirrup handle on top."""
    blade = Polygon([(2, 36), (21, 31.5), (62, 30), (55, 37), (31, 50.5)])
    bevel = stroke([(9, 38.2), (31, 46.2), (53, 35.2)], 2.0)
    left = Polygon([(26.5, 32), (28, 19.5), (30.8, 19), (31.5, 31.8)])
    right = Polygon([(47, 31), (47.5, 13.5), (50.3, 13), (52, 30.5)])
    grip = stroke([(28.5, 21), (49, 15.5)], 3.8, "flat")
    ribs = unary_union([affinity.rotate(box(x, 17.4, x + 1.4, 19.6), -15, origin=(x, 18.5)) for x in (34, 37.5, 41, 44.5)])
    return fit_box(unary_union([blade.difference(bevel), left, right, grip.difference(ribs)]))


def melee_schimaz():
    """The Va'ruun Schimaz: a long blade with the Painblade's stirrup handle at its back end."""
    blade = Polygon([(0, 41.5), (6, 35.5), (42, 31), (64, 28.5), (60, 34.5), (44, 39.5), (6, 44)])
    fuller = stroke([(9, 39.4), (40, 35.8)], 1.8, "flat")
    left = Polygon([(44, 31.3), (44.5, 20.5), (46.8, 20), (47.5, 31)])
    right = Polygon([(58, 29.5), (58.3, 15), (60.5, 14.5), (61.5, 29.2)])
    grip = stroke([(45, 21.5), (60, 17)], 3.4, "flat")
    return fit_box(affinity.rotate(unary_union([blade.difference(fuller), left, right, grip]), -18, origin="centroid"))


def aid_specimen_jar():
    """Alien Genetic Material: a screw-top jar, the specimen floating in it among bubbles."""
    lid = rbox(17, 2.5, 47, 10, 1.8).difference(unary_union([box(x, 4.5, x + 1.5, 8.5) for x in (21, 25, 29, 33, 37, 41)]))
    body = rbox(14.5, 12.2, 49.5, 61.5, 7)
    specimen = Polygon([(33, 18), (37, 25), (41, 29), (38.5, 35), (40, 42), (36, 48), (33.5, 56), (31, 49), (25, 45), (22, 38), (26, 33),
                        (28, 26)]).buffer(1.2, quad_segs=R)
    bubbles = unary_union([circ(x, y, r) for x, y, r in ((21, 24, 1.3), (43.5, 22, 1.1), (44.5, 47, 1.3), (20, 52, 1.1), (42, 55, 1.0), (24.5, 19, 0.9))])
    return unary_union([lid, body.difference(specimen).difference(bubbles)])


GLYPHS = {
    "FuelCan": fuel_can,
    "FuelCanEmpty": fuel_can_empty,
    "FuelCase": fuel_case,
    "Flame": flame,
    "Snowflake": snowflake,
    "Hazard": hazard,
    "ClaimBeacon": claim_beacon,
    "ShipRemote": ship_remote,
    "Crew": crew,
    "RayGun": ray_gun,
    "Sliders": sliders,
    "Pants": pants,
    "Shirt": shirt,
    "Hat": hat,
    "Watch": watch,
    "Glasses": glasses,
    "Boots": boots,
    "AIChat": ai_chat,
    "ChatLog": chat_log,
    "Parcel": parcel,
    "Jetpack": jetpack,
    "Jacket": jacket,
    "Necklace": necklace,
    "Mask": mask,
    "Headphones": headphones,
    "Belt": belt,
    "Gloves": gloves,
    "Backpack": backpack,
    "CyberArm": cyber_arm,
    "Blocked": blocked,
}
for _kind, _shape in WEAPONS.items():
    for _family, _badge in BADGES.items():
        GLYPHS[_kind + _family] = (lambda s=_shape, b=_badge: with_badge(s(), b()))
GLYPHS.update({
    "DrugHealth": heart_plus,
    "DrugCarry": kettlebell,
    "DrugRanged": crosshair,
    "DrugMelee": fist,
    "DrugResist": shield,
    "DrugAccuracy": eye,
    "DrugOxygen": oxygen,
    "DrugSpeed": chevrons,
    "DrugStealth": eye_slash,
    "DrugSlowTime": hourglass,
    "DrugSpeech": speech,
    "DrugMind": lightbulb,
    "DrugAddiction": pill_slash,
    "DrugEnergyResist": energy_shield,
    "DrugBandage": bandage,
    "DrugAntibiotic": antibiotic,
    "Astra": astra,
    "AmmoPistol": ammo_pistol,
    "AmmoRifle": ammo_rifle,
    "AmmoCaseless": ammo_caseless,
    "AmmoCT": ammo_ct,
    "AmmoMag": ammo_mag,
    "AmmoShell": ammo_shell,
    "AmmoRivet": ammo_rivet,
    "AmmoGrenade": ammo_grenade,
    "AmmoCell": ammo_cell,
    "AmmoFuseLight": ammo_fuse_light,
    "AmmoFuseHeavy": ammo_fuse_heavy,
    "AmmoRocket": ammo_rocket,
    "GrenadeFrag": grenade_frag,
    "GrenadeImpact": grenade_impact,
    "GrenadeShrapnel": grenade_shrapnel,
    "GrenadeVortex": grenade_vortex,
    "MineFrag": mine_frag,
    "MineCryo": mine_cryo,
    "MineInferno": mine_inferno,
    "MineStun": mine_stun,
    "MineToxic": mine_toxic,
    "TeslaPylon": tesla_pylon,
    "AidInhaler": aid_inhaler,
    "AidInjectorPen": aid_injector_pen,
    "AidAutoInjector": aid_auto_injector,
    "AidMedGun": aid_med_gun,
    "AidPouchBandage": aid_pouch_bandage,
    "AidPouchSyringe": aid_pouch_syringe,
    "AidPouchInhaler": aid_pouch_inhaler,
    "AidPouchSpray": aid_pouch_spray,
    "AidPouchPen": aid_pouch_pen,
    "AidPillBottle": aid_pill_bottle,
    "AidAuroraVial": aid_aurora_vial,
    "AidWhiteout": aid_whiteout,
    "AidStim": aid_stim,
    "AidSpecimenJar": aid_specimen_jar,
    "MeleeCombatKnife": lambda: melee_outline("MeleeCombatKnife"),
    "MeleeRescueAxe": lambda: melee_outline("MeleeRescueAxe"),
    "MeleeTanto": melee_tanto,
    "MeleeBarrowKnife": lambda: melee_outline("MeleeBarrowKnife"),
    "MeleeRipshank": lambda: melee_outline("MeleeRipshank"),
    "MeleeWakizashi": melee_wakizashi,
    "MeleeCutlass": lambda: melee_outline("MeleeCutlass"),
    "MeleeOsmiumDagger": melee_osmium_dagger,
    "MeleePainblade": melee_painblade,
    "MeleeSchimaz": melee_schimaz,
})


def polys(geom):
    if isinstance(geom, Polygon):
        return [geom]
    return [g for g in geom.geoms if isinstance(g, Polygon)]
