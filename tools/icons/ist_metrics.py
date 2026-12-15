"""Measures IconSortingTags' icons for the icon library: where each one's ink sits in its font.

    python ist_metrics.py "<IconSortingTags>/Interface/fonts_en.gfx"

Writes ist_glyphs.json next to this script: for every private-use character of the font that the
library's StarUIInjector.IST_XXXX classes draw ($MAIN_Font, NB Architekt Light), the box its outline
fills, in ems from the pen on the baseline (y down). Only these numbers are kept; the icons themselves
stay in IconSortingTags' fonts, which draw them in the game.
"""
import json
import os
import struct
import sys
import zlib

FONT = "NB Architekt Light"  # what fontconfig_en.txt maps $MAIN_Font to
UNITS = 20480  # DefineFont3 units per em


class Bits:
    def __init__(self, data):
        self.data, self.pos = data, 0

    def u(self, n):
        v = 0
        for _ in range(n):
            v = (v << 1) | ((self.data[self.pos >> 3] >> (7 - (self.pos & 7))) & 1)
            self.pos += 1
        return v

    def s(self, n):
        v = self.u(n)
        return v - (1 << n) if n and v & (1 << (n - 1)) else v


def outline_points(shape):
    """The points of a glyph's outline, curves sampled."""
    bits = Bits(shape)
    fill_bits, line_bits = bits.u(4), bits.u(4)
    x = y = 0
    points = []
    while True:
        if bits.u(1) == 0:
            flags = bits.u(5)
            if flags == 0:
                return points
            if flags & 1:
                n = bits.u(5)
                x, y = bits.s(n), bits.s(n)
                points.append((x, y))
            if flags & 2:
                bits.u(fill_bits)
            if flags & 4:
                bits.u(fill_bits)
            if flags & 8:
                bits.u(line_bits)
        elif bits.u(1):  # straight edge
            n = bits.u(4) + 2
            if bits.u(1):
                x += bits.s(n)
                y += bits.s(n)
            elif bits.u(1):
                y += bits.s(n)
            else:
                x += bits.s(n)
            points.append((x, y))
        else:  # curved edge
            n = bits.u(4) + 2
            cx, cy = x + bits.s(n), y + bits.s(n)
            ax, ay = cx + bits.s(n), cy + bits.s(n)
            for i in range(1, 17):
                t = i / 16
                points.append(((1 - t) ** 2 * x + 2 * (1 - t) * t * cx + t * t * ax, (1 - t) ** 2 * y + 2 * (1 - t) * t * cy + t * t * ay))
            x, y = ax, ay


def read_font(path, wanted):
    data = open(path, "rb").read()
    if data[:3] in (b"CWS", b"CFX"):
        data = data[:8] + zlib.decompress(data[8:])
    pos = 8 + (5 + (data[8] >> 3) * 4 + 7) // 8 + 4
    while pos < len(data):
        code_len = struct.unpack_from("<H", data, pos)[0]
        code, length = code_len >> 6, code_len & 0x3F
        pos += 2
        if length == 0x3F:
            length = struct.unpack_from("<I", data, pos)[0]
            pos += 4
        body, pos = data[pos:pos + length], pos + length
        if code == 0:
            break
        if code != 75:  # DefineFont3
            continue
        flags = body[2]
        name = body[5:5 + body[4]].decode("latin1").strip("\0")
        if name != wanted:
            continue
        q = 5 + body[4]
        count = struct.unpack_from("<H", body, q)[0]
        q += 2
        fmt, width = ("<I", 4) if flags & 0x08 else ("<H", 2)
        offsets = [struct.unpack_from(fmt, body, q + i * width)[0] for i in range(count + 1)]
        codes_at = q + offsets[count]
        codes = [struct.unpack_from("<H", body, codes_at + 2 * i)[0] for i in range(count)]
        ascent = struct.unpack_from("<h", body, codes_at + 2 * count)[0] if flags & 0x80 else 0
        shapes = {c: body[q + offsets[i]:q + offsets[i + 1]] for i, c in enumerate(codes)}
        return ascent / UNITS, shapes
    raise SystemExit(f"no font {wanted} in {path}")


def main(path):
    ascent, shapes = read_font(path, FONT)
    glyphs = {}
    for code in sorted(shapes):
        if not 0xE000 <= code <= 0xF8FF:
            continue
        points = outline_points(shapes[code])
        if not points:
            continue
        xs, ys = [p[0] for p in points], [p[1] for p in points]
        glyphs[f"{code:04X}"] = [round(v / UNITS, 4) for v in (min(xs), min(ys), max(xs), max(ys))]
    out = os.path.join(os.path.dirname(os.path.abspath(__file__)), "ist_glyphs.json")
    lines = [f'"{code}": {json.dumps(box)}' for code, box in glyphs.items()]
    with open(out, "w") as f:
        f.write(f'{{"font": "{FONT}", "ascent": {round(ascent, 4)}, "glyphs": {{\n' + ",\n".join(lines) + "\n}}\n")
    print(f"{len(glyphs)} icons, ascent {ascent:.4f} em -> {out}")


if __name__ == "__main__":
    main(sys.argv[1])
