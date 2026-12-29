#!/usr/bin/env python3
"""plugin.ico を作る。使い方: python3 plugin/resource/gen_icon.py(標準ライブラリだけ)"""
import struct
import zlib
from pathlib import Path

# 上下 2 段の溝と、左右に分かれたつまみ(左の音と右の音)。どの大きさも 16 の倍数にして、整数倍で拡大する
ART = """
................
.##############.
.#------------#.
.#------------#.
.#-oo---------#.
.#-oo---------#.
.#-oo=========#.
.#-oo---------#.
.#---------oo-#.
.#=========oo-#.
.#---------oo-#.
.#---------oo-#.
.#------------#.
.#------------#.
.##############.
................
""".split()
COLORS = {
    ".": (0, 0, 0, 0),
    "#": (0x5A, 0x55, 0x4D, 0xFF),
    "-": (0xD8, 0xD0, 0xC0, 0xFF),
    "=": (0x5A, 0x55, 0x4D, 0xFF),
    "o": (0x3A, 0x41, 0x56, 0xFF),
}
SIZES = (16, 32, 48, 64, 256)


def pixels(size):
    k = size // 16
    return [[COLORS[ART[y // k][x // k]] for x in range(size)] for y in range(size)]


def bmp(size):
    rows = pixels(size)
    # 高さは色と 1 bit マスクの合計。行は下から上へ並ぶ
    header = struct.pack("<IiiHHIIiiII", 40, size, size * 2, 1, 32, 0, 0, 0, 0, 0, 0)
    color = b"".join(bytes((b, g, r, a)) for row in reversed(rows) for r, g, b, a in row)
    stride = (size + 31) // 32 * 4
    mask = b"".join(
        int("".join("0" if p[3] else "1" for p in row).ljust(stride * 8, "0"), 2).to_bytes(stride, "big")
        for row in reversed(rows))
    return header + color + mask


def png(size):
    def chunk(kind, data):
        return struct.pack(">I", len(data)) + kind + data + struct.pack(">I", zlib.crc32(kind + data))

    raw = b"".join(b"\0" + b"".join(map(bytes, row)) for row in pixels(size))
    return (b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", struct.pack(">IIBBBBB", size, size, 8, 6, 0, 0, 0))
            + chunk(b"IDAT", zlib.compress(raw, 9)) + chunk(b"IEND", b""))


def ico():
    images = [png(s) if s == 256 else bmp(s) for s in SIZES]
    offset = 6 + 16 * len(SIZES)
    out = struct.pack("<HHH", 0, 1, len(SIZES))
    for size, image in zip(SIZES, images):
        out += struct.pack("<BBBBHHII", size % 256, size % 256, 0, 0, 1, 32, len(image), offset)
        offset += len(image)
    return out + b"".join(images)


if __name__ == "__main__":
    Path(__file__).with_name("plugin.ico").write_bytes(ico())
