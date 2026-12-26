"""Gắn Load Config vào guest MinGW, mỗi ca hỏng chỉ thay một trường."""
from pathlib import Path
from struct import pack_into, unpack_from
import subprocess
import sys


def generate(src, symbols):
    buf = bytearray(src.read_bytes())
    opt = unpack_from("<I", buf, 60)[0] + 24
    assert unpack_from("<H", buf, opt)[0] == 0x20B
    base = unpack_from("<Q", buf, opt + 24)[0]
    size = unpack_from("<I", buf, opt + 56)[0]
    rva = {name: va - base for name, va in symbols.items()}
    sec = opt + unpack_from("<H", buf, opt - 4)[0]
    count = unpack_from("<H", buf, opt - 18)[0]
    header = next(i for i in range(sec, sec + count * 40, 40)
                  if buf[i:i+8].rstrip(b"\0") == b".vmark")
    start, length, raw = unpack_from("<III", buf, header + 12)
    cfg = rva["config"]
    off = raw + cfg - start
    assert raw <= off and off + 320 <= raw + length
    assert unpack_from("<Q", buf, off + 256)[0] == base + cfg + 264
    directory = opt + 112 + 10 * 8
    pack_into("<II", buf, directory, cfg, 264)
    pack_into("<I", buf, off, 264)
    meta = off + 264
    lo, mid, hi = rva["take"], rva["read_data"], rva["mark_end"]
    assert lo < rva["give"] < mid < rva["locked"] < hi
    pack_into("<12I", buf, meta, 24, 0x80038003, cfg + 288, 8, cfg + 296, 16,
              lo, rva["give"], lo, mid-lo, mid, hi-mid)
    cases = {
        "ok": (), "dir": (directory+4, 260), "short": (off, 256),
        "long": (off, 265), "va": (off+256, 0xfffffffffffffff8, "Q"),
        "size": (meta, 20), "version": (meta+4, 0),
        "points": (meta+8, size-4), "unaligned": (meta+12, 7),
        "ranges": (meta+16, 0xfffffff8), "partial": (meta+20, 12),
        "duplicate": (meta+28, lo), "reverse": (meta+24, mid-1),
        "outside": (meta+28, hi), "empty": (meta+36, 0),
        "overlap": (meta+40, mid-1), "overflow": (meta+44, 0xffffffff),
    }
    for name, edit in cases.items():
        copy = buf.copy()
        if edit:
            pack_into("<" + (edit[2] if len(edit) > 2 else "I"), copy, *edit[:2])
        src.with_name("mark-" + name + ".exe").write_bytes(copy)
        print(name)


if __name__ == "__main__":
    path = Path(sys.argv[1])
    lines = subprocess.check_output(["x86_64-w64-mingw32-nm", path], text=True)
    symbols = {}
    for line in lines.splitlines():
        parts = line.split()
        if len(parts) == 3:
            symbols[parts[2]] = int(parts[0], 16)
    generate(path, symbols)
