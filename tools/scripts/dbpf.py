"""Read and write SimCity 4 DBPF files. dbpf.py <file.dat> <out dir> <type hex> [group hex]  extracts resources."""
import struct, sys, pathlib

def unpack(d):
    """RefPack (QFS)"""
    if len(d) < 9 or d[4:6] != b"\x10\xfb": return d
    size = int.from_bytes(d[6:9], "big"); p = 9; out = bytearray()
    while p < len(d):
        c = d[p]
        if c < 0x80:
            n, length, offset, step = c & 3, ((c >> 2) & 7) + 3, ((c & 0x60) << 3) + d[p + 1] + 1, 2
        elif c < 0xC0:
            n, length, offset, step = d[p + 1] >> 6, (c & 0x3F) + 4, ((d[p + 1] & 0x3F) << 8) + d[p + 2] + 1, 3
        elif c < 0xE0:
            n, length, offset, step = c & 3, ((c & 0x0C) << 6) + d[p + 3] + 5, ((c & 0x10) << 12) + (d[p + 1] << 8) + d[p + 2] + 1, 4
        elif c < 0xFC:
            n, length, offset, step = ((c & 0x1F) << 2) + 4, 0, 0, 1
        else:
            n, length, offset, step = c & 3, 0, 0, 1
        p += step; out += d[p:p + n]; p += n
        for _ in range(length): out.append(out[-offset])
        if c >= 0xFC: break
    if len(out) != size: raise ValueError("bad RefPack data")
    return bytes(out)

def read(path, want):
    """yield (type, group, instance, data) of the entries that want(t, g, i) accepts"""
    with open(path, "rb") as f:
        h = f.read(96); count, at = struct.unpack_from("<II", h, 36)
        f.seek(at); index = f.read(count * 20)
        for n in range(count):
            t, g, i, o, s = struct.unpack_from("<5I", index, n * 20)
            if want(t, g, i): f.seek(o); yield t, g, i, unpack(f.read(s))

def write(path, entries):
    """entries: [(type, group, instance, data)], stored uncompressed"""
    body, index, at = b"", b"", 96
    for t, g, i, data in entries: index += struct.pack("<5I", t, g, i, at, len(data)); body += data; at += len(data)
    head = b"DBPF" + struct.pack("<II", 1, 0) + bytes(12) + struct.pack("<IIIIII", 0, 0, 7, len(entries), at, len(index))
    pathlib.Path(path).write_bytes(head.ljust(96, b"\0") + body + index)

if __name__ == "__main__":
    out = pathlib.Path(sys.argv[2]); out.mkdir(parents=True, exist_ok=True)
    T = int(sys.argv[3], 16); G = int(sys.argv[4], 16) if len(sys.argv) > 4 else None; n = 0
    for t, g, i, d in read(sys.argv[1], lambda t, g, i: t == T and (G is None or g == G)): (out / f"{g:08x}_{i:08x}.bin").write_bytes(d); n += 1
    print(n, "resources")
