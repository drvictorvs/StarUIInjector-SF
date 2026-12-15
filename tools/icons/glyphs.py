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



def boots():
    upper = Polygon([(16, 4), (40, 4), (40, 33), (49, 37), (56, 42), (59, 47), (59, 51), (9, 51), (10, 42), (16, 38)])
    upper = upper.buffer(2, quad_segs=R).buffer(-2, quad_segs=R)
    cuff = Polygon([(8, 10.5), (48, 10.5), (48, 13.5), (8, 13.5)])
    heel = rbox(9, 54, 24, 61.5, 1.5)
    sole = rbox(28, 54, 61, 59.5, 2.5)
    return unary_union([upper.difference(cuff), heel, sole])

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


# Class name (in the package StarUIInjector) -> builder. Every glyph is clipped to the 64x64 grid.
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
}


def polys(geom):
    if isinstance(geom, Polygon):
        return [geom]
    return [g for g in geom.geoms if isinstance(g, Polygon)]
