#!/usr/bin/env python3
"""Builds a stacker skin from the "Winamp Modern" skin installed on
your own machine, for the plug-in's "custom" skin choice.

    python3 tools/make_skin_from_winamp_modern.py [--skin DIR] OUT_DIR

writes OUT_DIR/dsp_muchfx_skin.bmp (283 x 174, 24 bits per pixel, same
sprite layout as the built-in skins) and OUT_DIR/dsp_muchfx_skin.ini (list
colours).  Copy both into the player's Plugins settings folder or beside
dsp_muchfx.dll, then right-click the stacker window: Skin > Custom.

The script contains code only.  Every pixel of the result is cut from the
skin folder given with --skin (default: the usual install path); pieces are
found through the skin's own XML element maps (<bitmap id=... file=... x=
y= w= h=>), not by fixed coordinates.  The skin's artwork belongs to its
authors ("Winamp Modern" / "Winamp5 Base Skin" by Sven Kistner, shipped with
Winamp); its skin.xml says: "Please feel free to use this skin as a reference
point to build your new Winamp5 skins."  Credit them if you pass the output
on.  (The repository ignores skins/local/ and *.local.bmp for your own
experiments.)

Needs Pillow.  The skin's default colour theme is assumed (its gamma groups
are all zero), so the PNGs are used as they are.
"""

import argparse
import os
import re
import sys

from PIL import Image, ImageDraw, ImageFont

W, H = 283, 174          # skin bitmap
WIN_W, WIN_H = 275, 116  # stacker window
TITLE_H = 12             # title strip in the window
SHADE_H = 14             # window-shade strip
SPRITE_Y = 156           # row of the pressed-state sprites

DEFAULT_SKIN_DIRS = [
    r"C:\Program Files (x86)\Winamp\Skins\Winamp Modern",
    r"C:\Program Files\Winamp\Skins\Winamp Modern",
]

# the stacker's buttons: (x, y, w, h, label, pressed sprite x) = butTab[]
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
LIST = (8, 17, 258, 80)          # list panel (exclusive end); rows 22..74
TRACK = (260, 18, 8, 61)         # scroll track x, y, w, h (copied from x=275)
CORNER_FILL = (16, 20, 28, 255)  # outside the rounded corners


# ------------------------------------------------------------- skin reading

class Skin:
    """Element maps of a Wasabi (Winamp 5 modern) skin."""

    ATTR = re.compile(r'([A-Za-z_][\w.\-]*)\s*=\s*"([^"]*)"')

    def __init__(self, root):
        self.root = root
        self.bitmaps = {}
        self.colors = {}
        self.texts = {}
        self._files = {}
        for d, _, files in os.walk(root):
            for f in files:
                full = os.path.join(d, f)
                rel = os.path.relpath(full, root).replace(os.sep, '/').lower()
                self._files[rel] = full
        for rel, full in sorted(self._files.items()):
            if rel.endswith('.xml'):
                self._scan(full)
        self._cache = {}

    def _scan(self, path):
        with open(path, 'r', encoding='utf-8', errors='replace') as f:
            data = re.sub(r'<!--.*?-->', '', f.read(), flags=re.S)
        for tag, body in re.findall(r'<(bitmap|color|text)\b([^>]*)>', data, flags=re.I):
            a = dict(self.ATTR.findall(body))
            if 'id' not in a:
                continue
            key = a['id'].lower()
            table = {'bitmap': self.bitmaps, 'color': self.colors,
                     'text': self.texts}[tag.lower()]
            table.setdefault(key, a)    # first definition wins

    def file(self, rel):
        full = self._files.get(rel.replace('\\', '/').lower())
        if not full:
            raise SystemExit("skin file not found: %s" % rel)
        return full

    def image(self, rel):
        if rel not in self._cache:
            self._cache[rel] = Image.open(self.file(rel)).convert('RGBA')
        return self._cache[rel]

    def bitmap(self, eid):
        a = self.bitmaps.get(eid.lower())
        if a is None:
            raise SystemExit("element not in the skin's XML: %s" % eid)
        img = self.image(a['file'])
        if 'x' in a or 'w' in a:
            x, y = int(a.get('x', 0)), int(a.get('y', 0))
            w, h = int(a.get('w', img.width - x)), int(a.get('h', img.height - y))
            img = img.crop((x, y, x + w, y + h))
        return img

    def color(self, cid, default):
        a = self.colors.get(cid.lower())
        if not a:
            return default
        try:
            return tuple(int(v) for v in a['value'].split(','))[:3]
        except (KeyError, ValueError):
            return default


# ---------------------------------------------------------------- helpers

def tile_h(piece, width):
    """Repeats piece horizontally to width."""
    out = Image.new('RGBA', (width, piece.height), (0, 0, 0, 0))
    for x in range(0, width, piece.width):
        out.paste(piece, (x, 0))
    return out


def tile_v(piece, height):
    out = Image.new('RGBA', (piece.width, height), (0, 0, 0, 0))
    for y in range(0, height, piece.height):
        out.paste(piece, (0, y))
    return out


def three_slice(left, center, right, width):
    out = Image.new('RGBA', (width, max(left.height, center.height, right.height)), (0, 0, 0, 0))
    out.paste(tile_h(center, width - left.width - right.width), (left.width, 0))
    out.paste(left, (0, 0))
    out.paste(right, (width - right.width, 0))
    return out


def keep_rows(img, rows):
    out = Image.new('RGBA', (img.width, len(rows)))
    for i, r in enumerate(rows):
        out.paste(img.crop((0, r, img.width, r + 1)), (0, i))
    return out


def keep_cols(img, cols):
    out = Image.new('RGBA', (len(cols), img.height))
    for i, c in enumerate(cols):
        out.paste(img.crop((c, 0, c + 1, img.height)), (i, 0))
    return out


def squeeze(img, w, h):
    """Shrinks a piece to w x h by dropping its middle rows and columns, so
    outlines and rounded ends stay intact (cutting, not scaling)."""
    def pick(n, k):
        if k >= n:
            return list(range(n))
        a = (k + 1) // 2
        return list(range(a)) + list(range(n - (k - a), n))
    return keep_cols(keep_rows(img, pick(img.height, h)), pick(img.width, w))


def over(dst, piece, x, y):
    dst.alpha_composite(piece, (x, y))


def fill_outside(piece, seeds):
    """Transparent pixels connected to the given seed points (the corners
    cut away by the window region) become CORNER_FILL."""
    px = piece.load()
    w, h = piece.size
    todo = [s for s in seeds if px[s][3] == 0]
    seen = set()
    while todo:
        x, y = todo.pop()
        if (x, y) in seen or not (0 <= x < w and 0 <= y < h) or px[x, y][3] != 0:
            continue
        seen.add((x, y))
        px[x, y] = CORNER_FILL
        todo += [(x + 1, y), (x - 1, y), (x, y + 1), (x, y - 1)]
    return piece


def ink_columns(img, x0, x1, rows):
    """Columns in x0..x1 that contain dark pixels."""
    px = img.load()
    return [x for x in range(x0, x1)
            if any(px[x, y][3] > 128 and sum(px[x, y][:3]) < 150 for y in rows)]


class BitmapFont:
    """Wasabi bitmap font (fixed cells, Winamp text.bmp character order)."""

    ORDER = ['ABCDEFGHIJKLMNOPQRSTUVWXYZ"@  ', '0123456789\u2026.:()-\'!_+\\/[]^&%,=$#']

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
                g = self.img.crop((i * self.cw, row * self.ch, (i + 1) * self.cw, (row + 1) * self.ch))
                return g
        return None

    def ink_box(self, text):
        """(left, top, right, bottom) of the ink of a text run."""
        box = None
        for c in text:
            b = self.glyph(c).getbbox()
            if b:
                box = b if box is None else (min(box[0], b[0]), min(box[1], b[1]),
                                             max(box[2], b[2]), max(box[3], b[3]))
        return box

    def width(self, text):
        return self.cw * len(text)

    def draw(self, dst, text, x, y, colour):
        for c in text:
            g = self.glyph(c)
            if g is not None:
                a = g.split()[3]
                dst.paste(Image.new('RGBA', g.size, colour + (255,)), (x, y), a)
            x += self.cw


# 3 x 5 capitals, used only where the skin's own font is too wide (LOAD,
# SAVE: four 6-pixel cells do not fit a 23-pixel button)
NARROW = {
    'A': ".#.|#.#|###|#.#|#.#", 'D': "##.|#.#|#.#|#.#|##.",
    'E': "###|#..|##.|#..|###", 'L': "#..|#..|#..|#..|###",
    'O': "###|#.#|#.#|#.#|###", 'S': "###|#..|###|..#|###",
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


def title_font(size):
    """The title bar asks for Arial bold; use it (or a metric twin) when present."""
    windir = os.environ.get('WINDIR', r'C:\Windows')
    for f in [os.path.join(windir, 'Fonts', 'arialbd.ttf'),
              '/usr/share/fonts/truetype/liberation/LiberationSans-Bold.ttf',
              '/usr/share/fonts/truetype/liberation2/LiberationSans-Bold.ttf',
              '/usr/share/fonts/truetype/dejavu/DejaVuSans-Bold.ttf']:
        if os.path.exists(f):
            return ImageFont.truetype(f, size)
    return None


# ------------------------------------------------------------ composition

class Builder:
    def __init__(self, skin):
        self.s = skin
        self.img = Image.new('RGBA', (W, H), (127, 135, 149, 255))
        t = skin.texts.get('window.titlebar.title', {})
        self.title_colour = skin.color(t.get('color', 'titlebar.text.color'), (255, 255, 255))
        sc = t.get('shadowcolor', '0,0,0').split(',')
        self.title_shadow = tuple(int(v) for v in sc[:3])
        self.title_upper = t.get('forceuppercase', '1') == '1'
        self.inactive_alpha = int(t.get('inactiveAlpha', '128'))
        self.font = BitmapFont(skin, 'bitmapfont.player.smallfont', 'player.smallfont')
        self.btn_text = skin.color('wasabi.button.text', (0, 0, 0))

    # -- title strips ----------------------------------------------------
    def title_strip(self, h, active):
        s = self.s
        full = three_slice(s.bitmap('wasabi.frame.top.left'), s.bitmap('wasabi.frame.top'),
                           s.bitmap('wasabi.frame.top.right'), WIN_W)
        n = full.height                       # 18 in Winamp Modern
        drop = n - h                          # drop rows from the flat middle
        mid = n // 2 + 1
        rows = list(range(0, mid - (drop + 1) // 2)) + list(range(mid + drop // 2, n))
        strip = keep_rows(full, rows)
        base = Image.new('RGBA', strip.size, CORNER_FILL)
        fill_outside(strip, [(0, 0), (WIN_W - 1, 0)])
        base.alpha_composite(strip)

        # text, centred over the title area of the standard frame
        text = "MuchFX\u00b2"
        if self.title_upper:
            text = text.upper().replace('\u00b2', '\u00b2')
        font = title_font(11)
        d = ImageDraw.Draw(base)
        if font:
            l, t, r, b = d.textbbox((0, 0), text, font=font)
            tw = r - l
            tx = (WIN_W - tw) // 2 - l
            ty = (h - (b - t)) // 2 - t
        else:
            tw = self.font.width(text)
            tx, ty = (WIN_W - tw) // 2, (h - 8) // 2

        # streaks either side (titlebar group x=20, w=-39; 5 px gap)
        suffix = 'active' if active else 'inactive'
        sl = s.bitmap('wasabi.titlebar.left.' + suffix)
        sm = s.bitmap('wasabi.titlebar.center.' + suffix)
        sr = s.bitmap('wasabi.titlebar.right.' + suffix)
        bb = sm.getbbox() or (0, 0, sm.width, sm.height)
        sy = (h - (bb[1] + bb[3])) // 2
        left_x0, left_x1 = 20, (WIN_W - tw) // 2 - 6
        right_x0, right_x1 = (WIN_W + tw) // 2 + 6, WIN_W - 19
        for x0, x1 in ((left_x0, left_x1), (right_x0, right_x1)):
            if x1 - x0 > sl.width + sr.width:
                base.alpha_composite(three_slice(sl, sm, sr, x1 - x0), (x0, sy))

        layer = Image.new('RGBA', base.size, (0, 0, 0, 0))
        dl = ImageDraw.Draw(layer)
        a = 255 if active else self.inactive_alpha
        if font:
            dl.text((tx + 1, ty + 1), text, font=font, fill=self.title_shadow + (a,))
            dl.text((tx, ty), text, font=font, fill=self.title_colour + (a,))
        else:
            self.font.draw(layer, text, (WIN_W - tw) // 2, ty, self.title_colour)
        base.alpha_composite(layer)
        return base

    def shade_button(self, eid):
        return squeeze(self.s.bitmap(eid), 9, 9)

    # -- body ---------------------------------------------------------------
    def body(self):
        s = self.s
        img = self.img
        tex = s.bitmap('wasabi.frame.basetexture').convert('RGBA')
        tex = tex.resize((WIN_W, WIN_H), Image.BILINEAR)     # group background, stretched
        img.paste(tex, (0, 0))

        y0 = TITLE_H
        tl, tc, tr = (s.bitmap('wasabi.window2.' + k) for k in ('topleft', 'topcenter', 'topright'))
        over(img, three_slice(tl, tc, tr, WIN_W), 0, y0)
        left, right = s.bitmap('wasabi.window2.left'), s.bitmap('wasabi.window2.right')
        bl = s.bitmap('wasabi.window2.bottomleft.nostatus')
        bc = s.bitmap('wasabi.window2.bottomcenter.nostatus')
        br = s.bitmap('wasabi.window2.bottomright.nostatus')
        side_top = y0 + tl.height
        side_h = WIN_H - bl.height - side_top
        over(img, tile_v(left, side_h), 0, side_top)
        over(img, tile_v(right, side_h), WIN_W - right.width, side_top)
        bl = fill_outside(bl.copy(), [(0, bl.height - 1)])
        br = fill_outside(br.copy(), [(br.width - 1, br.height - 1)])
        over(img, bl, 0, WIN_H - bl.height)
        over(img, tile_h(bc, WIN_W - bl.width - br.width), bl.width, WIN_H - bc.height)
        over(img, br, WIN_W - br.width, WIN_H - br.height)

        # list panel: the playlist's colours with the frame's black edge
        lb = s.color('wasabi.list.background', (28, 61, 125))
        d = ImageDraw.Draw(img)
        x0, y0, x1, y1 = LIST
        d.rectangle((x0, y0, x1 - 1, y1 - 1), fill=(0, 0, 0, 255))
        d.rectangle((x0 + 1, y0 + 1, x1 - 2, y1 - 2), fill=lb + (255,))
        self.list_bg = lb

        # scroll track (real track piece, middle columns dropped to 8 px)
        tx, ty, tw, th = TRACK
        track = tile_v(squeeze(s.bitmap('wasabi.scrollbar.vertical.background'), tw, 999), th)
        over(img, track, tx, ty)
        over(img, track, WIN_W, ty)           # the copy the code blits from

        # scroll up / down arrows (button label glyphs)
        up, dn = s.bitmap('wasabi.button.label.arrow.up'), s.bitmap('wasabi.button.label.arrow.down')
        over(img, up, 264 - up.width // 2, 80)
        over(img, dn, 264 - dn.width // 2, 86)

    # -- buttons -------------------------------------------------------------
    def pill(self, eid, width, pressed):
        """Blank pill of the given width from a playlist button: its two
        rounded ends plus a plain column of its face.  The cut points are
        measured on the normal image and used for the pressed one too."""
        n = self.s.bitmap(eid)
        b = self.s.bitmap(eid + '.pressed') if pressed else n
        px = n.load()
        mid = n.height // 2
        dark = [x for x in range(n.width) if px[x, mid][3] > 128 and sum(px[x, mid][:3]) < 60]
        # the outline is soft; the first black column on the middle row is
        # where the icon starts, everything left of it is the rounded end
        end_w = dark[0] if dark else 5
        face = b.crop((end_w - 1, 0, end_w, b.height))
        left = b.crop((0, 0, end_w, b.height))
        right = b.crop((b.width - end_w, 0, b.width, b.height))
        return three_slice(left, face, right, width)

    def icon(self, eid, pressed):
        """The round icon at the left of a playlist button (normal image
        measured, pressed image cut when pressed)."""
        n = self.s.bitmap(eid)
        b = self.s.bitmap(eid + '.pressed') if pressed else n
        mid = n.height // 2
        cols = ink_columns(n, 2, n.width // 2, range(mid - 3, mid + 4))
        run = [cols[0]]
        for c in cols[1:]:
            if c != run[-1] + 1:
                break
            run.append(c)
        if pressed:
            # the pressed image may shift its face; take the ink run there
            # that holds the normal icon's centre column (or the next one)
            centre = (run[0] + run[-1]) // 2
            pcols = ink_columns(b, run[0] - 2, run[-1] + 3, range(mid - 3, mid + 4))
            segs, cur = [], []
            for c in pcols:
                if cur and c != cur[-1] + 1:
                    segs.append(cur)
                    cur = []
                cur.append(c)
            if cur:
                segs.append(cur)
            if segs:
                run = min(segs, key=lambda g: 0 if g[0] <= centre <= g[-1]
                          else min(abs(g[0] - centre), abs(g[-1] - centre)))
                if len(run) < 5:            # a lone outline column: keep size
                    run = list(range(run[0], run[0] + len(cols[:7])))
        return b.crop((run[0], 0, run[-1] + 1, b.height))

    def button(self, x, y, w, h, label, pressed):
        img = self.img
        s = self.s
        pill = self.pill('player.pl.button.add', w, pressed)
        py = y + (h - pill.height) // 2
        over(img, pill, x, py)
        cx = x + w // 2
        if label in ('+', '-'):
            ic = self.icon('player.pl.button.add' if label == '+' else 'player.pl.button.rem', pressed)
            over(img, ic, cx - ic.width // 2, py)
        elif label in ('UP', 'DOWN'):
            g = s.bitmap('wasabi.button.label.arrow.' + label.lower())
            over(img, g, cx - g.width // 2, py + (pill.height - g.height) // 2)
        else:
            box = self.font.ink_box(label)
            ink_w = self.font.width(label) - self.font.cw + (box[2] - box[0]) if box else 0
            if ink_w <= w - 6:
                gx = cx - ink_w // 2 - (box[0] if box else 0)
                gy = py + (pill.height - (box[3] - box[1])) // 2 - box[1]
                self.font.draw(img, label, gx, gy, self.btn_text)
            else:
                narrow_text(img, label, cx, py + (pill.height - 5) // 2, self.btn_text)

    def checkbox(self, eid):
        b = self.s.bitmap(eid)
        box = b.crop((0, 0, min(16, b.width), b.height))
        bb = box.getbbox() or (0, 0, 11, 11)
        cx, cy = (bb[0] + bb[2]) // 2, (bb[1] + bb[3]) // 2
        tile = Image.new('RGBA', (11, 11), self.list_bg + (255,))
        tile.alpha_composite(box.crop((cx - 5, cy - 5, cx + 6, cy + 6)))
        return tile

    def thumb(self, eid, bg):
        t = squeeze(self.s.bitmap(eid), 8, 18)
        out = bg.copy()
        out.alpha_composite(t)
        return out

    # -- all -----------------------------------------------------------------
    def build(self):
        img = self.img
        self.body()
        over(img, self.title_strip(TITLE_H, True), 0, 0)
        over(img, self.title_strip(TITLE_H, False), 0, WIN_H)
        over(img, self.title_strip(SHADE_H, True), 0, 128)
        over(img, self.title_strip(SHADE_H, False), 0, 142)

        # pressed sprites start with what is behind the button in the window
        for (x, y, w, h, label, sx) in BUTTONS:
            img.paste(img.crop((x, y, x + w, y + h)), (sx, SPRITE_Y))
        for (x, y, w, h, label, sx) in BUTTONS:
            self.button(x, y, w, h, label, False)
            self.button(sx, SPRITE_Y, w, h, label, True)

        # window-shade buttons: normal window (264,3), shade strip (264,131)
        over(img, self.shade_button('wasabi.button.winshade'), 264, 3)
        over(img, self.shade_button('wasabi.button.winshade.inactive'), 264, WIN_H + 3)
        over(img, self.shade_button('shade.button.winshade'), 264, 131)
        over(img, self.shade_button('shade.button.winshade'), 264, 145)
        img.paste(img.crop((264, 3, 273, 12)), (1, SPRITE_Y))
        over(img, self.shade_button('wasabi.button.winshade.pressed'), 1, SPRITE_Y)
        img.paste(img.crop((264, 131, 273, 140)), (10, SPRITE_Y))
        over(img, self.shade_button('shade.button.winshade.pressed'), 10, SPRITE_Y)

        # scroll thumb normal / dragged, on the track
        tx, ty, tw, th = TRACK
        bg = img.crop((tx, ty + 20, tx + tw, ty + 38))
        img.paste(self.thumb('wasabi.scrollbar.vertical.button', bg), (227, SPRITE_Y))
        img.paste(self.thumb('wasabi.scrollbar.vertical.button.pressed', bg), (235, SPRITE_Y))

        # check boxes off / on
        img.paste(self.checkbox('drawer.options.checkbox.w181.off'), (243, SPRITE_Y))
        img.paste(self.checkbox('drawer.options.checkbox.w181.on'), (255, SPRITE_Y))

        # colour swatches (documentation; the .ini holds the real values)
        d = ImageDraw.Draw(img)
        d.rectangle((266, SPRITE_Y, 269, H - 1), fill=self.colours()['text'] + (255,))
        d.rectangle((270, SPRITE_Y, 273, H - 1), fill=self.colours()['selected_bg'] + (255,))
        return img.convert('RGB')

    def colours(self):
        s = self.s
        return {
            'list_bg': s.color('wasabi.list.background', (28, 61, 125)),
            'selected_bg': s.color('wasabi.list.text.selected.background', (103, 136, 201)),
            'text': s.color('wasabi.list.text', (255, 255, 255)),
            'selected_text': s.color('wasabi.list.text.selected', (214, 228, 255)),
            'unticked_text': s.color('wasabi.button.dimmedText', (149, 156, 169)),
            'crashed_text': (255, 150, 150),
        }


def write_ini(path, colours, skin_dir):
    lines = ["; muchfx custom skin colours, written by make_skin_from_winamp_modern.py",
             "; from: %s" % skin_dir,
             "[skin]",
             "fill_list=1"]
    for k in ('list_bg', 'selected_bg', 'text', 'selected_text', 'unticked_text', 'crashed_text'):
        lines.append("%s=%d,%d,%d" % ((k,) + tuple(colours[k])))
    with open(path, 'w', newline='\r\n') as f:
        f.write('\n'.join(lines) + '\n')


def main():
    ap = argparse.ArgumentParser(description=__doc__.split('\n')[0])
    ap.add_argument('--skin', help='folder of the installed "Winamp Modern" skin')
    ap.add_argument('out_dir', help='folder for dsp_muchfx_skin.bmp and .ini')
    args = ap.parse_args()
    skin_dir = args.skin
    if not skin_dir:
        skin_dir = next((d for d in DEFAULT_SKIN_DIRS if os.path.isdir(d)), None)
        if not skin_dir:
            sys.exit("Winamp Modern skin not found; give its folder with --skin")
    if not os.path.isfile(os.path.join(skin_dir, 'skin.xml')):
        sys.exit("no skin.xml in %s" % skin_dir)

    b = Builder(Skin(skin_dir))
    img = b.build()
    assert img.size == (W, H)
    os.makedirs(args.out_dir, exist_ok=True)
    bmp = os.path.join(args.out_dir, 'dsp_muchfx_skin.bmp')
    ini = os.path.join(args.out_dir, 'dsp_muchfx_skin.ini')
    img.save(bmp, format='BMP')
    write_ini(ini, b.colours(), skin_dir)
    print("wrote %s\nwrote %s" % (bmp, ini))


if __name__ == '__main__':
    main()
