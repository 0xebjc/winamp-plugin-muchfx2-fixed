#!/usr/bin/env python3
"""Renders what the stacker window looks like in a skin, by compositing the
skin bitmap the way WM_PAINT in src/muchfx.c does and drawing sample list
rows in the skin's colours (the values of skinTab[] in src/muchfx.c).

    python3 tools/preview_skin.py classic|fusion|modern|FILE.bmp out.png [scale] [state]

FILE.bmp: an external (custom) skin; colours from the .ini of the same
name beside it, as the plug-in reads them (defaults: classic colours).

state: "normal" (default), "pressed" (all buttons pressed, thumb dragged,
window inactive) or "shade" (window-shade mode, focused and inactive).
List text uses Liberation Sans (metric twin of Arial, the font the plug-in
asks Windows for), so line breaks and widths are close to, not exactly,
what Windows draws.  Development aid only; not needed for the build.
"""

import os
import sys

from PIL import Image, ImageDraw, ImageFont

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.join(HERE, '..')

# key: bitmap, fillList, listBg, selBg, text, textSel, textOff, textCrashed
SKINS = {
    'classic': ('skins/muchfx_main_skin.bmp', True, (0, 0, 0), (49, 49, 74),
                (0, 255, 0), (0, 255, 0), (0, 255, 0), (0, 255, 0)),
    'fusion': ('skins/muchfx_fusion_skin.bmp', True, (0, 0, 0), (49, 49, 49),
               (247, 123, 8), (247, 123, 8), (247, 123, 8), (247, 123, 8)),
    'modern': ('skins/muchfx_modern_skin.bmp', False, (28, 61, 125), (96, 130, 196),
               (196, 216, 255), (255, 255, 255), (138, 162, 210), (255, 168, 160)),
}

# butTab[]: size, window position, pressed sprite position
BUTTONS = [
    (23, 18, 11, 86, 19, 156), (23, 18, 34, 86, 42, 156),
    (23, 18, 57, 86, 65, 156), (23, 18, 80, 86, 88, 156),
    (23, 18, 103, 86, 111, 156), (23, 18, 208, 86, 134, 156),
    (23, 18, 231, 86, 157, 156), (47, 15, 143, 86, 180, 156),
    (9, 9, 264, 3, 1, 156),
]

ROWS = [  # (text, enabled, crashed)
    ("Center Cut - Sides", False, False),
    ("DFX", True, False),
    ("Enhancer 0.17", True, False),
    ("PaceMaker tempo/pitch controller v2.7", True, False),
]
SELECTED = 2

FONT_FILES = [
    '/usr/share/fonts/truetype/liberation/LiberationSans-Regular.ttf',
    '/usr/share/fonts/truetype/liberation2/LiberationSans-Regular.ttf',
    '/usr/share/fonts/truetype/dejavu/DejaVuSans.ttf',
]


def custom(bmp):
    """skin tuple for an external skin, colours as the plug-in reads them"""
    import configparser
    ini = os.path.splitext(bmp)[0] + '.ini'
    cp = configparser.ConfigParser()
    cp.read(ini)
    sec = cp['skin'] if cp.has_section('skin') else {}

    def col(k, d):
        try:
            return tuple(int(v) for v in sec[k].split(','))[:3]
        except (KeyError, ValueError):
            return d
    return (os.path.abspath(bmp), sec.get('fill_list', '1') != '0',
            col('list_bg', (0, 0, 0)), col('selected_bg', (49, 49, 74)),
            col('text', (0, 255, 0)), col('selected_text', (0, 255, 0)),
            col('unticked_text', (0, 255, 0)), col('crashed_text', (0, 255, 0)))


def blit(dst, dx, dy, w, h, src, sx, sy):
    dst.paste(src.crop((sx, sy, sx + w, sy + h)), (dx, dy))


def font():
    for f in FONT_FILES:
        if os.path.exists(f):
            # CreateFont(13, ...) asks for a 13 px cell: about 11 px em for Arial
            return ImageFont.truetype(f, 11)
    return ImageFont.load_default()


def window(skin, focused=True, pressed=False, scroll_drag=False):
    bmp, fill, bg, sel, text, tsel, toff, tbad = SKINS[skin]
    src = Image.open(os.path.join(ROOT, bmp)).convert('RGB')
    win = Image.new('RGB', (275, 116))
    blit(win, 0, 0, 275, 12, src, 0, 0 if focused else 116)
    blit(win, 0, 12, 275, 104, src, 0, 12)
    d = ImageDraw.Draw(win)
    f = font()
    for i, (label, en, bad) in enumerate(ROWS):
        r = (11, 22 + i * 13, 254, 34 + i * 13)
        if i == SELECTED:
            d.rectangle(r, fill=sel)
        elif fill:
            d.rectangle(r, fill=bg)
        blit(win, 16, 23 + i * 13, 11, 11, src, 255 if en else 243, 156)
        colour = tbad if bad else tsel if i == SELECTED else text if en else toff
        # clip at x = 255 like ExtTextOut(ETO_CLIPPED)
        layer = Image.new('RGB', (255 - 32, 13), (0, 0, 0))
        mask = Image.new('L', layer.size, 0)
        ImageDraw.Draw(mask).text((0, 1), label, font=f, fill=255)
        win.paste(Image.new('RGB', layer.size, colour), (32, 22 + i * 13), mask)
    blit(win, 260, 18, 8, 61, src, 275, 18)
    blit(win, 260, 20, 8, 18, src, 235 if scroll_drag else 227, 156)
    if pressed:
        for (sx, sy, x, y, xp, yp) in BUTTONS:
            blit(win, x, y, sx, sy, src, xp, yp)
    return win


def shade(skin):
    src = Image.open(os.path.join(ROOT, SKINS[skin][0])).convert('RGB')
    out = Image.new('RGB', (275, 14 * 2 + 4), (60, 60, 60))
    blit(out, 0, 0, 275, 14, src, 0, 128)
    blit(out, 0, 18, 275, 14, src, 0, 142)
    return out


def main():
    skin, dest = sys.argv[1], sys.argv[2]
    if skin.lower().endswith('.bmp'):
        SKINS['custom'] = custom(skin)
        skin = 'custom'
    scale = int(sys.argv[3]) if len(sys.argv) > 3 else 1
    state = sys.argv[4] if len(sys.argv) > 4 else 'normal'
    if state == 'pressed':
        img = window(skin, focused=False, pressed=True, scroll_drag=True)
    elif state == 'shade':
        img = shade(skin)
    else:
        img = window(skin)
    if scale != 1:
        img = img.resize((img.size[0] * scale, img.size[1] * scale), Image.NEAREST)
    img.save(dest)


if __name__ == '__main__':
    main()
