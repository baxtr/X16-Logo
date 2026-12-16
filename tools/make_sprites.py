#!/usr/bin/env python3
"""make_sprites.py — the turtle sprites in their headings, for the X16.

Uses the emblem's geometry (tools/make_logo.py): a top-down turtle in the
X16 rainbow bands, which run head to tail along the body, so they turn
with it. Each 16x16 image is sampled 4x4 per pixel at the rotated
position; a pixel is filled when at least 40% of its samples hit the body.

The second shape is the classic Logo triangle (SETSH "triangle, Step
8c): an outline in white with a dark grey edge on both sides, so it
shows on dark and light backgrounds alike; 18 headings (every 20
degrees) to save VRAM and banked RAM (docs/NEXT.md, 8c).

Outputs (in assets/sprites/):
  TURTLES.BIN       36 turtle images then 18 triangle images, 128 bytes
                    each: 4 bpp VERA sprite data, left pixel in the high
                    nibble, index 0 = transparent; turtle image k faces
                    heading 10*k degrees (clockwise from up), triangle
                    image k heading 20*k
  turtles-sheet.png all images, enlarged, for checking by eye

Usage: python3 tools/make_sprites.py      (requires Pillow)
"""
import math
import os
import sys

from PIL import Image

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import make_logo as logo  # noqa: E402

N = 16          # sprite size
HEADINGS = 36   # one every 10 degrees
SUB = 4         # samples per pixel per axis
TRI_HEADINGS = 18   # the triangle: one every 20 degrees
# the triangle in pixels from the sprite centre, heading 0 (up; y down)
TRI = [(0.0, -7.0), (3.5, 5.0), (-3.5, 5.0)]
WHITE, GREY = 1, 11   # default VERA palette: white, dark grey


def body_radius():
    """Largest distance from the centre to any part of the turtle."""
    r, steps = 0.0, 200
    for j in range(steps):
        for i in range(steps):
            x, y = (i + 0.5) / steps, (j + 0.5) / steps
            if logo.region(x, y) is not None:
                r = max(r, math.hypot(x - 0.5, y - 0.5))
    return r


def render(heading, scale, top, height):
    a = math.radians(heading)
    ca, sa = math.cos(a), math.sin(a)
    pix = [[0] * N for _ in range(N)]
    for py in range(N):
        for px in range(N):
            hits = {}
            for sj in range(SUB):
                for si in range(SUB):
                    # sample point relative to the sprite centre, in body units
                    u = ((px + (si + 0.5) / SUB) / N - 0.5) / scale
                    v = ((py + (sj + 0.5) / SUB) / N - 0.5) / scale
                    # rotate back into the turtle's own frame (y down,
                    # heading clockwise on screen)
                    bx = u * ca + v * sa + 0.5
                    by = -u * sa + v * ca + 0.5
                    if logo.region(bx, by) is None:
                        continue
                    band = min(len(logo.BANDS) - 1,
                               max(0, int((by - top) * len(logo.BANDS) / height)))
                    c = logo.BANDS[band]
                    hits[c] = hits.get(c, 0) + 1
            if sum(hits.values()) >= 0.4 * SUB * SUB:
                pix[py][px] = max(hits, key=hits.get)
    return pix


def seg_dist(px, py, a, b):
    """Distance from point (px, py) to segment a-b."""
    ax, ay = a
    bx, by = b
    dx, dy = bx - ax, by - ay
    t = max(0.0, min(1.0, ((px - ax) * dx + (py - ay) * dy) / (dx * dx + dy * dy)))
    return math.hypot(px - ax - t * dx, py - ay - t * dy)


def render_triangle(heading):
    """The outline triangle turned to heading: white within 0.6 px of an
    edge, dark grey from there to 1.5 px (inside and outside)."""
    a = math.radians(heading)
    ca, sa = math.cos(a), math.sin(a)
    # clockwise on screen (y down): rotate each corner by +heading
    pts = [(x * ca - y * sa, x * sa + y * ca) for x, y in TRI]
    edges = [(pts[i], pts[(i + 1) % 3]) for i in range(3)]
    pix = [[0] * N for _ in range(N)]
    for py in range(N):
        for px in range(N):
            hits = {}
            for sj in range(SUB):
                for si in range(SUB):
                    u = px + (si + 0.5) / SUB - N / 2
                    v = py + (sj + 0.5) / SUB - N / 2
                    d = min(seg_dist(u, v, p, q) for p, q in edges)
                    c = WHITE if d < 0.6 else GREY if d < 1.5 else None
                    if c is not None:
                        hits[c] = hits.get(c, 0) + 1
            if sum(hits.values()) >= 0.4 * SUB * SUB:
                # white wins a tie: the line itself matters most
                pix[py][px] = WHITE if hits.get(WHITE, 0) >= hits.get(GREY, 0) else GREY
    return pix


def main():
    root = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
    outdir = os.path.join(root, "assets", "sprites")
    os.makedirs(outdir, exist_ok=True)

    scale = 0.5 / body_radius()   # fits every heading inside the 16x16 box
    ys = [j / 400 for j in range(400) if any(logo.region(i / 400, j / 400) for i in range(400))]
    top, height = ys[0], ys[-1] - ys[0]

    images = [render(10 * k, scale, top, height) for k in range(HEADINGS)]
    images += [render_triangle(20 * k) for k in range(TRI_HEADINGS)]

    with open(os.path.join(outdir, "TURTLES.BIN"), "wb") as f:
        for pix in images:
            for row in pix:
                for x in range(0, N, 2):
                    f.write(bytes([(row[x] << 4) | row[x + 1]]))

    cols, z = 9, 6
    rows = (len(images) + cols - 1) // cols
    sheet = Image.new("RGB", (cols * (N + 2) * z, rows * (N + 2) * z), (40, 40, 40))
    for k, pix in enumerate(images):
        ox, oy = (k % cols) * (N + 2) * z + z, (k // cols) * (N + 2) * z + z
        for y in range(N):
            for x in range(N):
                c = logo.PAL16[pix[y][x]] if pix[y][x] else (0, 0, 0)
                for dy in range(z):
                    for dx in range(z):
                        sheet.putpixel((ox + x * z + dx, oy + y * z + dy), c)
    sheet.save(os.path.join(outdir, "turtles-sheet.png"))
    print(f"wrote assets/sprites/TURTLES.BIN ({len(images) * N * N // 2} bytes), turtles-sheet.png")


if __name__ == "__main__":
    main()
