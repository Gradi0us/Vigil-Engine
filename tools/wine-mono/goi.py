#!/usr/bin/env python3
"""Gói thư mục Wine Mono đã dựng thành .zip cho app Android (android/app/src/main/assets/wine-mono.zip).

Cách dùng: python3 -I goi.py <thư mục image> <tệp zip>
Mục đầu tiên của zip là VERSION, gồm phiên bản và mã băm của mọi tệp: app chỉ đọc mục này để biết đã giải nén bản đó chưa.
Mục cuối là LINKS, mỗi dòng "tên<TAB>đích" (đều tính từ gốc): lib/mono/4.5 phần lớn là liên kết vào lib/mono/gac, và java.util.zip không đọc được
liên kết trong zip nên app tự tạo lại.
Cùng nội dung thì ra cùng một tệp zip.
"""
import hashlib
import os
import sys
import zipfile
from pathlib import Path

BAN = "11.3.0"
CAN = ("bin/libmono-2.0-x86_64.dll", "bin/libmono-2.0-x86.dll", "lib/mono/4.5/mscorlib.dll",
       "etc/mono/4.5/machine.config", "LICENSES/COPYING", "LICENSES/mono-LICENSE")


def main(goc, ra):
    goc, ra = Path(goc), Path(ra)
    thieu = [n for n in CAN if not (goc / n).is_file()]
    if thieu:
        sys.exit("Thiếu tệp trong " + str(goc) + ": " + ", ".join(thieu))
    goc = goc.resolve()
    moi = sorted((p.relative_to(goc).as_posix(), p) for p in goc.rglob("*") if p.is_file())
    tep = [(n, p) for n, p in moi if not p.is_symlink() and n not in ("VERSION", "LINKS")]
    noi = "".join(f"{n}\t{p.resolve().relative_to(goc).as_posix()}\n" for n, p in moi if p.is_symlink()).encode()  # đích ngoài gốc thì lỗi luôn
    bam = hashlib.sha256(noi)
    for n, p in tep:
        bam.update(n.encode() + b"\0" + hashlib.sha256(p.read_bytes()).digest())
    tam = ra.with_name(ra.name + ".tmp")
    with zipfile.ZipFile(tam, "w", zipfile.ZIP_DEFLATED, compresslevel=9) as z:
        def them(ten, du_lieu):
            muc = zipfile.ZipInfo(ten, (1980, 1, 1, 0, 0, 0))
            muc.compress_type = zipfile.ZIP_DEFLATED
            muc.external_attr = 0o100644 << 16
            z.writestr(muc, du_lieu)
        them("VERSION", f"{BAN}-{bam.hexdigest()[:16]}\n".encode())
        for n, p in tep:
            them(n, p.read_bytes())
        them("LINKS", noi)
    os.replace(tam, ra)
    print(f"{ra}: {len(tep)} tệp, {noi.count(10)} liên kết, {ra.stat().st_size / 1e6:.1f} MB, {BAN}-{bam.hexdigest()[:16]}")


if __name__ == "__main__":
    if len(sys.argv) != 3:
        sys.exit(__doc__)
    main(*sys.argv[1:])
