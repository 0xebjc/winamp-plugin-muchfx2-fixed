#!/usr/bin/env python3
"""Draws skins/muchfx_modern_skin.bmp, the "modern" skin of muchfx 0.9905.

Original artwork in the style of Winamp's "Winamp Modern" skin: a silver,
brushed-metal frame, a slim navy title strip, a recessed blue display and
pill-shaped buttons.  Everything is drawn here from gradients, rounded
rectangles and small pixel fonts defined below; no pixels are taken from
any other skin and no font files are used.

The sprite layout is the one of skins/muchfx_main_skin.bmp (283 x 174,
8 bits per pixel); see docs/TECHNICAL.md, "Skin bitmap".  Re-running the
script reproduces the same file byte for byte (fixed noise seed, no
dithering; tested with Pillow 9.0.1).

    python3 tools/make_modern_skin.py [output.bmp]     (or: make skin)
"""

import os
import sys

from PIL import Image, ImageDraw

W, H = 283, 174          # bitmap size
WIN_W, WIN_H = 275, 116  # stacker window
SS = 4                   # supersampling factor for the anti-aliased shapes

# ---------------------------------------------------------------- colours

SILVER_TOP = (236, 238, 243)
SILVER_BOT = (196, 201, 212)
FRAME_DARK = (28, 38, 64)        # outermost line
FRAME_NAVY = (64, 80, 116)       # second line
GLYPH = (34, 42, 62)             # dark glyphs and labels on silver
GLYPH_HI = (250, 251, 253)       # 1 px highlight under labels
CORNER = (20, 26, 40)            # pixels outside the rounded corners

TEXT_COLOUR = (196, 216, 255)    # list text   (swatch at 266,156)
SEL_COLOUR = (96, 130, 196)      # selection   (swatch at 270,156)


def lerp(a, b, t):
    return tuple(int(round(a[i] + (b[i] - a[i]) * t)) for i in range(3))


def grad(stops, t):
    """Colour at t (0..1) along a list of (position, colour) stops."""
    t = max(0.0, min(1.0, t))
    for (p0, c0), (p1, c1) in zip(stops, stops[1:]):
        if t <= p1:
            return lerp(c0, c1, 0.0 if p1 == p0 else (t - p0) / (p1 - p0))
    return stops[-1][1]


class Lcg:
    """Small deterministic generator (same numbers on every Python)."""

    def __init__(self, seed):
        self.s = seed & 0xFFFFFFFF

    def next(self):
        self.s = (self.s * 1664525 + 1013904223) & 0xFFFFFFFF
        return self.s >> 8

    def uniform(self, lo, hi):
        return lo + (hi - lo) * (self.next() / float(1 << 24))


# -------------------------------------------------------------- pixel fonts

# 3 x 5 capitals for the button labels
SMALL = {
    'A': ".#.|#.#|###|#.#|#.#",
    'B': "##.|#.#|##.|#.#|##.",
    'C': ".##|#..|#..|#..|.##",
    'D': "##.|#.#|#.#|#.#|##.",
    'E': "###|#..|##.|#..|###",
    'F': "###|#..|##.|#..|#..",
    'G': ".##|#..|#.#|#.#|.##",
    'L': "#..|#..|#..|#..|###",
    'O': ".#.|#.#|#.#|#.#|.#.",
    'S': ".##|#..|.#.|..#|##.",
    'T': "###|.#.|.#.|.#.|.#.",
    'U': "#.#|#.#|#.#|#.#|###",
    'V': "#.#|#.#|#.#|#.#|.#.",
}

# bold title letters, 7 rows high (u and c: 5 rows, on the baseline)
TITLE = {
    'M': "##...##|###.###|#######|##.#.##|##...##|##...##|##...##",
    'F': "#####|##...|##...|####.|##...|##...|##...",
    'X': "##..##|##..##|.####.|..##..|.####.|##..##|##..##",
    'u': "##.##|##.##|##.##|##.##|.###.",
    'c': ".####|##...|##...|##...|.####",
    'h': "##...|##...|####.|##.##|##.##|##.##|##.##",
    '2': "##.|..#|.#.|###",          # superscript two, top aligned
}


def glyph_rows(font, ch):
    return font[ch].split('|')


def text_width(font, text, gap=1):
    return sum(len(glyph_rows(font, c)[0]) for c in text) + gap * (len(text) - 1)


def put_text(img, font, text, x, y, colour, gap=1, height=None):
    """Draws text with its baseline at y + height - 1."""
    px = img.load()
    if height is None:
        height = max(len(glyph_rows(font, c)) for c in text)
    for c in text:
        rows = glyph_rows(font, c)
        top = y if c == '2' else y + height - len(rows)
        for ry, row in enumerate(rows):
            for rx, bit in enumerate(row):
                if bit == '#':
                    px[x + rx, top + ry] = colour
        x += len(rows[0]) + gap


def label(img, text, cx, cy, colour=GLYPH, shadow=GLYPH_HI):
    """Centred 3x5 label with a light emboss line below it."""
    w = text_width(SMALL, text)
    x = cx - w // 2
    y = cy - 2
    put_text(img, SMALL, text, x, y + 1, shadow)
    put_text(img, SMALL, text, x, y, colour)


# ------------------------------------------------------- drawing helpers (SS)

def S(v):
    return int(round(v * SS))


def vgrad_rect(draw, x0, y0, x1, y1, stops):
    """Vertical gradient over the 1x box (x0,y0)-(x1,y1), exclusive end."""
    for yy in range(S(y0), S(y1)):
        t = (yy - S(y0) + 0.5) / max(1, S(y1) - S(y0))
        draw.line([(S(x0), yy), (S(x1) - 1, yy)], fill=grad(stops, t))


def rrect_mask(size, box, radius):
    m = Image.new('L', size, 0)
    ImageDraw.Draw(m).rounded_rectangle(box, radius=radius, fill=255)
    return m


def fill_rrect_grad(img, x0, y0, x1, y1, r, stops, outline=None, ow=1.0):
    """Rounded rectangle (1x coords, exclusive end) with a vertical gradient
    and an optional outline, composited onto the SS image."""
    box = (S(x0), S(y0), S(x1) - 1, S(y1) - 1)
    layer = Image.new('RGB', img.size)
    d = ImageDraw.Draw(layer)
    vgrad_rect(d, x0, y0, x1, y1, stops)
    if outline is not None:
        outer = rrect_mask(img.size, box, S(r))
        inner = rrect_mask(img.size, (box[0] + S(ow), box[1] + S(ow),
                                      box[2] - S(ow), box[3] - S(ow)),
                           max(0, S(r - ow)))
        img.paste(Image.new('RGB', img.size, outline), (0, 0), outer)
        img.paste(layer, (0, 0), inner)
    else:
        img.paste(layer, (0, 0), rrect_mask(img.size, box, S(r)))


def poly(img, points, colour):
    ImageDraw.Draw(img).polygon([(S(x), S(y)) for x, y in points], fill=colour)


def rect(img, x0, y0, x1, y1, colour):
    ImageDraw.Draw(img).rectangle((S(x0), S(y0), S(x1) - 1, S(y1) - 1), fill=colour)


# ------------------------------------------------------------- parts (SS)

def silver_noise_1x(base):
    """Brushed-metal silver at 1x over the stacker window area."""
    px = base.load()
    rnd = Lcg(0x4D7563)  # "Muc"
    rowoff = [rnd.uniform(-2.2, 2.2) for _ in range(WIN_H)]
    for y in range(WIN_H):
        streak = 0.0
        c = grad([(0, SILVER_TOP), (1, SILVER_BOT)], y / (WIN_H - 1.0))
        for x in range(WIN_W):
            streak = streak * 0.82 + rnd.uniform(-1.0, 1.0) * 0.9
            v = rowoff[y] + streak
            px[x, y] = tuple(max(0, min(255, int(round(c[i] + v)))) for i in range(3))
    # the free areas of the sprite strip get the same flat silver
    for y in range(WIN_H, H):
        for x in range(W):
            px[x, y] = (206, 210, 219)
    for y in range(0, WIN_H):
        for x in range(WIN_W, W):
            px[x, y] = (206, 210, 219)


TITLE_FOCUS = [(0.0, (156, 166, 190)), (0.12, (118, 132, 164)),
               (0.55, (52, 68, 106)), (1.0, (22, 32, 60))]
TITLE_BLUR = [(0.0, (150, 154, 164)), (0.12, (118, 122, 134)),
              (0.55, (76, 82, 96)), (1.0, (50, 55, 66))]


def groove(img, x0, x1, y, focused):
    """A slim pill-shaped channel either side of the title text."""
    dark = (12, 18, 34) if focused else (36, 40, 50)
    light = (196, 204, 222) if focused else (150, 154, 164)
    fill_rrect_grad(img, x0, y, x1, y + 4, 2,
                    [(0, light), (1, lerp(light, dark, 0.35))],
                    outline=dark, ow=1.0)


def title_strip(img, y0, h, focused, round_bottom):
    """Title bar 275 x h at row y0 (1x coordinates)."""
    rect(img, 0, y0, WIN_W, y0 + h, CORNER)
    stops = TITLE_FOCUS if focused else TITLE_BLUR
    r = 4
    box_y1 = y0 + h + (0 if round_bottom else r + 1)
    # outline, then the gradient inside it; the square bottom part is cut off
    tmp = Image.new('RGB', (S(WIN_W), S(box_y1 - y0)), CORNER)
    fill_rrect_grad(tmp, 0, 0, WIN_W, box_y1 - y0, r,
                    [(t * h / (box_y1 - y0), c) for t, c in stops],
                    outline=FRAME_DARK if focused else (40, 44, 54), ow=1.0)
    img.paste(tmp.crop((0, 0, S(WIN_W), S(h))), (0, S(y0)))
    # top highlight line
    hi = (190, 198, 216) if focused else (168, 172, 180)
    ImageDraw.Draw(img).line([(S(4), S(y0 + 1) + 1), (S(WIN_W - 4), S(y0 + 1) + 1)],
                             fill=hi, width=2)


def title_text_and_grooves(img1x, imgss, y0, h, focused):
    """Grooves (SS) and the title (1x) for a title strip; returns nothing.
    Called in two passes: imgss is not None for the grooves, img1x for text."""
    tw = text_width(TITLE, "MuchFX2")
    cx = 132
    tx = cx - tw // 2
    gy = y0 + (h - 4) // 2
    if imgss is not None:
        groove(imgss, 7, tx - 6, gy, focused)
        groove(imgss, tx + tw + 6, 257, gy, focused)
    if img1x is not None:
        ty = y0 + (h - 7) // 2
        fg = (214, 222, 238) if focused else (170, 174, 184)
        sh = (10, 16, 32) if focused else (40, 44, 52)
        put_text(img1x, TITLE, "MuchFX2", tx + 1, ty + 1, sh, height=7)
        put_text(img1x, TITLE, "MuchFX2", tx, ty, fg, height=7)


def small_button(img, x, y, pressed):
    """9 x 9 small square button (window shade), like the title-bar buttons."""
    if pressed:
        stops = [(0, (112, 128, 164)), (1, (190, 202, 226))]
    else:
        stops = [(0, (250, 251, 253)), (1, (172, 180, 198))]
    fill_rrect_grad(img, x, y, x + 9, y + 9, 1.5, stops, outline=(10, 16, 30), ow=1.0)


def shade_glyph(img1x, x, y, shaded, pressed):
    o = 1 if pressed else 0
    px = img1x.load()
    if shaded:      # restore: small open box
        for i in range(3, 6):
            px[x + i + o, y + 3 + o] = GLYPH
            px[x + i + o, y + 5 + o] = GLYPH
        px[x + 3 + o, y + 4 + o] = GLYPH
        px[x + 5 + o, y + 4 + o] = GLYPH
    else:           # shade: a short bar
        for i in range(3, 6):
            px[x + i + o, y + 5 + o] = GLYPH
            px[x + i + o, y + 4 + o] = GLYPH


BTN_UP = [(0.0, (252, 252, 254)), (0.45, (228, 231, 238)),
          (0.55, (210, 214, 224)), (1.0, (178, 185, 200))]
BTN_DOWN = [(0.0, (112, 128, 164)), (0.5, (146, 162, 198)),
            (1.0, (190, 202, 226))]
BTN_LINE = (30, 38, 58)


def pill(img, x, y, w, h, pressed):
    """Pill button inside the cell (x,y,w,h), 1 px vertical margin."""
    y0, y1 = y + 1, y + h - 1
    r = (y1 - y0) / 2.0
    # soft drop shadow / light rim below
    fill_rrect_grad(img, x + 0.5, y0 + 0.75, x + w - 0.5, y1 + 0.75, r,
                    [(0, (246, 247, 250)), (1, (250, 251, 253))])
    fill_rrect_grad(img, x + 0.5, y0, x + w - 0.5, y1, r,
                    BTN_DOWN if pressed else BTN_UP, outline=BTN_LINE, ow=1.0)


def plus_glyph(img, cx, cy, o):
    rect(img, cx - 3 + o, cy - 0.5 + o, cx + 4 + o, cy + 1.5 + o, GLYPH)
    rect(img, cx - 0.5 + o, cy - 3 + o, cx + 1.5 + o, cy + 4 + o, GLYPH)


def minus_glyph(img, cx, cy, o):
    rect(img, cx - 3 + o, cy - 0.5 + o, cx + 4 + o, cy + 1.5 + o, GLYPH)


def tri(img, cx, cy, up, o, w=7.0, h=4.0, colour=GLYPH):
    cx += o + 0.5
    cy += o + 0.5
    if up:
        pts = [(cx - w / 2, cy + h / 2), (cx + w / 2, cy + h / 2), (cx, cy - h / 2)]
    else:
        pts = [(cx - w / 2, cy - h / 2), (cx + w / 2, cy - h / 2), (cx, cy + h / 2)]
    poly(img, pts, colour)


# button cells: (x, y, w, h, label, pressed sprite x) - same as butTab[]
BUTTONS = [
    (11, 86, 23, 18, '+', 19),
    (34, 86, 23, 18, '-', 42),
    (57, 86, 23, 18, 'CFG', 65),
    (80, 86, 23, 18, 'DOWN', 88),
    (103, 86, 23, 18, 'UP', 111),
    (208, 86, 23, 18, 'LOAD', 134),
    (231, 86, 23, 18, 'SAVE', 157),
    (143, 86, 47, 15, 'ABOUT', 180),
]
SPRITE_Y = 156


def button_glyph_ss(img, x, y, w, h, name, pressed):
    o = 1 if pressed else 0
    cx = x + w // 2
    cy = y + h // 2
    if name == '+':
        plus_glyph(img, cx - 1, cy - 1, o)
    elif name == '-':
        minus_glyph(img, cx - 1, cy - 1, o)
    elif name == 'DOWN':
        tri(img, cx - 1, cy - 1, False, o, 8.0, 4.5)
    elif name == 'UP':
        tri(img, cx - 1, cy - 1, True, o, 8.0, 4.5)


def button_label_1x(img, x, y, w, h, name, pressed):
    if name in ('CFG', 'LOAD', 'SAVE', 'ABOUT'):
        o = 1 if pressed else 0
        label(img, name, x + w // 2 + o, y + h // 2 - 1 + o)


DISPLAY = (8, 17, 258, 80)        # recessed list display, exclusive end
DISP_STOPS = [(0.0, (58, 86, 146)), (0.30, (34, 66, 132)),
              (0.32, (26, 56, 120)), (0.75, (24, 52, 112)),
              (1.0, (34, 64, 126))]


def display(img):
    x0, y0, x1, y1 = DISPLAY
    # recess: dark rim above/left, light rim below/right
    fill_rrect_grad(img, x0 - 1, y0 - 1, x1 + 1, y1 + 1, 5,
                    [(0, (150, 156, 172)), (1, (252, 252, 254))])
    fill_rrect_grad(img, x0, y0, x1, y1, 4, DISP_STOPS,
                    outline=(14, 24, 52), ow=1.0)
    # inner shadow along the top edge
    ImageDraw.Draw(img).line([(S(x0 + 3), S(y0 + 1) + 1), (S(x1 - 3), S(y0 + 1) + 1)],
                             fill=(16, 32, 72), width=3)


TRACK = (260, 18, 268, 79)        # scroll bar track (window coordinates)


def track(img, x):
    """Scroll channel, 8 x 61, drawn at column x, rows 18..79."""
    y0, y1 = TRACK[1], TRACK[3]
    fill_rrect_grad(img, x, y0, x + 8, y1, 3.5,
                    [(0, (150, 158, 176)), (1, (198, 204, 216))],
                    outline=(60, 70, 96), ow=1.0)
    # flat middle so the thumb fits anywhere
    rect(img, x + 1, y0 + 4, x + 7, y1 - 4, (172, 179, 194))
    rect(img, x + 1, y0 + 4, x + 2, y1 - 4, (150, 158, 176))


def thumb(img, x, y, dragging):
    stops = ([(0, (176, 200, 240)), (0.5, (128, 160, 216)), (1, (96, 128, 190))]
             if dragging else
             [(0, (252, 252, 254)), (0.5, (220, 224, 232)), (1, (176, 184, 200))])
    # horizontal gradient: draw on a rotated layer
    layer = Image.new('RGB', (S(18), S(8)))
    fill_rrect_grad(layer, 0, 0, 18, 8, 3.5, stops, outline=(30, 38, 58), ow=1.0)
    layer = layer.transpose(Image.ROTATE_90)
    mask = rrect_mask(layer.size, (0, 0, layer.size[0] - 1, layer.size[1] - 1), S(3.5))
    img.paste(layer, (S(x), S(y)), mask)
    grip = (70, 90, 130) if dragging else (110, 118, 136)
    for gy in (y + 7, y + 9, y + 11):
        rect(img, x + 2, gy, x + 6, gy + 1, grip)


def checkbox(img, x, y, ticked):
    fill_rrect_grad(img, x, y, x + 11, y + 11, 2,
                    [(0, (176, 186, 206)), (1, (244, 246, 250))],
                    outline=(10, 22, 54), ow=1.0)
    if ticked:
        pts = [(x + 2.2, y + 5.4), (x + 3.8, y + 4.0), (x + 4.9, y + 6.0),
               (x + 8.2, y + 1.9), (x + 9.6, y + 3.2), (x + 5.0, y + 9.2)]
        poly(img, pts, (16, 38, 96))


def frame(img):
    """Navy outline and silver bevel round the body (rows 12..116)."""
    d = ImageDraw.Draw(img)
    # body outline with rounded bottom corners; top is hidden by the title
    body = img.crop((0, 0, S(WIN_W), S(WIN_H)))
    outer = rrect_mask(body.size, (0, S(4), S(WIN_W) - 1, S(WIN_H) - 1), S(4))
    inner = rrect_mask(body.size, (S(1), S(4), S(WIN_W - 1) - 1, S(WIN_H - 1) - 1), S(3))
    inner2 = rrect_mask(body.size, (S(2), S(4), S(WIN_W - 2) - 1, S(WIN_H - 2) - 1), S(2))
    base = Image.new('RGB', body.size, CORNER)
    base.paste(Image.new('RGB', body.size, FRAME_DARK), (0, 0), outer)
    base.paste(Image.new('RGB', body.size, FRAME_NAVY), (0, 0), inner)
    base.paste(body, (0, 0), inner2)
    img.paste(base, (0, 0))
    # bevel: light line inside left/top, shadow inside right/bottom
    d.line([(S(2), S(12)), (S(2), S(WIN_H - 4))], fill=(250, 251, 253), width=SS)
    d.line([(S(WIN_W - 3), S(12)), (S(WIN_W - 3), S(WIN_H - 4))], fill=(160, 166, 182), width=SS)
    d.line([(S(4), S(WIN_H - 3)), (S(WIN_W - 4), S(WIN_H - 3))], fill=(160, 166, 182), width=SS)


def swatch(img1x, x, colour):
    px = img1x.load()
    for yy in range(SPRITE_Y, H):
        for xx in range(x, x + 4):
            px[xx, yy] = colour


# ------------------------------------------------------------------ main

def build():
    base = Image.new('RGB', (W, H))
    silver_noise_1x(base)
    img = base.resize((W * SS, H * SS), Image.NEAREST)

    # stacker window
    frame(img)
    title_strip(img, 0, 12, True, False)
    title_text_and_grooves(None, img, 0, 12, True)
    display(img)
    track(img, TRACK[0])
    tri(img, 263, 81, True, 0, 7.0, 3.5)       # scroll up   (rows 79..85)
    tri(img, 263, 87, False, 0, 7.0, 3.5)      # scroll down (rows 85..91)

    # inactive title, window-shade strips
    title_strip(img, 116, 12, False, False)
    title_text_and_grooves(None, img, 116, 12, False)
    for y0, foc in ((128, True), (142, False)):
        title_strip(img, y0, 14, foc, True)
        title_text_and_grooves(None, img, y0, 14, foc)

    # pressed-button sprites start with the silver that is behind the button
    for (x, y, w, h, name, sx) in BUTTONS:
        img.paste(img.crop((S(x), S(y), S(x + w), S(y + h))), (S(sx), S(SPRITE_Y)))
    img.paste(img.crop((S(264), S(3), S(273), S(12))), (S(1), S(SPRITE_Y)))
    img.paste(img.crop((S(264), S(131), S(273), S(140))), (S(10), S(SPRITE_Y)))
    # thumb sprites start with the flat middle of the track
    for sx in (227, 235):
        img.paste(img.crop((S(260), S(30), S(268), S(48))), (S(sx), S(SPRITE_Y)))

    for (x, y, w, h, name, sx) in BUTTONS:
        pill(img, x, y, w, h, False)
        button_glyph_ss(img, x, y, w, h, name, False)
        pill(img, sx, SPRITE_Y, w, h, True)
        button_glyph_ss(img, sx, SPRITE_Y, w, h, name, True)

    small_button(img, 264, 3, False)     # shade button, normal window
    small_button(img, 264, 131, False)   # ... in window-shade mode
    small_button(img, 1, SPRITE_Y, True)
    small_button(img, 10, SPRITE_Y, True)
    # the inactive strips carry the button as well (the code blits whole strips)
    small_button(img, 264, 119, False)
    small_button(img, 264, 145, False)

    thumb(img, 227, SPRITE_Y, False)
    thumb(img, 235, SPRITE_Y, True)
    checkbox(img, 243, SPRITE_Y, False)
    checkbox(img, 255, SPRITE_Y, True)

    # scroll track as the code copies it (column 275, rows 18..79)
    track(img, 275)

    out = img.resize((W, H), Image.BOX)

    # 1x pass: pixel-font text and pixel glyphs
    title_text_and_grooves(out, None, 0, 12, True)
    title_text_and_grooves(out, None, 116, 12, False)
    title_text_and_grooves(out, None, 128, 14, True)
    title_text_and_grooves(out, None, 142, 14, False)
    for (x, y, w, h, name, sx) in BUTTONS:
        button_label_1x(out, x, y, w, h, name, False)
        button_label_1x(out, sx, SPRITE_Y, w, h, name, True)
    for (x, y, shaded, pr) in ((264, 3, False, False), (264, 119, False, False),
                               (1, SPRITE_Y, False, True), (264, 131, True, False),
                               (264, 145, True, False), (10, SPRITE_Y, True, True)):
        shade_glyph(out, x, y, shaded, pr)

    # colour swatches (documentation only: the code has its own table)
    swatch(out, 266, TEXT_COLOUR)
    swatch(out, 270, SEL_COLOUR)

    # 8 bits per pixel like the 1999 skins; median cut, no dithering
    return out.quantize(colors=256, method=Image.MEDIANCUT, dither=Image.NONE)


def main():
    here = os.path.dirname(os.path.abspath(__file__))
    dest = sys.argv[1] if len(sys.argv) > 1 else os.path.join(
        here, '..', 'skins', 'muchfx_modern_skin.bmp')
    img = build()
    img.save(dest, format='BMP')
    print("wrote %s (%dx%d, %d colours)" % (dest, img.size[0], img.size[1],
                                           len(img.getcolors(256) or [])))


if __name__ == '__main__':
    main()
