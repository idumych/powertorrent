#!/usr/bin/env python3
"""make-icon.py - PowerTorrent's vector icons (HVIF) as .rdef resources.

Haiku has no host-side HVIF tool, so this encodes the flat icon format
directly (Haiku's src/libs/icon/flat_icon/FlatIconFormat.h): solid and
vertical-gradient styles, closed polygon paths, one path per shape, on a
64x64 grid. From the beos-app-platforms skill's make-hvif-icon.py.

    python3 tools/make-icon.py res/icon.rdef [preview.svg]      the app icon
    python3 tools/make-icon.py --toolbar res/toolbar.rdef [dir]  toolbar icons
"""
import math
import struct
import sys

STYLE_SOLID = 1
STYLE_GRADIENT = 2
GRADIENT_LINEAR = 0
GRADIENT_FLAG_TRANSFORM = 1 << 1
PATH_FLAG_CLOSED = 1 << 1
PATH_FLAG_NO_CURVES = 1 << 3
SHAPE_PATH_SOURCE = 10


def coord(value):
    if value == int(value) and -32 <= value <= 95:
        return bytes([int(value) + 32])
    fixed = int(round((value + 128.0) * 102.0))
    return bytes([0x80 | (fixed >> 8), fixed & 0xff])


def float24(value):
    if value == 0:
        return b"\0\0\0"
    bits = struct.unpack("<I", struct.pack("<f", value))[0]
    sign = bits >> 31
    exponent = ((bits >> 23) & 0xff) - 127 + 32
    mantissa = (bits & 0x7fffff) >> 6
    packed = (sign << 23) | (exponent << 17) | mantissa
    return bytes([packed >> 16, (packed >> 8) & 0xff, packed & 0xff])


def solid(r, g, b, a=255):
    return {"kind": "solid", "color": (r, g, b, a)}


def vertical_gradient(top, bottom, y0, y1):
    """A linear gradient from y0 (colour top) to y1 (colour bottom)."""
    return {"kind": "gradient", "stops": [(0, top), (255, bottom)],
            "y0": y0, "y1": y1}


def encode_style(style):
    if style["kind"] == "solid":
        return bytes([STYLE_SOLID]) + bytes(style["color"])
    # Gradient space runs from -64 to 64 along x; map it onto y0..y1.
    half = (style["y1"] - style["y0"]) / 128.0
    matrix = [0.0, half, -half, 0.0, 32.0, (style["y0"] + style["y1"]) / 2]
    out = bytes([STYLE_GRADIENT, GRADIENT_LINEAR, GRADIENT_FLAG_TRANSFORM,
                 len(style["stops"])])
    for value in matrix:
        out += float24(value)
    for offset, color in style["stops"]:
        out += bytes([offset]) + bytes(color)
    return out


def encode_path(points):
    assert 2 <= len(points) <= 255
    out = bytes([PATH_FLAG_CLOSED | PATH_FLAG_NO_CURVES, len(points)])
    for x, y in points:
        out += coord(round(x, 2)) + coord(round(y, 2))
    return out


def rounded_rect(left, top, right, bottom, radius, steps=6):
    points = []
    corners = [(right - radius, top + radius, -90),
               (right - radius, bottom - radius, 0),
               (left + radius, bottom - radius, 90),
               (left + radius, top + radius, 180)]
    for cx, cy, start in corners:
        for i in range(steps + 1):
            angle = math.radians(start + 90.0 * i / steps)
            points.append((cx + radius * math.cos(angle),
                           cy + radius * math.sin(angle)))
    return points


def quarter_ring(cx, cy, inner, outer, steps=14):
    """From straight up (angle 90) round to the right (angle 0)."""
    points = []
    for i in range(steps + 1):
        angle = math.radians(90 - 90.0 * i / steps)
        points.append((cx + outer * math.cos(angle),
                       cy - outer * math.sin(angle)))
    for i in range(steps + 1):
        angle = math.radians(90.0 * i / steps)
        points.append((cx + inner * math.cos(angle),
                       cy - inner * math.sin(angle)))
    return points


def rect(left, top, right, bottom):
    return [(left, top), (right, top), (right, bottom), (left, bottom)]


def arrow(cx, y0, y1, shaft, head, head_h, pad=0.0, down=True):
    """A vertical arrow; pad grows it all round, for its outline."""
    s, h = shaft / 2 + pad, head / 2 + pad * 1.6
    if down:
        tip, base = y1 + pad * 1.6, y1 - head_h
        pts = [(cx - s, y0 - pad), (cx + s, y0 - pad), (cx + s, base), (cx + h, base),
               (cx, tip), (cx - h, base), (cx - s, base)]
    else:
        tip, base = y0 - pad * 1.6, y0 + head_h
        pts = [(cx, tip), (cx + h, base), (cx + s, base), (cx + s, y1 + pad),
               (cx - s, y1 + pad), (cx - s, base), (cx - h, base)]
    return pts


def build():
    # PowerTorrent: a blue tile with a download arrow and an upload arrow
    styles = [
        solid(18, 34, 74),                                  # 0 tile outline
        vertical_gradient((96, 160, 236, 255),
                          (34, 82, 178, 255), 6, 58),       # 1 tile, lit from the top
        solid(255, 255, 255, 110),                          # 2 highlight
        solid(14, 40, 18),                                  # 3 green outline
        vertical_gradient((156, 230, 110, 255),
                          (58, 160, 44, 255), 14, 50),      # 4 green arrow
        solid(70, 30, 0),                                   # 5 orange outline
        vertical_gradient((255, 214, 120, 255),
                          (238, 132, 30, 255), 14, 50),     # 6 orange arrow
        solid(0, 0, 40, 70),                                # 7 shadow
    ]
    shapes = []
    shapes.append((7, rounded_rect(8, 8, 61, 61, 10)))      # shadow, to the right
    shapes.append((0, rounded_rect(4, 4, 58, 58, 10)))
    shapes.append((1, rounded_rect(5.2, 5.2, 56.8, 56.8, 9)))
    shapes.append((2, rounded_rect(8, 6.5, 54, 9.5, 1.5, 2)))
    shapes.append((3, arrow(22, 13, 50, 9, 22, 13, pad=1.4, down=True)))
    shapes.append((4, arrow(22, 13, 50, 9, 22, 13, down=True)))
    shapes.append((5, arrow(40, 13, 50, 9, 22, 13, pad=1.4, down=False)))
    shapes.append((6, arrow(40, 13, 50, 9, 22, 13, down=False)))
    return styles, shapes


def encode(styles, shapes):
    out = b"ncif"
    out += bytes([len(styles)])
    for style in styles:
        out += encode_style(style)
    out += bytes([len(shapes)])
    for _, points in shapes:
        out += encode_path(points)
    out += bytes([len(shapes)])
    for index, (style, _) in enumerate(shapes):
        out += bytes([SHAPE_PATH_SOURCE, style, 1, index, 0])
    return out


def svg(styles, shapes):
    lines = ['<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 64 64" '
             'width="256" height="256">', '<defs>']
    for index, style in enumerate(styles):
        if style["kind"] == "gradient":
            (o0, c0), (o1, c1) = style["stops"]
            lines.append(
                f'<linearGradient id="g{index}" gradientUnits="userSpaceOnUse"'
                f' x1="0" y1="{style["y0"]}" x2="0" y2="{style["y1"]}">'
                f'<stop offset="0" stop-color="rgb{c0[:3]}"/>'
                f'<stop offset="1" stop-color="rgb{c1[:3]}"/>'
                '</linearGradient>')
    lines.append('</defs>')
    for style_index, points in shapes:
        style = styles[style_index]
        if style["kind"] == "gradient":
            fill = f'url(#g{style_index})'
            opacity = 1
        else:
            fill = f'rgb{style["color"][:3]}'
            opacity = style["color"][3] / 255
        path = " ".join(f"{x:.2f},{y:.2f}" for x, y in points)
        lines.append(f'<polygon points="{path}" fill="{fill}" '
                     f'fill-opacity="{opacity:.2f}"/>')
    lines.append('</svg>')
    return "\n".join(lines)


# ── toolbar icons ──────────────────────────────────────────────────────────

def circle(cx, cy, r, steps=28, clockwise=False):
    pts = [(cx + r * math.cos(2 * math.pi * i / steps),
            cy + r * math.sin(2 * math.pi * i / steps)) for i in range(steps)]
    return pts[::-1] if clockwise else pts


def ring(cx, cy, inner, outer, steps=28):
    """An annulus as one contour: the outer circle, a slit, the inner one backwards."""
    o = circle(cx, cy, outer, steps)
    i = circle(cx, cy, inner, steps, clockwise=True)
    return o + [o[0]] + [i[-1]] + i


def grow(points, pad):
    """The polygon pushed out from its centre by pad units, for an outline."""
    cx = sum(x for x, _ in points) / len(points)
    cy = sum(y for _, y in points) / len(points)
    out = []
    for x, y in points:
        d = math.hypot(x - cx, y - cy) or 1
        out.append((x + (x - cx) / d * pad, y + (y - cy) / d * pad))
    return out


def rotated_rect(cx, cy, length, width, degrees):
    a = math.radians(degrees)
    dx, dy = math.cos(a) * length / 2, math.sin(a) * length / 2
    nx, ny = -math.sin(a) * width / 2, math.cos(a) * width / 2
    return [(cx - dx + nx, cy - dy + ny), (cx + dx + nx, cy + dy + ny),
            (cx + dx - nx, cy + dy - ny), (cx - dx - nx, cy - dy - ny)]


def outlined(shapes, outline_style, fill_style, points, pad=1.6):
    shapes.append((outline_style, grow(points, pad)))
    shapes.append((fill_style, points))


def plus(cx, cy, size, bar):
    s, b = size / 2, bar / 2
    return [(cx - b, cy - s), (cx + b, cy - s), (cx + b, cy - b), (cx + s, cy - b),
            (cx + s, cy + b), (cx + b, cy + b), (cx + b, cy + s), (cx - b, cy + s),
            (cx - b, cy + b), (cx - s, cy + b), (cx - s, cy - b), (cx - b, cy - b)]


DARK = (30, 30, 36)
GREEN = ((150, 226, 100, 255), (40, 150, 40, 255))
RED = ((255, 120, 110, 255), (196, 30, 30, 255))
ORANGE = ((255, 206, 110, 255), (232, 120, 20, 255))
BLUE = ((140, 196, 255, 255), (40, 100, 200, 255))
GREY = ((236, 236, 236, 255), (150, 150, 156, 255))
YELLOW = ((255, 230, 140, 255), (230, 170, 40, 255))


def styles_for(*gradients):
    styles = [solid(*DARK)]
    for top, bottom in gradients:
        styles.append(vertical_gradient(top, bottom, 6, 58))
    return styles


def icon_add_file():
    styles = styles_for(GREY, GREEN)
    shapes = []
    page = [(12, 6), (38, 6), (50, 18), (50, 58), (12, 58)]
    outlined(shapes, 0, 1, page, 1.4)
    shapes.append((0, [(38, 6), (38, 18), (50, 18)]))
    outlined(shapes, 0, 2, circle(44, 46, 14), 1.6)
    shapes.append((0, plus(44, 46, 18, 5.5)))
    shapes.append((styles.__len__() and 1, plus(44, 46, 15.5, 3)))
    return styles, shapes


def icon_add_link():
    # a horseshoe magnet: magnet links
    styles = styles_for(RED, GREY)
    shapes = []
    arc = []
    for i in range(15):
        a = math.pi * i / 14
        arc.append((32 + 22 * math.cos(a), 30 + 22 * math.sin(a)))
    inner = []
    for i in range(15):
        a = math.pi * (14 - i) / 14
        inner.append((32 + 10 * math.cos(a), 30 + 10 * math.sin(a)))
    body = [(54, 8)] + arc + [(10, 8), (22, 8)] + inner + [(42, 8)]
    shapes.append((0, grow(body, 1.6)))
    shapes.append((1, body))
    for x0 in (10, 42):
        outlined(shapes, 0, 2, [(x0, 6), (x0 + 12, 6), (x0 + 12, 16), (x0, 16)], 1.2)
    return styles, shapes


def icon_remove():
    styles = styles_for(RED)
    shapes = []
    for degrees in (45, -45):
        shapes.append((0, rotated_rect(32, 32, 52, 15, degrees)))
    for degrees in (45, -45):
        shapes.append((1, rotated_rect(32, 32, 48, 11, degrees)))
    return styles, shapes


def icon_start():
    styles = styles_for(GREEN)
    shapes = []
    outlined(shapes, 0, 1, [(14, 6), (56, 32), (14, 58)], 1.8)
    return styles, shapes


def icon_stop():
    styles = styles_for(ORANGE)
    shapes = []
    outlined(shapes, 0, 1, rounded_rect(10, 10, 54, 54, 6), 1.6)
    return styles, shapes


def icon_folder():
    styles = styles_for(YELLOW, YELLOW)
    shapes = []
    back = [(6, 12), (24, 12), (29, 18), (58, 18), (58, 56), (6, 56)]
    outlined(shapes, 0, 1, back, 1.4)
    front = [(10, 26), (60, 26), (54, 56), (4, 56)]
    outlined(shapes, 0, 2, front, 1.4)
    return styles, shapes


def icon_settings():
    styles = styles_for(GREY)
    shapes = []
    teeth, gear = 8, []
    for i in range(teeth * 4):
        a = 2 * math.pi * i / (teeth * 4) - math.pi / (teeth * 4) * 1.5
        r = 27 if (i % 4) in (0, 1) else 20
        gear.append((32 + r * math.cos(a), 32 + r * math.sin(a)))
    hole = circle(32, 32, 8, 20, clockwise=True)
    body = gear + [gear[0]] + [hole[-1]] + hole
    shapes.append((0, grow(gear, 1.6)))
    shapes.append((1, body))
    shapes.append((0, ring(32, 32, 8, 9.6, 20)))
    return styles, shapes


def icon_search():
    styles = styles_for(BLUE, GREY)
    shapes = []
    shapes.append((0, rotated_rect(45, 45, 26, 13, 45)))
    shapes.append((2, rotated_rect(45, 45, 23, 9, 45)))
    shapes.append((0, circle(26, 26, 21)))
    shapes.append((1, circle(26, 26, 13.5)))
    shapes.append((2, ring(26, 26, 13.5, 19)))
    return styles, shapes


TOOLBAR = [
    ("tb-add-file", icon_add_file), ("tb-add-link", icon_add_link),
    ("tb-remove", icon_remove), ("tb-start", icon_start), ("tb-stop", icon_stop),
    ("tb-folder", icon_folder), ("tb-settings", icon_settings),
    ("tb-search", icon_search),
]


def write_toolbar(path, preview_dir=None):
    with open(path, "w") as rdef:
        rdef.write("// Generated by tools/make-icon.py --toolbar; don't edit.\n")
        for index, (name, builder) in enumerate(TOOLBAR):
            styles, shapes = builder()
            hex_data = encode(styles, shapes).hex().upper()
            rdef.write(f'\nresource({1000 + index}, "{name}") #\'VICN\' array {{\n')
            for i in range(0, len(hex_data), 64):
                rdef.write(f'\t$"{hex_data[i:i + 64]}"\n')
            rdef.write("};\n")
            if preview_dir:
                with open(f"{preview_dir}/{name}.svg", "w") as preview:
                    preview.write(svg(styles, shapes))


def main():
    if sys.argv[1] == "--toolbar":
        write_toolbar(sys.argv[2], sys.argv[3] if len(sys.argv) > 3 else None)
        return
    styles, shapes = build()
    data = encode(styles, shapes)
    hex_data = data.hex().upper()
    rows = [hex_data[i:i + 64] for i in range(0, len(hex_data), 64)]
    with open(sys.argv[1], "w") as rdef:
        rdef.write("// Generated by tools/make-icon.py; don't edit.\n")
        rdef.write("resource vector_icon {\n")
        for row in rows:
            rdef.write(f'\t$"{row}"\n')
        rdef.write("};\n")
    if len(sys.argv) > 2:
        with open(sys.argv[2], "w") as preview:
            preview.write(svg(styles, shapes))
    print(f"{len(data)} bytes of HVIF")


if __name__ == "__main__":
    main()
