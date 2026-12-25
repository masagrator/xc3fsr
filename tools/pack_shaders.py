#!/usr/bin/env python3
# Reference 62.1
import os, struct, sys, zlib

MAGIC, VERSION, ALIGN = 0x4B505358, 2, 0x100   # Reference 62.2

def fnv1a(s):
    h = 0x811C9DC5
    for b in s.encode():
        h = ((h ^ b) * 0x01000193) & 0xFFFFFFFF
    return h

def main():
    src, out = sys.argv[1], sys.argv[2]
    files = []
    for sub in ("", "fg/"):
        d = os.path.join(src, sub)
        if not os.path.isdir(d): continue
        for f in sorted(os.listdir(d)):
            if f.endswith(".code.bin") or f.endswith(".control.bin"):
                files.append((sub + f, open(os.path.join(d, f), "rb").read()))
    if not files: sys.exit("no shaders in " + src)
    entries, seen = [], {}
    for key, blob in files:
        h = fnv1a(key)
        if h in seen: sys.exit(f"hash collision: {key} / {seen[h]}")
        seen[h] = key
        entries.append((h, key, blob))
    entries.sort()
    base = (16 + 16 * len(entries) + ALIGN - 1) & ~(ALIGN - 1)
    index, data = bytearray(), bytearray()
    for h, key, blob in entries:
        index += struct.pack("<4I", h, base + len(data), len(blob), zlib.crc32(blob))
        data += blob + b"\0" * ((-len(blob)) % ALIGN)
    out_b = bytearray(struct.pack("<4I", MAGIC, VERSION, len(entries), 0)) + index
    out_b += b"\0" * (base - len(out_b)) + data
    open(out, "wb").write(out_b)
    print(f"{out}: {len(entries)} shaders, {len(out_b)} bytes")

if __name__ == "__main__":
    main()
