#!/usr/bin/env python3
"""Repack an esp-sr srmodels.bin with only the named models (used by build.sh for the 8 MB minis).

The format is esp-sr's model/pack_model.py: uint32 model count; per model a 32-byte name and a uint32 file count; per
file a 32-byte name, uint32 offset (from the start of the image) and uint32 length; then the file data back to back.
esp_srmodel_init("model") reads the same layout from the partition.

    trim_srmodels.py <in srmodels.bin> <out srmodels.bin> <model name>...   e.g. wn9_hiesp
"""
import struct
import sys


def read(path):
    data = open(path, "rb").read()
    (count,) = struct.unpack_from("<I", data, 0)
    off, models = 4, []
    for _ in range(count):
        name = data[off:off + 32].split(b"\0")[0].decode(); off += 32
        (nfiles,) = struct.unpack_from("<I", data, off); off += 4
        files = []
        for _ in range(nfiles):
            fname = data[off:off + 32].split(b"\0")[0].decode(); off += 32
            start, length = struct.unpack_from("<II", data, off); off += 8
            files.append((fname, data[start:start + length]))
        models.append((name, files))
    return models


def name32(s):
    b = s.encode()
    if len(b) > 32:
        raise SystemExit(f"name too long: {s}")
    return b + b"\0" * (32 - len(b))


def write(path, models):
    nfiles = sum(len(f) for _, f in models)
    header_len = 4 + len(models) * 36 + nfiles * 40
    head, body = struct.pack("<I", len(models)), b""
    for name, files in models:
        head += name32(name) + struct.pack("<I", len(files))
        for fname, blob in files:
            head += name32(fname) + struct.pack("<II", header_len + len(body), len(blob))
            body += blob
    assert len(head) == header_len
    open(path, "wb").write(head + body)
    return header_len + len(body)


def main():
    if len(sys.argv) < 4:
        raise SystemExit(__doc__)
    src, dst, keep = sys.argv[1], sys.argv[2], sys.argv[3:]
    models = read(src)
    have = [m for m, _ in models]
    missing = [k for k in keep if k not in have]
    if missing:
        raise SystemExit(f"not in {src}: {', '.join(missing)} (it has {', '.join(have)})")
    size = write(dst, [m for m in models if m[0] in keep])
    print(f"srmodels: kept {', '.join(keep)} of {', '.join(have)}: {size} bytes")


if __name__ == "__main__":
    main()
