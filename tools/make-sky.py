#!/usr/bin/env python3
"""HD Sky's textures: NightSky.txd, from NASA's Deep Star Maps 2020.

    tools/make-sky.py milkyway_2020_4k.exr NightSky.txd

milkyway_2020_4k.exr is the Milky Way layer of NASA's Deep Star Maps 2020
(https://svs.gsfc.nasa.gov/4851; NASA/Goddard Space Flight Center Scientific
Visualization Studio, from the Gaia DR2, Hipparcos-2 and Tycho-2 catalogues):
the light of the stars too faint to see one by one, without the ones NightSky
draws itself. It's in J2000 right ascension and declination, 0h in the middle,
right ascension increasing to the left.

The texture dictionary holds:
- "milkyway": that map, the sky's background taken out and the rest brought
  up (as the eye sees a faint glow), 4096x2048 DXT1 with mipmaps.
- "star": HD Sky's star, a sharp point in a faint halo, 64x64.

Needs numpy, Pillow (11.2 or later: it writes DXT1) and OpenEXR.
"""
import io
import struct
import sys

import numpy as np
import OpenEXR
from PIL import Image, ImageFilter

VERSION = 0x1803FFFF  # RenderWare 3.6, as the game's own dictionaries


def chunk(kind, body):
    return struct.pack("<III", kind, len(body), VERSION) + body


def native(name, filter_flags, raster_format, d3d_format, size, depth, levels, flags):
    """A D3D9 texture native (platform 9), its levels as (bytes) in `levels`."""
    w, h = size
    head = struct.pack("<II", 9, filter_flags)
    head += name.encode().ljust(32, b"\0") + b"".ljust(32, b"\0")
    head += struct.pack("<II", raster_format, d3d_format)
    head += struct.pack("<HHBBBB", w, h, depth, len(levels), 4, flags)
    for data in levels:
        head += struct.pack("<I", len(data)) + data
    return chunk(0x15, chunk(0x01, head) + chunk(0x03, b""))


def dxt1(image):
    """An RGB image's DXT1 blocks (Pillow's encoder, out of a DDS)."""
    out = io.BytesIO()
    image.save(out, format="DDS", pixel_format="DXT1")
    data = out.getvalue()
    assert data[84:88] == b"DXT1"
    return data[128:]


def milky_way(exr_path):
    part = OpenEXR.File(exr_path).parts[0]
    rgb = part.channels["RGB"].pixels.astype(np.float32)
    lum = rgb.mean(axis=2)
    floor = np.percentile(lum, 60)  # the sky between: not the Milky Way's glow
    white = np.percentile(lum, 99.95)
    t = np.clip((lum - floor) / (white - floor), 0, 1) ** 0.7
    scale = np.where(lum > 1e-6, t / np.maximum(lum, 1e-6), 0)
    out = np.clip(rgb * scale[..., None], 0, 1)
    # (smoothed a little: the faint stars' grain would show as noise, magnified)
    return Image.fromarray((out * 255 + 0.5).astype(np.uint8)).filter(ImageFilter.GaussianBlur(1.2))


def star():
    """A sharp point in a faint halo, white (NightSky colours it)."""
    n = 64
    y, x = np.mgrid[0:n, 0:n] + 0.5
    r = np.hypot(x - n / 2, y - n / 2)
    v = np.exp(-(r * r) / (2 * 2.5 * 2.5)) + 0.06 * np.exp(-r / 6.0)
    v *= np.clip((n / 2 - r) / 4, 0, 1)  # (nothing at the edges)
    v = np.clip(v / v.max(), 0, 1)
    a = (v * 255 + 0.5).astype(np.uint8)
    bgra = np.dstack([a, a, a, a])  # D3DFMT_A8R8G8B8: B, G, R, A in memory
    return bgra.tobytes()


def main():
    exr, out = sys.argv[1], sys.argv[2]
    mw = milky_way(exr)
    levels = []
    level = mw
    while level.width >= 32:
        levels.append(dxt1(level))
        level = level.resize((level.width // 2, level.height // 2), Image.BOX)
    textures = [
        # linear mip-linear filtering, U wrapping, V clamped; DXT1, 565, mipmapped
        native("milkyway", 0x3106, 0x8200, 0x31545844, mw.size, 16, levels, 0x08),
        # linear, clamped; A8R8G8B8 with alpha
        native("star", 0x3302, 0x0500, 21, (64, 64), 32, [star()], 0x01),
    ]
    body = chunk(0x01, struct.pack("<HH", len(textures), 2)) + b"".join(textures) + chunk(0x03, b"")
    with open(out, "wb") as f:
        f.write(chunk(0x16, body))
    print(f"{out}: milkyway {mw.width}x{mw.height}, {len(levels)} levels; star 64x64")


if __name__ == "__main__":
    main()
