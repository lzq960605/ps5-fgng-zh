"""Generate menu_font.h for the in-game menu (menu_draw.h): DejaVu Sans / Sans Bold at the sizes the menu uses plus
Simplified Chinese glyphs (Noto Sans SC, OFL) for the faces that show Chinese text, two pre-drawn images (the sparkle's
glow, the X logo) and the colour tables for HDR output.

Glyphs are 4-bit coverage, each one cropped to its ink box with its offset from the pen (PIL's 'la' anchor: left,
ascender) and its advance. DejaVu fonts: Bitstream Vera license + public-domain DejaVu changes, see
third_party/dejavu-fonts/LICENSE (the notice must stay with the font data). Noto Sans SC: SIL Open Font License 1.1.
    DEJAVU_DIR=<dir with DejaVuSans.ttf/DejaVuSans-Bold.ttf> CJK_REG=<NotoSansSC-Regular.otf> \
    CJK_BOLD=<NotoSansSC-Bold.otf> python3 native/m3b3/gen_menu_font_zh.py
"""
import math
import os
import re
import sys

from PIL import Image, ImageDraw, ImageFilter, ImageFont

HERE = os.path.dirname(os.path.abspath(__file__))
FONTS = os.environ.get('DEJAVU_DIR') or (sys.argv[1] if len(sys.argv) > 1 else '/usr/share/fonts/truetype/dejavu')
REG, BOLD = os.path.join(FONTS, 'DejaVuSans.ttf'), os.path.join(FONTS, 'DejaVuSans-Bold.ttf')
CJK_REG = os.environ.get('CJK_REG', '/usr/share/fonts/opentype/noto/NotoSansSC-Regular.otf')
CJK_BOLD = os.environ.get('CJK_BOLD', '/usr/share/fonts/opentype/noto/NotoSansSC-Bold.otf')
OUT = os.path.join(HERE, 'menu_font.h')

ASCII = ''.join(chr(c) for c in range(32, 127))
CAPS = ' ABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789'
ICONS = ('⚡✦▣☰✂◉☀≋✕'  # the main page's icons
         '⚙◷↻≈◈▤▦←'      # overlay & patches, and that page's
         '⇥⊗★✚')                                       # skip intro, close fix, preset, save preset
# (enum name, ttf, px, characters) - the order is the MF_* enum in the header
FACES = [
    ('MF_TITLE', BOLD, 86, CAPS + '-'),  # '-': the title is PS5-MVFG (V0.10 menu styles)
    ('MF_SUB', BOLD, 30, CAPS + '-.·&'),  # (zh) + small CJK set below
    ('MF_STAT', BOLD, 26, CAPS + '-./°%'),  # (zh) + small CJK set
    ('MF_ROW', REG, 42, ASCII + '’'),  # (zh) + label CJK set
    ('MF_ROWB', BOLD, 42, ASCII + '’'),  # (zh) + label CJK set
    ('MF_PILL', BOLD, 30, CAPS + '%×-.°→'),  # (zh) + small CJK set
    ('MF_ICON', REG, 46, ICONS),
    ('MF_CHEV', BOLD, 56, '›'),
    ('MF_SPARK', REG, 92, '✦'),
    ('MF_HELP', REG, 27, ASCII + '’×·→'),  # (zh) + all CJK chars
    ('MF_FOOT', BOLD, 24, CAPS + '+@_-.○'),  # (zh) + small CJK set
]
# which CJK character set each face gets: 'small' (short strings: values, titles, banners, footer), 'label' (row
# labels), 'all' (help lines: every CJK character used in the menu)
CJK_FOR = {'MF_SUB': 'small', 'MF_STAT': 'small', 'MF_PILL': 'small', 'MF_FOOT': 'small',
           'MF_ROW': 'label', 'MF_ROWB': 'label', 'MF_HELP': 'all'}


def wide(ch):
    return ord(ch) >= 0x2000


def collect_sets():
    """CJK characters the menu shows, from the translated sources."""
    src = ''
    for fn in ('menu_draw.h', 'menu.inc', 'menu_preview.cpp'):
        try:
            src += open(os.path.join(HERE, fn), encoding='utf-8').read() + '\n'
        except OSError:
            pass
    src = re.sub(r'/\*.*?\*/', '', src, flags=re.S)
    strings = [m.group(1) for m in re.finditer(r'"((?:[^"\\]|\\.)*)"', src)]
    allset = set(ch for s in strings for ch in s if wide(ch))
    small = set()
    for s in strings:
        if len(s) <= 20:
            small |= set(ch for ch in s if wide(ch))
    # labels: the second string of a row entry {"icon", "Label", n, {...}
    labels = set('更多补丁')
    for m in re.finditer(r'\{\s*"[^"]*",\s*"([^"]{1,25})",\s*\d+,\s*\{', src):
        labels |= set(ch for ch in m.group(1) if wide(ch))
    # make sure everything shown with a small face is there: the page titles / subtitle live in menu_draw.h
    for s in ('调校', '游戏补丁', '你的 XML 补丁', '超分', '帧生成  ·  '):
        small |= set(ch for ch in s if wide(ch))
    small |= labels
    return allset, small, small  # row labels use the same set (labels are short strings)


ALL_CJK, SMALL_CJK, LABEL_CJK = collect_sets()
print('CJK chars: all %d, small %d, label %d' % (len(ALL_CJK), len(SMALL_CJK), len(LABEL_CJK)))

glyphs, bits = [], bytearray()
fonts = []
for name, ttf, px, chars in FACES:
    basefont = ImageFont.truetype(ttf, px)
    cjkfont = None
    extra = CJK_FOR.get(name)
    if extra:
        cjkfont = ImageFont.truetype(CJK_BOLD if name in ('MF_SUB', 'MF_STAT', 'MF_PILL', 'MF_FOOT', 'MF_ROWB')
                                     else CJK_REG, px)
        cset = {'small': SMALL_CJK, 'label': LABEL_CJK, 'all': ALL_CJK}[extra]
        chars = chars + ''.join(sorted(cset))
    cjk_dy = (cjkfont.getmetrics()[0] - basefont.getmetrics()[0]) if cjkfont is not None else 0
    first = len(glyphs)
    for ch in sorted(set(chars)):
        font = cjkfont if (cjkfont is not None and wide(ch)) else basefont
        # draw with a margin, then crop to the ink (getbbox's horizontal extent is the advance box, not the ink)
        x0, y0, x1, y1 = font.getbbox(ch, anchor='la')
        pad = px // 2
        big_ = Image.new('L', (max(x1 - x0, 1) + 2 * pad, max(y1 - y0, 1) + 2 * pad), 0)
        ImageDraw.Draw(big_).text((pad - x0, pad - y0), ch, font=font, fill=255, anchor='la')
        ink = big_.point(lambda v: 255 if v >= 9 else 0).getbbox()  # coverage below 9/255 is 0 at 4 bits
        off = len(bits)
        w = h = 0
        if ink:
            img = big_.crop(ink)
            w, h = img.size
            x0, y0 = x0 - pad + ink[0], y0 - pad + ink[1]
            if font is cjkfont:
                y0 -= cjk_dy  # places the CJK baseline where the face's Latin baseline is
            px4 = [min(15, (v + 8) // 17) for v in img.tobytes()]
            if len(px4) & 1:
                px4.append(0)
            bits += bytes(px4[i] | (px4[i + 1] << 4) for i in range(0, len(px4), 2))
        glyphs.append((ord(ch), w, h, x0, y0, font.getlength(ch), off))
    fonts.append((name, first, len(glyphs) - first, px))

# the sparkle's glow: the glyph blurred (radius 14), relative to the glyph's pen position
spark = ImageFont.truetype(REG, 92)
x0, y0, x1, y1 = spark.getbbox('✦', anchor='la')
M = 56
gl = Image.new('L', (x1 - x0 + 2 * M, y1 - y0 + 2 * M), 0)
ImageDraw.Draw(gl).text((M - x0, M - y0), '✦', font=spark, fill=255, anchor='la')
gl = gl.filter(ImageFilter.GaussianBlur(14))
bb = gl.point(lambda v: 255 if v > 0 else 0).getbbox()
gl = gl.crop(bb)
glow = (gl.width, gl.height, x0 - M + bb[0], y0 - M + bb[1], gl.tobytes())

# the X logo (a 26 px box): a wide outlined stroke top-left -> bottom-right and a thin one the other way, drawn 4x and
# downsampled; its image starts one pixel up and left of the box
XS = 26
big = Image.new('L', (XS * 4 + 8, XS * 4 + 8), 0)
dr = ImageDraw.Draw(big)
S = XS * 4
P = lambda pts: [(4 + u * S, 4 + v * S) for u, v in pts]
dr.polygon(P([(0.0, 0.0), (0.30, 0.0), (1.0, 1.0), (0.70, 1.0)]), fill=255)
dr.polygon(P([(0.115, 0.07), (0.27, 0.07), (0.885, 0.93), (0.73, 0.93)]), fill=0)
dr.polygon(P([(0.885, 0.0), (0.97, 0.0), (0.585, 0.44), (0.545, 0.385)]), fill=255)
dr.polygon(P([(0.455, 0.56), (0.415, 0.615), (0.115, 1.0), (0.03, 1.0)]), fill=255)
xl = big.resize((XS + 2, XS + 2), Image.LANCZOS)
xlogo = (xl.width, xl.height, -1, -1, xl.tobytes())

# colour tables for HDR output: sRGB code -> linear, and linear BT.2020 (1.0 = 203 cd/m2, the BT.2408 reference
# white) -> 10-bit PQ code, indexed by sqrt(linear) * 4095 (finer steps near black)
srgb_lin = [(c / 255) / 12.92 if c / 255 <= 0.04045 else ((c / 255 + 0.055) / 1.055) ** 2.4 for c in range(256)]
m1, m2, c1, c2, c3 = 0.1593017578125, 78.84375, 0.8359375, 18.8515625, 18.6875


def pq(y):
    yp = y ** m1
    return ((c1 + c2 * yp) / (1 + c3 * yp)) ** m2


pq_lut = [round(pq(((i / 4095) ** 2) * 203 / 10000) * 1023) for i in range(4096)]


def arr(vals, per=24):
    vals = list(vals)
    return ',\n'.join('  ' + ','.join(str(v) for v in vals[i:i + per]) for i in range(0, len(vals), per))


with open(OUT, 'w', newline='\n') as f:
    f.write('/* generated by gen_menu_font_zh.py - do not edit. Glyph data rasterized from DejaVu Sans and DejaVu Sans Bold\n'
            ' * (Copyright (c) 2003 by Bitstream, Inc. All Rights Reserved. Bitstream Vera is a trademark of Bitstream,\n'
            ' * Inc. DejaVu changes are in public domain.) - license: third_party/dejavu-fonts/LICENSE.\n'
            ' * (zh) Chinese glyphs rasterized from Noto Sans SC (SIL Open Font License 1.1). */\n')
    f.write('#pragma once\n#include <stdint.h>\n\n')
    f.write('enum\n{\n' + ''.join(f'    {n},\n' for n, *_ in fonts) + '    MF_COUNT\n};\n')
    f.write('struct mf_glyph\n{\n    uint32_t cp;\n    int16_t w, h, xoff, yoff; /* ink box, from the pen (left, ascender) */\n'
            '    float adv;\n    uint32_t off; /* into g_mf_bits: w * h 4-bit values, low nibble first */\n};\n')
    f.write('struct mf_font\n{\n    uint16_t first, count, px;\n};\n')
    f.write('struct mf_image\n{\n    int16_t w, h, xoff, yoff;\n    const uint8_t *a; /* 8-bit coverage */\n};\n\n')
    f.write('static const mf_font g_mf_fonts[MF_COUNT] = {\n' +
            ''.join(f'    {{{a}, {c}, {p}}}, /* {n} */\n' for n, a, c, p in fonts) + '};\n')
    f.write(f'static const mf_glyph g_mf_glyphs[{len(glyphs)}] = {{\n')
    for cp, w, h, xo, yo, adv, off in glyphs:
        f.write(f'    {{0x{cp:x}, {w}, {h}, {xo}, {yo}, {adv:.4f}f, {off}}},\n')
    f.write('};\n')
    f.write(f'static const uint8_t g_mf_bits[{len(bits)}] = {{\n{arr(bits, 32)}\n}};\n')
    for nm, (w, h, xo, yo, data) in (('glow', glow), ('xlogo', xlogo)):
        f.write(f'static const uint8_t g_mf_{nm}_a[{len(data)}] = {{\n{arr(data, 32)}\n}};\n')
        f.write(f'static const mf_image g_mf_{nm} = {{{w}, {h}, {xo}, {yo}, g_mf_{nm}_a}};\n')
    f.write(f'#define MF_XLOGO_BOX {XS}\n')
    f.write('static const float g_mf_srgb_lin[256] = {\n' + arr((f'{v:.7f}f' for v in srgb_lin), 8) + '\n};\n')
    f.write('static const uint16_t g_mf_pq[4096] = {\n' + arr(pq_lut, 32) + '\n};\n')
print('wrote', OUT, len(glyphs), 'glyphs,', len(bits), 'bytes of 4-bit coverage, glow', glow[:4], 'x logo', xlogo[:4])
