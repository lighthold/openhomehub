#!/usr/bin/env python3
"""Save what the device's swipe screens draw, straight from its canvas over USB.

For each screen the script sends FACE <n>, waits for a redraw, sends SHOT and turns the reply ("SHOT <w> <h>", w*h
RGB565 pixels, "SHOT END") into a PNG. Needs pyserial.

    screen_grab.py /dev/cu.usbmodemXXXX OUTDIR
"""
import os
import struct
import sys
import time
import zlib

import serial  # pyserial

SCREENS = {1: "analog", 2: "timer", 3: "talk", 4: "digital", 5: "alert"}   # FaceId in firmware/openhomehub/faces.h


def read_until(link, marker, timeout=10):
    data, end = b"", time.time() + timeout
    while marker not in data:
        if time.time() > end:
            raise TimeoutError(f"no {marker!r} from the device")
        data += link.read(4096)
    return data


def png(width, height, rgb565):
    """PNG bytes for little-endian RGB565 pixels, scaled to 8 bits per channel."""
    rows = bytearray()
    for y in range(height):
        rows.append(0)                                   # filter: none
        line = rgb565[y * width * 2:(y + 1) * width * 2]
        for (v,) in struct.iter_unpack("<H", line):
            r, g, b = v >> 11, (v >> 5) & 63, v & 31
            rows += bytes(((r * 255 + 15) // 31, (g * 255 + 31) // 63, (b * 255 + 15) // 31))

    def chunk(kind, data):
        return struct.pack(">I", len(data)) + kind + data + struct.pack(">I", zlib.crc32(kind + data))

    header = struct.pack(">IIBBBBB", width, height, 8, 2, 0, 0, 0)
    return b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", header) + chunk(b"IDAT", zlib.compress(bytes(rows), 9)) + chunk(b"IEND", b"")


def grab(link):
    link.reset_input_buffer()
    link.write(b"SHOT\n")
    data = read_until(link, b"\n", 5)
    data = data[data.index(b"SHOT "):]
    header, rest = data.split(b"\n", 1)
    width, height = (int(v) for v in header.split()[1:3])
    need = width * height * 2
    end = time.time() + 30
    while len(rest) < need:
        if time.time() > end:
            raise TimeoutError("the picture did not arrive in full")
        rest += link.read(need - len(rest))
    return png(width, height, rest[:need])


def main():
    if len(sys.argv) != 3:
        sys.exit(__doc__)
    port, outdir = sys.argv[1], sys.argv[2]
    os.makedirs(outdir, exist_ok=True)
    link = serial.Serial(port, 115200, timeout=0.2)
    try:
        for number, name in SCREENS.items():
            link.write(f"FACE {number}\n".encode())
            time.sleep(1.2)
            path = os.path.join(outdir, f"{name}.png")
            with open(path, "wb") as f:
                f.write(grab(link))
            print("saved", path)
    finally:
        link.write(b"FACE 0\n")


if __name__ == "__main__":
    main()
