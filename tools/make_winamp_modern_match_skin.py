#!/usr/bin/env python3
"""Builds skins/winamp-modern-match: an external ("Custom") stacker skin that
matches Winamp's "Winamp Modern" skin, made from that skin's own artwork.

    python3 tools/make_skin_from_winamp_modern.py --skin "<Winamp Modern folder>" BASE_DIR
    python3 tools/make_winamp_modern_match_skin.py --skin "<Winamp Modern folder>" \
        --base BASE_DIR/dsp_muchfx_skin.bmp OUT_DIR

("the first custom skin" below is the output of the first command.)

writes OUT_DIR/dsp_muchfx_skin.bmp (283 x 174, 24 bit, same sprite layout as
muchfx's built-in skins) and OUT_DIR/dsp_muchfx_skin.ini.

What is kept, pixel for pixel, from --base (the first custom skin, made by
winamp-plugin-muchfx2-fixed/tools/make_skin_from_winamp_modern.py): the outer
frame, title strips, corners, bottom edge, the thin black line that runs round
the inside of the frame (window x=5 and x=269, y=16 and y=106), the window-
shade button and its sprites, the scroll track, the scroll thumb sprites and
the colour swatches.

What is new, all of it inside that black line (window x 6..268, y 17..105),
plus the matching pressed-button sprites and the two check-box sprites:

  * the metal panel follows an exponential tone curve: the player body's light
    silver for most of the height, darkening only in the bottom ~27 %
    (L = Lh - (Lh - Ld) * exp(-d / tau), d = rows above the black line), with
    Lh / Ld and the colour tint taken from the player's own body
    (window/main.png) and the player's fine horizontal brush lines added;
  * the list sits in the player's real song display: display.PNG composed the
    way player-normal-group.xml composes it (frame bevel, blue dotted screen,
    darker song-ticker band, side overlays, 13/255 re-glaze);
  * the buttons are built like the player's transport buttons: the recessed
    well (player.button.stop.bg) and the raised glossy face
    (player.button.stop / .pressed, icon removed), resized by keeping their
    outer rows and columns as they are and resampling only the middle, with
    black labels like the player's icons.

Every pixel that is not drawn by code comes from the skin folder or from
--base.  The skin's artwork belongs to its authors ("Winamp Modern" /
"Winamp5 Base Skin" by Sven Kistner, shipped with Winamp); its skin.xml says:
"Please feel free to use this skin as a reference point to build your new Winamp5 skins."
Credit them wherever the output is passed on (see
skins/winamp-modern-match/README.txt).  Deterministic: same inputs and Pillow version -> same bytes.
"""

import argparse
import math
import os
import re

from PIL import Image, ImageDraw

W, H = 283, 174
WIN_W, WIN_H = 275, 116
SPRITE_Y = 156

# inside of the black line of the first custom skin (inclusive)
IN_X0, IN_X1, IN_Y0, IN_Y1 = 6, 268, 17, 105

# song display placement: blue screen rows land on y 22..78, the darker
# song-ticker band starts at y 61 = the 4th list row
DISP_X, DISP_Y, DISP_W = 6, 17, 254

TRACK = (260, 18, 8, 61)            # scroll track (copied by the code from x=275)
ARROWS = (258, 80, 11, 11)          # hit areas: up 79..85, down 85..91

# butTab[]: x, y, w, h, label, pressed sprite x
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

TAU_FRACTION = 0.27   # the falloff reaches 95 % of the light tone this far up

LIST_COLOURS = {
    'list_bg': (28, 61, 125),         # not painted (fill_list=0)
    'selected_bg': (103, 136, 201),   # wasabi.list.text.selected.background
    'text': (255, 255, 255),          # font.display
    'selected_text': (255, 255, 255),
    'unticked_text': (172, 184, 208),
    'crashed_text': (255, 160, 160),
}


# ------------------------------------------------------------ skin reading

class Skin:
    ATTR = re.compile(r'([A-Za-z_][\w.\-]*)\s*=\s*"([^"]*)"')

    def __init__(self, root):
        self.root = root
        self.bitmaps = {}
        self.files = {}
        for d, dirs, files in os.walk(root):
            dirs.sort()
            for f in sorted(files):
                full = os.path.join(d, f)
                rel = os.path.relpath(full, root).replace(os.sep, '/').lower()
                self.files[rel] = full
        for rel, full in sorted(self.files.items()):
            if rel.endswith('.xml'):
                with open(full, 'r', encoding='utf-8', errors='replace') as fh:
                    data = re.sub(r'<!--.*?-->', '', fh.read(), flags=re.S)
                for body in re.findall(r'<bitmap\b([^>]*)>', data, flags=re.I):
                    a = dict(self.ATTR.findall(body))
                    if 'id' in a:
                        self.bitmaps.setdefault(a['id'].lower(), a)
        self.cache = {}

    def image(self, rel):
        key = rel.replace('\\', '/').lower()
        if key not in self.cache:
            if key not in self.files:
                raise SystemExit('skin file not found: %s' % rel)
            self.cache[key] = Image.open(self.files[key]).convert('RGBA')
        return self.cache[key]

    def bitmap(self, eid):
        a = self.bitmaps.get(eid.lower())
        if a is None:
            raise SystemExit("element not in the skin's XML: %s" % eid)
        img = self.image(a['file'])
        x, y = int(a.get('x', 0)), int(a.get('y', 0))
        w = int(a.get('w', img.width - x))
        h = int(a.get('h', img.height - y))
        # some elements ask for more rows than the file has: clip like Wasabi
        return img.crop((x, y, min(x + w, img.width), min(y + h, img.height)))


# ---------------------------------------------------------------- helpers

def lum(p):
    return 0.299 * p[0] + 0.587 * p[1] + 0.114 * p[2]


def resize_rgba(img, size):
    if img.size == size:
        return img.copy()
    return img.convert('RGBa').resize(size, Image.BILINEAR).convert('RGBA')


def stadium(img, w, h, centre, radii, ring=4.0, ss=4):
    """Redraws a round player button piece (well or face) as a w x h pill.

    Every target pixel is mapped back onto the round source along its ray
    from the pill's core line: its distance in from the pill's edge e becomes
    the source distance in from the circle's edge, 1:1 for the outer `ring`
    pixels (rim, groove, outline keep their real pixel widths) and evenly
    compressed further in (the face's highlight and shade bands keep their
    order and proportions).  Supersampled ss x ss, premultiplied alpha."""
    src = img.load()
    sw, sh = img.size
    cxs, cys = centre
    rx, ry = radii
    R = (rx + ry) / 2.0
    r = h / 2.0
    ring = min(ring, r * 0.5)
    a0, a1 = r, w - r                      # core line y = h/2, x in a0..a1

    def sample(x, y):                      # bilinear, premultiplied
        x -= 0.5
        y -= 0.5
        x0, y0 = int(math.floor(x)), int(math.floor(y))
        fx, fy = x - x0, y - y0
        acc = [0.0, 0.0, 0.0, 0.0]
        for (xx, yy, wt) in ((x0, y0, (1 - fx) * (1 - fy)), (x0 + 1, y0, fx * (1 - fy)),
                             (x0, y0 + 1, (1 - fx) * fy), (x0 + 1, y0 + 1, fx * fy)):
            if wt == 0 or not (0 <= xx < sw and 0 <= yy < sh):
                continue
            p = src[xx, yy]
            al = p[3] / 255.0
            acc[0] += p[0] * al * wt
            acc[1] += p[1] * al * wt
            acc[2] += p[2] * al * wt
            acc[3] += al * wt
        return acc

    out = Image.new('RGBA', (w, h), (0, 0, 0, 0))
    opx = out.load()
    for y in range(h):
        for x in range(w):
            acc = [0.0, 0.0, 0.0, 0.0]
            for j in range(ss):
                for i in range(ss):
                    px_ = x + (i + 0.5) / ss
                    py_ = y + (j + 0.5) / ss
                    qx = min(max(px_, a0), a1)
                    dx, dy = px_ - qx, py_ - r
                    dist = math.hypot(dx, dy)
                    if dist < 1e-6:
                        dx, dy, dist = 0.0, -1.0, 1e-6
                    e = r - dist
                    if e >= ring:
                        es = ring + (e - ring) * (R - ring) / (r - ring)
                    else:
                        es = e
                    sr = R - es
                    s_ = sample(cxs + dx / dist * sr * rx / R, cys + dy / dist * sr * ry / R)
                    for k in range(4):
                        acc[k] += s_[k]
            n = ss * ss
            al = acc[3] / n
            if al <= 0:
                continue
            opx[x, y] = tuple(int(round(min(255, acc[k] / n / al))) for k in range(3)) + \
                (int(round(al * 255)),)
    return out


def tile_h(piece, width):
    out = Image.new('RGBA', (width, piece.height), (0, 0, 0, 0))
    for x in range(0, width, piece.width):
        out.paste(piece, (x, 0))
    return out


def with_alpha(img, a):
    r, g, b, al = img.split()
    al = al.point(lambda v: v * a // 255)
    return Image.merge('RGBA', (r, g, b, al))


def remove_icon(face, mask):
    """Fills the icon pixels (mask) of a button face row by row, linearly
    between the nearest clean face pixels left and right of it."""
    out = face.copy()
    px = out.load()
    w, h = face.size
    for y in range(h):
        xs = [x for x in range(w) if mask(x, y)]
        if not xs:
            continue
        x0, x1 = min(xs) - 1, max(xs) + 1
        while x0 > 0 and mask(x0, y):
            x0 -= 1
        while x1 < w - 1 and mask(x1, y):
            x1 += 1
        a, b = px[x0, y], px[x1, y]
        for x in range(x0 + 1, x1):
            t = (x - x0) / (x1 - x0)
            px[x, y] = tuple(int(round(a[i] + (b[i] - a[i]) * t)) for i in range(3)) + (255,)
    return out


# 3 x 5 capitals for labels on the small faces
NARROW = {
    'A': ".#.|#.#|###|#.#|#.#", 'B': "##.|#.#|##.|#.#|##.",
    'C': "###|#..|#..|#..|###", 'D': "##.|#.#|#.#|#.#|##.",
    'E': "###|#..|##.|#..|###", 'F': "###|#..|##.|#..|#..",
    'G': "###|#..|#.#|#.#|###", 'L': "#..|#..|#..|#..|###",
    'O': "###|#.#|#.#|#.#|###", 'S': "###|#..|###|..#|###",
    'T': "###|.#.|.#.|.#.|.#.", 'U': "#.#|#.#|#.#|#.#|###",
    'V': "#.#|#.#|#.#|#.#|.#.",
}


def narrow_text(dst, text, cx, top, colour):
    w = 4 * len(text) - 1
    x = cx - w // 2
    px = dst.load()
    for c in text:
        for ry, row in enumerate(NARROW[c].split('|')):
            for rx, bit in enumerate(row):
                if bit == '#':
                    px[x + rx, top + ry] = colour + (255,)
        x += 4


class BitmapFont:
    """Wasabi bitmap font (Winamp text.bmp character order)."""
    ORDER = ['ABCDEFGHIJKLMNOPQRSTUVWXYZ"@  ', '0123456789….:()-\'!_+\\/[]^&%,=$#']

    def __init__(self, skin, eid, fid):
        a = skin.bitmaps.get(fid.lower(), {})
        b = skin.bitmaps[eid.lower()]
        self.cw = int(a.get('charwidth', b.get('charwidth', 6)))
        self.ch = int(a.get('charheight', b.get('charheight', 8)))
        self.img = skin.bitmap(eid)

    def glyph(self, c):
        for row, chars in enumerate(self.ORDER):
            i = chars.find(c)
            if i >= 0:
                return self.img.crop((i * self.cw, row * self.ch,
                                      (i + 1) * self.cw, (row + 1) * self.ch))
        return None

    def ink(self, text):
        box = None
        for c in text:
            b = self.glyph(c).getbbox()
            if b:
                box = b if box is None else (min(box[0], b[0]), min(box[1], b[1]),
                                             max(box[2], b[2]), max(box[3], b[3]))
        return box

    def draw(self, dst, text, x, y, colour):
        for c in text:
            g = self.glyph(c)
            if g is not None:
                dst.paste(Image.new('RGBA', g.size, colour + (255,)), (x, y), g.split()[3])
            x += self.cw


# ------------------------------------------------------------ the metal

class Metal:
    """Tone curve and tint of the player body (window/main.png)."""

    def __init__(self, skin):
        main = skin.bitmap('player.main.left')          # window/main.png 0..180
        px = main.load()
        cols = range(20, 40)                            # under the transport buttons
        self.rows = []
        for y in range(main.height):
            c = [px[x, y] for x in cols]
            self.rows.append(tuple(sum(p[i] for p in c) / len(c) for i in range(3)))
        L = [lum(p) for p in self.rows]
        self.player_lum = L
        # dark end: the darkest row of the bottom pod; light end: the upper body
        self.dark_row = min(range(90, main.height - 2), key=lambda y: L[y])
        self.Ld = L[self.dark_row]
        upper = range(8, 40)
        self.Lh = sum(L[y] for y in upper) / len(upper)
        # tint: player colours sorted by luminance, interpolated
        pts = sorted((L[y], self.rows[y]) for y in range(1, self.dark_row + 1))
        self.lut = pts
        # brush lines: residual of the upper body against its own smooth trend
        self.streak = []
        for y in upper:
            s = sum(L[y + k] for k in range(-3, 4) if 1 <= y + k < 60) / 7
            self.streak.append(L[y] - s)
        # top shadow under the frame (player rows 1..6 against the plateau)
        self.top = [L[y] - self.Lh for y in range(1, 7)]

    def colour(self, l):
        pts = self.lut
        if l <= pts[0][0]:
            return pts[0][1]
        if l >= pts[-1][0]:
            c = pts[-1][1]
            d = l - pts[-1][0]
            return tuple(v + d for v in c)
        for (la, ca), (lb, cb) in zip(pts, pts[1:]):
            if la <= l <= lb:
                t = 0 if lb == la else (l - la) / (lb - la)
                return tuple(ca[i] + (cb[i] - ca[i]) * t for i in range(3))
        return pts[-1][1]

    def curve(self, n):
        """Luminance for n rows, top to bottom (last row = just above the
        black line).  tau puts the 95 % point at TAU_FRACTION of the height."""
        tau = (TAU_FRACTION * n) / math.log(20)
        self.tau = tau
        out = []
        for i in range(n):
            d = n - 1 - i
            l = self.Lh - (self.Lh - self.Ld) * math.exp(-d / tau)
            # brush lines and top shadow fade out where the falloff starts
            k = 1 - math.exp(-d / tau)
            l += self.streak[i % len(self.streak)] * k
            if i < len(self.top):
                l += self.top[i] * k
            out.append(l)
        return out


# ------------------------------------------------------------ builder

class Builder:
    def __init__(self, skin, base):
        self.s = skin
        self.base = base.convert('RGBA')
        self.img = self.base.copy()
        self.metal = Metal(skin)
        self.font = BitmapFont(skin, 'bitmapfont.player.smallfont', 'player.smallfont')
        self.ink = (0, 0, 0)

        # transport button pieces (stop: round, symmetric, square icon)
        self.well = skin.bitmap('player.button.stop.bg')
        face = skin.bitmap('player.button.stop')
        pressed = skin.bitmap('player.button.stop.pressed')
        fw, fh = face.size
        fpx, ppx = face.load(), pressed.load()
        cx0, cx1, cy0, cy1 = fw // 3, 2 * fw // 3 + 1, fh // 3, 2 * fh // 3 + 1

        def hole(x, y):
            return cx0 <= x < cx1 and cy0 <= y < cy1 and fpx[x, y][3] < 128

        def icon(x, y):
            return cx0 <= x < cx1 and cy0 <= y < cy1 and ppx[x, y][3] > 128 and lum(ppx[x, y]) < 40
        self.face = remove_icon(face, hole)
        # centre and radii of the round well (its alpha box)
        l, t, r, b = self.well.getbbox()
        self.centre = ((l + r) / 2.0, (t + b) / 2.0)
        self.radii = ((r - l) / 2.0, (b - t) / 2.0)
        self._cache = {}
        # pressed: the real pressed face (shadow at the top, no lower glint),
        # 12 % darker so the state reads at muchfx's small button size
        fp = remove_icon(pressed, icon)
        r_, g_, b_, a_ = fp.split()
        dim = lambda v: v * 88 // 100
        self.face_pressed = Image.merge('RGBA', (r_.point(dim), g_.point(dim), b_.point(dim), a_))

    # -- panel ---------------------------------------------------------------
    def panel(self):
        img = self.img
        n = IN_Y1 - IN_Y0 + 1
        self.curve = self.metal.curve(n)
        d = ImageDraw.Draw(img)
        for i, l in enumerate(self.curve):
            c = tuple(int(round(min(255, max(0, v)))) for v in self.metal.colour(l))
            d.line((IN_X0, IN_Y0 + i, IN_X1, IN_Y0 + i), fill=c + (255,))

    def display(self):
        s = self.s
        w = DISP_W
        out = Image.new('RGBA', (w, 67), (0, 0, 0, 0))

        def three(left, centre, right, y, tile, alpha=255):
            l, c, r = left, centre, right
            mid = w - 120
            c = tile_h(c, mid) if tile else c.resize((mid, c.height), Image.NEAREST)
            row = Image.new('RGBA', (w, max(l.height, c.height, r.height)), (0, 0, 0, 0))
            row.paste(l, (0, 0))
            row.paste(c, (60, 0))
            row.paste(r, (w - 60, 0))
            if alpha != 255:
                row = with_alpha(row, alpha)
            out.alpha_composite(row, (0, y))

        b = 'player.display.'
        three(s.bitmap(b + 'bg.left'), s.bitmap(b + 'bg.center'), s.bitmap(b + 'bg.right'), 0, False)
        three(s.bitmap(b + 'left'), s.bitmap(b + 'center'), s.bitmap(b + 'right'), 0, True)
        three(s.bitmap(b + 'songticker.bg.left'), s.bitmap(b + 'songticker.bg.center'),
              s.bitmap(b + 'songticker.bg.right'), 44, True)
        out.alpha_composite(s.bitmap(b + 'left.overlay'), (0, 0))
        out.alpha_composite(s.bitmap(b + 'right.overlay'), (w - 21, 0))
        three(s.bitmap(b + 'left'), s.bitmap(b + 'center'), s.bitmap(b + 'right'), 0, True, 13)
        self.img.alpha_composite(out, (DISP_X, DISP_Y))

    # -- buttons -------------------------------------------------------------
    def well_face(self, w, h, pressed):
        """Well and face resized to w x h together (same cuts for both)."""
        key = (w, h, pressed)
        if key not in self._cache:
            face = self.face_pressed if pressed else self.face
            self._cache[key] = (stadium(self.well, w, h, self.centre, self.radii),
                                stadium(face, w, h, self.centre, self.radii))
        return self._cache[key]

    def face_box(self, w, h):
        _, face = self.well_face(w, h, False)
        return face.getbbox()

    def button(self, dst, x, y, w, h, label, pressed):
        well, face = self.well_face(w, h, pressed)
        dst.alpha_composite(well, (x, y))
        dst.alpha_composite(face, (x, y))
        l, t, r, b = face.getbbox()
        # centre of the face's flat part (its outline is 1 px darker at the bottom)
        cx = x + (l + r) // 2
        cy = y + (t + b - 1) // 2
        off = 1 if pressed else 0
        cx += off
        cy += off
        px = dst.load()
        k = self.ink + (255,)
        if label == '+':
            for i in range(-3, 4):
                for j in (0, 1):
                    px[cx + i, cy - 1 + j] = k
                    px[cx - 1 + j, cy + i] = k
        elif label == '-':
            for i in range(-3, 4):
                for j in (0, 1):
                    px[cx + i, cy - 1 + j] = k
        elif label in ('UP', 'DOWN'):
            g = self.s.bitmap('wasabi.button.label.arrow.' + label.lower())
            gx, gy = cx - g.width // 2, cy - g.height // 2
            dst.paste(Image.new('RGBA', g.size, k), (gx, gy), g.split()[3])
        elif label == 'ABOUT':
            box = self.font.ink(label)
            ink_w = self.font.cw * (len(label) - 1) + (box[2] - box[0])
            self.font.draw(dst, label, cx - ink_w // 2 - box[0],
                           cy - (box[3] - box[1]) // 2 - box[1], self.ink)
        else:
            narrow_text(dst, label, cx, cy - 2, self.ink)

    def arrows(self):
        """Scroll up / down: one small transport-style button in the corner."""
        x, y, w, h = ARROWS
        well, face = self.well_face(w, h, False)
        self.img.alpha_composite(well, (x, y))
        self.img.alpha_composite(face, (x, y))
        px = self.img.load()
        k = self.ink + (255,)
        cx = x + w // 2
        for i in range(3):                       # up: rows 82..84, down: 86..88
            for j in range(-i, i + 1):
                px[cx + j, y + 2 + i] = k
                px[cx + j, y + h - 3 - i] = k

    # -- check boxes ---------------------------------------------------------
    def checkbox(self, on):
        """11 x 11, drawn like the display's indicator boxes: light rim, the
        display blue inside; the tick in the display font colour."""
        disp = self.img.crop((16, 23, 27, 60)).convert('RGB')
        pts = list(disp.getdata())
        avg = tuple(sum(p[i] for p in pts) // len(pts) for i in range(3))
        tile = Image.new('RGBA', (11, 11), avg + (255,))
        d = ImageDraw.Draw(tile)
        d.rectangle((1, 1, 9, 9), outline=(182, 202, 235, 255))
        d.rectangle((2, 2, 8, 8), fill=(14, 39, 85, 255))
        if on:
            tick = [(3, 5), (4, 6), (5, 7), (6, 6), (7, 5), (7, 4), (8, 3)]
            px = tile.load()
            for (tx, ty) in tick:
                px[tx, ty] = (255, 255, 255, 255)
                px[tx, ty - 1] = (255, 255, 255, 255)
        return tile

    # -- all -------------------------------------------------------------------
    def build(self):
        img = self.img
        self.panel()
        self.display()
        # scroll track: unchanged piece of the first custom skin
        tx, ty, tw, th = TRACK
        img.paste(self.base.crop((275, ty, 275 + tw, ty + th)), (tx, ty))
        self.arrows()
        # pressed sprites start with what is behind the button in the window
        for (x, y, w, h, label, sx) in BUTTONS:
            img.paste(img.crop((x, y, x + w, y + h)), (sx, SPRITE_Y))
        for (x, y, w, h, label, sx) in BUTTONS:
            self.button(img, x, y, w, h, label, False)
            self.button(img, sx, SPRITE_Y, w, h, label, True)
        img.paste(self.checkbox(False), (243, SPRITE_Y))
        img.paste(self.checkbox(True), (255, SPRITE_Y))
        return img.convert('RGB')


def write_ini(path):
    lines = ['; muchfx "Winamp Modern match" skin colours, written by tools/make_winamp_modern_match_skin.py',
             '; fill_list=0: the list shows the song display drawn in the bitmap',
             '[skin]',
             'fill_list=0']
    for k in ('list_bg', 'selected_bg', 'text', 'selected_text', 'unticked_text', 'crashed_text'):
        lines.append('%s=%d,%d,%d' % ((k,) + LIST_COLOURS[k]))
    with open(path, 'w', newline='\r\n') as f:
        f.write('\n'.join(lines) + '\n')


def main():
    ap = argparse.ArgumentParser(description=__doc__.split('\n')[0])
    ap.add_argument('--skin', required=True, help='folder of the "Winamp Modern" skin')
    ap.add_argument('--base', required=True, help='first custom skin dsp_muchfx_skin.bmp')
    ap.add_argument('out_dir')
    ap.add_argument('--report', action='store_true', help='print the tone curves')
    a = ap.parse_args()
    base = Image.open(a.base)
    if base.size != (W, H):
        raise SystemExit('base skin must be %dx%d' % (W, H))
    b = Builder(Skin(a.skin), base)
    img = b.build()
    os.makedirs(a.out_dir, exist_ok=True)
    bmp = os.path.join(a.out_dir, 'dsp_muchfx_skin.bmp')
    img.save(bmp, format='BMP')
    write_ini(os.path.join(a.out_dir, 'dsp_muchfx_skin.ini'))
    print('wrote %s' % bmp)
    if a.report:
        m = b.metal
        print('player body: Lh=%.1f (rows 8..39)  Ld=%.1f (row %d)  tau=%.2f px'
              % (m.Lh, m.Ld, m.dark_row, m.tau))
        print('d(rows above bottom)  player body (main.png x20..39)  v2 panel')
        n = len(b.curve)
        for d in list(range(0, 30, 2)) + list(range(30, 89, 6)):
            pl = m.player_lum[m.dark_row - d] if m.dark_row - d >= 0 else float('nan')
            v2 = lum(b.metal.colour(b.curve[n - 1 - d])) if d < n else float('nan')
            print('%2d %6.1f %6.1f' % (d, pl, v2))


if __name__ == '__main__':
    main()
