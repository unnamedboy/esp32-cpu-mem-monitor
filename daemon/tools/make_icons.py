"""Draws the daemon's app icon and tray menu icons.

Usage:
    python daemon/tools/make_icons.py <icons-dir> [--preview <png>]

Writes AppIcon.ico (16-256 px) and <name>_<size>.png menu icons (16, 20, 24,
32 px) into <icons-dir>. Every size is drawn separately at 4x and scaled
down, so small sizes get their own simplified drawing instead of a blurry
downscale. Needs Pillow (pip install pillow).
"""

import argparse
import math
from pathlib import Path

from PIL import Image, ImageDraw

SUPERSAMPLE = 4

# Gauge colours, taken from assets/SQ52_CPU_MEM_1to1.svg.
GREEN = "#54A85B"
AMBER = "#D39A24"
RED = "#C8453C"
FACE = "#1F2633"
LIGHT = "#F5F7FA"
TICK = "#AEB6C2"
MENU_INK = "#2B2F36"

APP_SIZES = [16, 20, 24, 32, 40, 48, 64, 128, 256]
MENU_SIZES = [16, 20, 24, 32]

# Scale: 270 degrees with the gap at the bottom. Angles follow Pillow:
# degrees clockwise from 3 o'clock.
SCALE_START = 135.0
SCALE_SWEEP = 270.0
NEEDLE_FRACTION = 0.65


def scale_angle(fraction):
    return SCALE_START + SCALE_SWEEP * fraction


def polar(cx, cy, radius, degrees):
    rad = math.radians(degrees)
    return (cx + radius * math.cos(rad), cy + radius * math.sin(rad))


def circle_box(cx, cy, radius):
    return [cx - radius, cy - radius, cx + radius, cy + radius]


def draw_arc(draw, cx, cy, radius, start, end, fill, width):
    """Clockwise arc from start to end degrees; end may exceed 360."""
    box = circle_box(cx, cy, radius)
    while end - start > 0:
        stop = min(end, (math.floor(start / 360.0) + 1) * 360.0)
        draw.arc(box, start % 360.0, stop - 360.0 * math.floor(start / 360.0), fill=fill, width=int(round(width)))
        start = stop


def finish(canvas, size):
    return canvas.resize((size, size), Image.LANCZOS)


def draw_app_icon(size):
    s = size * SUPERSAMPLE
    small = size <= 20
    img = Image.new("RGBA", (s, s), (0, 0, 0, 0))
    d = ImageDraw.Draw(img)
    c = s / 2.0

    outer = s * 0.48
    rim = s * (0.075 if small else 0.05)
    d.ellipse(circle_box(c, c, outer), fill=LIGHT)
    d.ellipse(circle_box(c, c, outer - rim), fill=FACE)

    arc_width = s * (0.14 if small else 0.09)
    arc_radius = outer - rim - s * (0.05 if small else 0.06) - arc_width / 2.0
    segments = [(0.0, 0.6, GREEN), (0.6, 0.8, AMBER), (0.8, 1.0, RED)]
    for start, end, colour in segments:
        draw_arc(d, c, c, arc_radius + arc_width / 2.0, scale_angle(start), scale_angle(end), colour, arc_width)

    if size >= 48:
        tick_inner = arc_radius - arc_width / 2.0 - s * 0.02
        tick_outer = tick_inner - s * 0.07
        for i in range(11):
            a = scale_angle(i / 10.0)
            d.line([polar(c, c, tick_inner, a), polar(c, c, tick_outer, a)], fill=TICK, width=max(1, int(s * 0.018)))

    needle_angle = scale_angle(NEEDLE_FRACTION)
    tip = polar(c, c, arc_radius + arc_width * 0.2, needle_angle)
    half_base = s * (0.065 if small else 0.04)
    left = polar(c, c, half_base, needle_angle - 90)
    right = polar(c, c, half_base, needle_angle + 90)
    tail = polar(c, c, s * (0.06 if small else 0.08), needle_angle + 180)
    d.polygon([tip, left, tail, right], fill=LIGHT)

    hub = s * (0.1 if small else 0.075)
    d.ellipse(circle_box(c, c, hub), fill=LIGHT)
    if not small:
        d.ellipse(circle_box(c, c, hub * 0.4), fill=FACE)
    return finish(img, size)


def round_line(d, points, width, fill):
    d.line(points, fill=fill, width=int(round(width)), joint="curve")
    r = width / 2.0
    for x, y in (points[0], points[-1]):
        d.ellipse([x - r, y - r, x + r, y + r], fill=fill)


def menu_canvas(size):
    s = size * SUPERSAMPLE
    img = Image.new("RGBA", (s, s), (0, 0, 0, 0))
    return img, ImageDraw.Draw(img), s


def scaled(s, points):
    return [(x * s, y * s) for x, y in points]


def draw_pause(size):
    img, d, s = menu_canvas(size)
    r = s * 0.04
    d.rounded_rectangle(scaled(s, [(0.24, 0.18), (0.42, 0.82)]), radius=r, fill=MENU_INK)
    d.rounded_rectangle(scaled(s, [(0.58, 0.18), (0.76, 0.82)]), radius=r, fill=MENU_INK)
    return finish(img, size)


def draw_resume(size):
    img, d, s = menu_canvas(size)
    d.polygon(scaled(s, [(0.28, 0.16), (0.28, 0.84), (0.84, 0.5)]), fill=MENU_INK)
    return finish(img, size)


def draw_settings(size):
    img, d, s = menu_canvas(size)
    c = s / 2.0
    for i in range(8):
        a = i * 45.0
        tooth = [polar(c, c, s * 0.46, a - 11), polar(c, c, s * 0.46, a + 11),
                 polar(c, c, s * 0.30, a + 18), polar(c, c, s * 0.30, a - 18)]
        d.polygon(tooth, fill=MENU_INK)
    d.ellipse(circle_box(c, c, s * 0.33), fill=MENU_INK)
    d.ellipse(circle_box(c, c, s * 0.14), fill=(0, 0, 0, 0))
    return finish(img, size)


def draw_pair(size):
    img, d, s = menu_canvas(size)
    w = s * 0.1
    rune = scaled(s, [(0.28, 0.32), (0.72, 0.68), (0.5, 0.88), (0.5, 0.12), (0.72, 0.32), (0.28, 0.68)])
    round_line(d, rune, w, MENU_INK)
    return finish(img, size)


def draw_log(size):
    img, d, s = menu_canvas(size)
    w = s * 0.09
    page = scaled(s, [(0.22, 0.1), (0.6, 0.1), (0.8, 0.3), (0.8, 0.9), (0.22, 0.9), (0.22, 0.1)])
    d.line(page, fill=MENU_INK, width=int(round(w)), joint="curve")
    d.line(scaled(s, [(0.6, 0.1), (0.6, 0.3), (0.8, 0.3)]), fill=MENU_INK, width=int(round(w)), joint="curve")
    for y in (0.48, 0.62, 0.76):
        round_line(d, scaled(s, [(0.36, y), (0.66, y)]), w * 0.85, MENU_INK)
    return finish(img, size)


def draw_observability(size):
    img, d, s = menu_canvas(size)
    pulse = scaled(s, [(0.06, 0.56), (0.28, 0.56), (0.4, 0.24), (0.54, 0.82), (0.66, 0.42), (0.74, 0.56), (0.94, 0.56)])
    round_line(d, pulse, s * 0.1, MENU_INK)
    return finish(img, size)


def draw_exit(size):
    img, d, s = menu_canvas(size)
    c = s / 2.0
    w = s * 0.1
    radius = s * 0.36
    draw_arc(d, c, c + s * 0.03, radius, 270 + 40, 270 - 40 + 360, MENU_INK, w)
    for a in (270 + 40, 270 - 40):
        x, y = polar(c, c + s * 0.03, radius - w / 2.0, a)
        d.ellipse([x - w / 2.0, y - w / 2.0, x + w / 2.0, y + w / 2.0], fill=MENU_INK)
    round_line(d, scaled(s, [(0.5, 0.1), (0.5, 0.48)]), w, MENU_INK)
    return finish(img, size)


MENU_ICONS = {
    "pause": draw_pause,
    "resume": draw_resume,
    "settings": draw_settings,
    "pair": draw_pair,
    "log": draw_log,
    "observability": draw_observability,
    "exit": draw_exit,
}


def write_preview(path, app_images, menu_images):
    zoom = 4
    pad = 12
    app_width = sum(img.width for img in app_images.values()) + pad * (len(app_images) + 1)
    zoomed_app = [app_images[16].resize((16 * zoom, 16 * zoom), Image.NEAREST),
                  app_images[32].resize((32 * zoom, 32 * zoom), Image.NEAREST)]
    zoom_width = sum(img.width for img in zoomed_app) + pad * 3
    menu_row = 72 + pad
    width = max(app_width + zoom_width, len(MENU_SIZES) * (32 + pad) + 64 + 72 + pad * 4)
    strip = 256 + pad * 2
    menu_height = len(MENU_ICONS) * menu_row + pad
    sheet = Image.new("RGBA", (width, strip * 2 + menu_height), "#FFFFFF")

    for row, background in enumerate(("#202020", "#F3F3F3")):
        top = row * strip
        sheet.paste(background, [0, top, width, top + strip])
        x = pad
        for size in APP_SIZES:
            img = app_images[size]
            sheet.alpha_composite(img, (x, top + (strip - img.height) // 2))
            x += img.width + pad
        for img in zoomed_app:
            sheet.alpha_composite(img, (x, top + (strip - img.height) // 2))
            x += img.width + pad

    top = strip * 2 + pad
    for name in MENU_ICONS:
        x = pad
        for size in MENU_SIZES:
            img = menu_images[(name, size)]
            sheet.alpha_composite(img, (x, top))
            x += 32 + pad
        x += pad
        for size, factor in ((16, 4), (24, 3)):
            big = menu_images[(name, size)].resize((size * factor, size * factor), Image.NEAREST)
            sheet.alpha_composite(big, (x, top))
            x += big.width + pad
        top += menu_row
    sheet.save(path)


def main():
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument("icons_dir", type=Path)
    parser.add_argument("--preview", type=Path)
    args = parser.parse_args()
    args.icons_dir.mkdir(parents=True, exist_ok=True)

    app_images = {size: draw_app_icon(size) for size in APP_SIZES}
    largest = app_images[APP_SIZES[-1]]
    others = [app_images[size] for size in APP_SIZES[:-1]]
    largest.save(args.icons_dir / "AppIcon.ico", format="ICO",
                 sizes=[(size, size) for size in APP_SIZES], append_images=others)

    menu_images = {}
    for name, draw in MENU_ICONS.items():
        for size in MENU_SIZES:
            img = draw(size)
            menu_images[(name, size)] = img
            img.save(args.icons_dir / f"{name}_{size}.png")

    if args.preview:
        write_preview(args.preview, app_images, menu_images)


if __name__ == "__main__":
    main()
