"""Regenerate Orbita.ico with Pillow. Ordinary builds use the included ICO."""
from math import cos, pi, sin
from pathlib import Path

from PIL import Image, ImageDraw, ImageOps


def icon(size):
    n = max(768, 8 * size)  # rasterise at high resolution before filtering
    small = max(0, (32 - size) / 16)
    mid = (n - 1) / 2
    ramp = Image.linear_gradient("L").resize((n, n))

    def gradient(top, bottom):
        return ImageOps.colorize(ramp, top, bottom)

    def box(radius):
        return [mid - radius * n, mid - radius * n, mid + radius * n, mid + radius * n]

    im = gradient("#263d60", "#0d152c")
    pad = 0.464 + 0.031 * small
    shape = Image.new("L", im.size)
    ImageDraw.Draw(shape).rounded_rectangle(box(pad), radius=n * 0.20, fill=255)
    ImageDraw.Draw(im).rounded_rectangle(box(pad), radius=n * 0.20, outline="#405573",
                                         width=round(n * 0.009))

    # The three ellipses echo the in-app emblem. Give small icons a little
    # extra space between the point and the crossing strokes.
    paths = Image.new("L", im.size)
    rx = n * (0.376 + 0.029 * small)
    ry = n * (0.170 + 0.017 * small)
    for rotation in (0, pi / 3, 2 * pi / 3):
        points = []
        for i in range(362):
            t = i * pi / 180
            u, v = rx * cos(t), ry * sin(t)
            points.append((mid + u * cos(rotation) - v * sin(rotation),
                           mid + u * sin(rotation) + v * cos(rotation)))
        d = ImageDraw.Draw(paths)
        half = n * (0.021 + 0.009 * small)
        d.line(points, 255, width=round(2 * half))
        for x, y in points:
            d.ellipse((x - half, y - half, x + half, y + half), fill=255)
    im.paste(gradient("#b4eaff", "#59dfcf"), mask=paths)
    ImageDraw.Draw(im).ellipse(box(0.082 + 0.005 * small), fill="#ffb365")
    im.putalpha(shape)
    return im.resize((size, size), Image.Resampling.LANCZOS)


if __name__ == "__main__":
    sizes = (16, 20, 24, 32, 40, 48, 64, 96, 128, 256)
    icon(sizes[-1]).save(Path(__file__).with_name("Orbita.ico"),
                         sizes=[(s, s) for s in sizes],
                         append_images=[icon(s) for s in sizes[:-1]])
