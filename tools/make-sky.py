#!/usr/bin/env python3
"""HD Sky's textures: NightSky.txd, from NASA's Deep Star Maps 2020 and
CGI Moon Kit.

    tools/make-sky.py milkyway_2020_4k.exr lroc_color_poles_2k.tif NightSky.txd

milkyway_2020_4k.exr is the Milky Way layer of NASA's Deep Star Maps 2020
(https://svs.gsfc.nasa.gov/4851; NASA/Goddard Space Flight Center Scientific
Visualization Studio, from the Gaia DR2, Hipparcos-2 and Tycho-2 catalogues):
the light of the stars too faint to see one by one, without the ones NightSky
draws itself. It's in J2000 right ascension and declination, 0h in the middle,
right ascension increasing to the left.

The texture dictionary holds:
- "milkyway": that map, the sky's background taken out and the rest brought
  up (as the eye sees a faint glow), 4096x2048 DXT1 with mipmaps.
- "star": HD Sky's star: a sharp point, a little glow and a faint halo,
  128x128 with mipmaps.
- "moon": the moon's near side as seen from the earth, north up, 512x512
  DXT1 with mipmaps, from lroc_color_poles_2k.tif of NASA's CGI Moon Kit
  (https://svs.gsfc.nasa.gov/4720; NASA's Scientific Visualization Studio,
  from the Lunar Reconnaissance Orbiter Camera): its colour map, in
  selenographic longitude and latitude, laid on the disc as the moon shows
  it (longitude 0 in the middle, east, Mare Crisium's side, to the right).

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


def star_levels():
    """A sharp point, a little glow and a faint halo, white (NightSky colours
    it), 128x128 and its mipmaps (each the one above halved), as A8R8G8B8."""
    n = 128
    y, x = np.mgrid[0:n, 0:n] + 0.5
    r = np.hypot(x - n / 2, y - n / 2)
    v = np.exp(-(r * r) / (2 * 1.7 * 1.7)) + 0.22 * np.exp(-(r * r) / (2 * 5.0 * 5.0)) + 0.045 / (1 + (r / 7.0) ** 2)
    v *= np.clip((n / 2 - r) / 10, 0, 1)  # (nothing at the edges)
    v = np.clip(v / v.max(), 0, 1)
    img = Image.fromarray((v * 255 + 0.5).astype(np.uint8))
    levels = []
    while True:
        a = np.asarray(img)
        levels.append(np.dstack([a, a, a, a]).tobytes())  # D3DFMT_A8R8G8B8: B, G, R, A in memory
        if img.width == 1:
            return levels
        img = img.resize((img.width // 2, img.height // 2), Image.BOX)


def moon(tif_path):
    """The near side, orthographic, north up, east (Mare Crisium) right."""
    src = np.asarray(Image.open(tif_path).convert("RGB")).astype(np.float32)
    h, w, _ = src.shape
    n = 512
    y, x = np.mgrid[0:n, 0:n] + 0.5
    u = (x - n / 2) / (n / 2)   # right
    v = (n / 2 - y) / (n / 2)   # up
    inside = u * u + v * v <= 1
    z = np.sqrt(np.clip(1 - u * u - v * v, 0, 1))  # toward the earth
    lon = np.degrees(np.arctan2(u, z))            # east positive, to the right
    lat = np.degrees(np.arcsin(np.clip(v, -1, 1)))
    # The map: longitude -180..180 from its left edge, latitude 90 at the top.
    sx = ((lon + 180) / 360 * w).astype(int) % w
    sy = np.clip(((90 - lat) / 180 * h).astype(int), 0, h - 1)
    out = src[sy, sx] * inside[..., None]
    out = np.clip(out / np.percentile(out[inside], 99.5), 0, 1)
    return Image.fromarray((out * 255 + 0.5).astype(np.uint8))


def main():
    exr, moon_map, out = sys.argv[1], sys.argv[2], sys.argv[3]
    mw = milky_way(exr)
    levels = []
    level = mw
    while level.width >= 32:
        levels.append(dxt1(level))
        level = level.resize((level.width // 2, level.height // 2), Image.BOX)
    moon_disc = moon(moon_map)
    moon_levels = []
    level = moon_disc
    while level.width >= 16:
        moon_levels.append(dxt1(level))
        level = level.resize((level.width // 2, level.height // 2), Image.BOX)
    textures = [
        # linear mip-linear filtering, U wrapping, V clamped; DXT1, 565, mipmapped
        native("milkyway", 0x3106, 0x8200, 0x31545844, mw.size, 16, levels, 0x08),
        # linear mip-linear, clamped; A8R8G8B8 with alpha, mipmapped
        native("star", 0x3306, 0x8500, 21, (128, 128), 32, star_levels(), 0x01),
        # linear mip-linear, clamped; DXT1, 565, mipmapped
        native("moon", 0x3306, 0x8200, 0x31545844, moon_disc.size, 16, moon_levels, 0x08),
    ]
    body = chunk(0x01, struct.pack("<HH", len(textures), 2)) + b"".join(textures) + chunk(0x03, b"")
    with open(out, "wb") as f:
        f.write(chunk(0x16, body))
    print(f"{out}: milkyway {mw.width}x{mw.height}, {len(levels)} levels; star 128x128; moon {moon_disc.width}x{moon_disc.height}")


if __name__ == "__main__":
    main()
