#!/usr/bin/env python3
"""Konvertiert das Blütenwerk-Logo (PNG) in LVGL-8-C-Arrays (RGB565, TRUE_COLOR_ALPHA).

    python3 tools/png2lvgl.py ../assets/logo_b.png src/ui/img_logo.c

Erzeugt zwei Größen: img_logo_big (128 px, Boot-Splash) und img_logo_small (36 px, Statusleiste).
Der dunkelgrüne Hintergrund wird über den Abstand zu #033028 in Transparenz umgerechnet,
so sitzt das Logo sauber auf jeder Fläche.
"""
import sys
from PIL import Image

BG = (3, 48, 40)
FG = (187, 255, 0)


def to_rgba(im):
    im = im.convert("RGBA")
    px = im.load()
    for y in range(im.height):
        for x in range(im.width):
            r, g, b, a = px[x, y]
            # Anteil Vordergrund (0..1) entlang der Achse BG->FG
            t = ((r - BG[0]) * (FG[0] - BG[0]) + (g - BG[1]) * (FG[1] - BG[1]) + (b - BG[2]) * (FG[2] - BG[2]))
            t /= float(sum((FG[i] - BG[i]) ** 2 for i in range(3)))
            t = max(0.0, min(1.0, t))
            px[x, y] = (FG[0], FG[1], FG[2], int(round(t * a)))
    return im


def emit(name, im):
    w, h = im.size
    data = bytearray()
    for r, g, b, a in im.getdata():
        c = ((r & 0xF8) << 8) | ((g & 0xFC) << 3) | (b >> 3)
        data += bytes([c & 0xFF, c >> 8, a])
    rows = []
    for i in range(0, len(data), 24):
        rows.append("  " + ", ".join(f"0x{v:02x}" for v in data[i:i + 24]) + ",")
    return (
        f"static const LV_ATTRIBUTE_LARGE_CONST uint8_t {name}_map[] = {{\n" + "\n".join(rows) + "\n};\n\n"
        f"const lv_img_dsc_t {name} = {{\n"
        f"  .header = {{ .cf = LV_IMG_CF_TRUE_COLOR_ALPHA, .always_zero = 0, .reserved = 0, .w = {w}, .h = {h} }},\n"
        f"  .data_size = {len(data)},\n"
        f"  .data = {name}_map,\n}};\n\n"
    )


def main(src, dst):
    base = Image.open(src).convert("RGBA")
    out = ["/* Automatisch erzeugt von tools/png2lvgl.py – nicht von Hand bearbeiten. */",
           '#include "lvgl.h"', ""]
    for name, size in (("img_logo_big", 128), ("img_logo_small", 36)):
        out.append(emit(name, to_rgba(base.resize((size, size), Image.LANCZOS))))
    open(dst, "w").write("\n".join(out))


if __name__ == "__main__":
    main(sys.argv[1], sys.argv[2])
