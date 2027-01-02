# SPDX-License-Identifier: Apache-2.0
"""Generate original Metropolitan branding at packaging time, without dependencies.

The artwork uses a navy rounded square, a mint shield and a white skyline.
A 3x supersampled raster is used for each size, rather than stretching a bitmap.
"""
from pathlib import Path
import struct
import zlib

SIZES = (16, 24, 32, 48, 64, 128, 256)
NAVY = (16, 35, 53)
TEAL = (75, 211, 187)
WHITE = (245, 250, 252)
SHIELD = ((128, 30), (206, 60), (206, 125), (196, 159),
          (171, 190), (128, 220), (85, 190), (60, 159), (50, 125), (50, 60))
INNER = ((128, 43), (194, 69), (194, 123), (185, 153),
         (162, 181), (128, 205), (94, 181), (71, 153), (62, 123), (62, 69))


def inside_polygon(x, y, vertices):
    inside = False
    for (ax, ay), (bx, by) in zip(vertices, vertices[1:] + vertices[:1]):
        if (ay > y) != (by > y) and x < ax + (bx - ax) * (y - ay) / (by - ay):
            inside = not inside
    return inside


def color(x, y):
    # Rounded 232px tile with 44px corner radius and transparent surroundings.
    if not (12 <= x <= 244 and 12 <= y <= 244):
        return (0, 0, 0, 0)
    cx, cy = max(56, min(200, x)), max(56, min(200, y))
    if (x - cx) ** 2 + (y - cy) ** 2 > 44 ** 2:
        return (0, 0, 0, 0)
    if inside_polygon(x, y, INNER):
        # Three bold buildings with distinct roof heights, readable at 16px.
        if (83 <= x < 108 and 111 <= y < 151
                or 115 <= x < 141 and 76 <= y < 151
                or 148 <= x < 173 and 100 <= y < 151
                or 80 <= x < 176 and 151 <= y < 161):
            return (*WHITE, 255)
        return (*NAVY, 255)
    if inside_polygon(x, y, SHIELD):
        return (*TEAL, 255)
    return (*NAVY, 255)


def logo(size):
    result = []
    scale = 256 / (size * 3)
    for y in range(size):
        row = []
        for x in range(size):
            samples = [color((3*x+i+.5)*scale, (3*y+j+.5)*scale)
                       for j in range(3) for i in range(3)]
            alpha = sum(p[3] for p in samples)
            rgb = tuple(round(sum(p[c]*p[3] for p in samples)/alpha)
                        if alpha else 0 for c in range(3))
            row.append((*rgb, round(alpha/9)))
        result.append(row)
    return result


def png(rows):
    def chunk(name, data):
        return (struct.pack(">I", len(data)) + name + data
                + struct.pack(">I", zlib.crc32(name+data) & 0xffffffff))
    scan = b"".join(b"\0" + bytes(c for p in row for c in p) for row in rows)
    return (b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", struct.pack(
        ">IIBBBBB", len(rows[0]), len(rows), 8, 6, 0, 0, 0))
        + chunk(b"IDAT", zlib.compress(scan, 9)) + chunk(b"IEND", b""))


def ico(images):
    # Classic 32-bit DIB + 1-bit transparency masks for NSIS and Windows Explorer.
    entries, bodies = [], []
    offset = 6 + 16 * len(images)
    for size, rows in images:
        pixels = b"".join(bytes((b, g, r, a)) for row in reversed(rows)
                          for r, g, b, a in row)
        stride = ((size + 31)//32)*4
        masks = bytearray(stride * size)
        for y, row in enumerate(reversed(rows)):
            for x, p in enumerate(row):
                if p[3] == 0:
                    masks[y*stride+x//8] |= 0x80 >> (x % 8)
        body = struct.pack("<IiiHHIIiiII", 40, size, size*2, 1, 32,
                           0, len(pixels), 0, 0, 0, 0) + pixels + masks
        entries.append(struct.pack("<BBBBHHII", size % 256, size % 256, 0, 0,
                                   1, 32, len(body), offset))
        bodies.append(body)
        offset += len(body)
    return struct.pack("<HHH", 0, 1, len(images)) + b"".join(entries+bodies)


def bitmap(width, height, emblem, x0, y0):
    # 24-bit BMP wizard graphics; classic NSIS dimensions, no fonts or system dependencies.
    size = len(emblem)
    stride = (width*3 + 3) & ~3
    data = bytearray()
    for y in reversed(range(height)):
        for x in range(width):
            bg = tuple(round(a + (b-a)*y/max(1, height-1))
                       for a, b in zip(NAVY, (25, 58, 72)))
            if height > 100 and (height-33 <= y < height-29):
                bg = TEAL
            if x0 <= x < x0+size and y0 <= y < y0+size:
                r, g, b, a = emblem[y-y0][x-x0]
                bg = tuple(round((v*a+w*(255-a))/255)
                           for v, w in zip((r, g, b), bg))
            data.extend(reversed(bg))
        data.extend(b"\0"*(stride-width*3))
    return (struct.pack("<2sIHHI", b"BM", 54+len(data), 0, 0, 54)
            + struct.pack("<IiiHHIIiiII", 40, width, height, 1, 24, 0,
                          len(data), 0, 0, 0, 0) + data)


def build_branding(folder: Path):
    folder.mkdir(parents=True, exist_ok=True)
    images = [(size, logo(size)) for size in SIZES]
    (folder / "MetropolitanSecurity.ico").write_bytes(ico(images))
    (folder / "MetropolitanSecurity.png").write_bytes(png(images[-1][1]))
    (folder / "header.bmp").write_bytes(bitmap(150, 57, logo(53), 48, 2))
    (folder / "wizard.bmp").write_bytes(bitmap(164, 314, logo(132), 16, 70))


if __name__ == "__main__":
    import argparse
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("out", type=Path)
    build_branding(parser.parse_args().out)
