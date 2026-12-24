#!/usr/bin/env python3
"""Đọc các chương trong docs/ke-hoach, dựng mục lục mọi việc và soát lỗi.

Soát: mã trùng, thiếu trường, mốc lạ, "Cần trước" trỏ tới việc không có, việc phải làm trước lại nằm ở mốc sau, vòng lặp phụ thuộc.
  python3 tools/mucluc.py          soát và in tổng kết
  python3 tools/mucluc.py --ghi    thêm: ghi docs/ke-hoach/MUC-LUC.md
"""
import collections, glob, os, re, sys

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
DIR = os.path.join(ROOT, "docs/ke-hoach")
CO = {"S": 1, "M": 2, "L": 3, "XL": 4}
MUC = ["bắt buộc", "nên", "sau"]

def read():
    items, errs = {}, []
    for path in sorted(glob.glob(os.path.join(DIR, "[0-9]*.md"))):
        text = open(path).read()
        for m in re.finditer(r"^### ([A-Z0-9]+-\d+) · (.+)\n+(.*)\n", text, re.M):
            code, name, line = m[1], m[2].strip(), m[3]
            f = dict((k.strip(), v.strip()) for k, _, v in (p.partition(":") for p in line.split("|")))
            end = re.search(r"^#{2,3} ", text[m.end():], re.M)
            body = text[m.end():m.end() + end.start()] if end else text[m.end():]
            it = dict(ma=code, ten=name, tep=os.path.basename(path), moc=f.get("Mốc", "?"), co=f.get("Cỡ", "?"), muc=f.get("Mức", "?"),
                      truoc=[x.strip() for x in re.split(r"[,;]", f.get("Cần trước", "?")) if x.strip() and x.strip().lower() != "không"])
            if code in items: errs.append(f"{code}: trùng mã")
            if not re.fullmatch(r"M[0-7]", it["moc"]): errs.append(f"{code}: mốc '{it['moc']}'")
            if it["co"] not in CO: errs.append(f"{code}: cỡ '{it['co']}'")
            if it["muc"] not in MUC: errs.append(f"{code}: mức '{it['muc']}'")
            for need in ("Vì sao", "Làm", "Đạt khi"):
                if f"**{need}:**" not in body: errs.append(f"{code}: thiếu '{need}'")
            items[code] = it
    for it in items.values():
        for b in it["truoc"]:
            if b not in items: errs.append(f"{it['ma']}: cần {b} nhưng không có việc đó")
            elif items[b]["moc"] > it["moc"]: errs.append(f"{it['ma']} ({it['moc']}) cần {b} ở mốc sau ({items[b]['moc']})")
    state = {}
    def walk(c, trail):
        if state.get(c) == 2 or c not in items: return
        if state.get(c) == 1: errs.append("vòng lặp: " + " > ".join(trail[trail.index(c):] + [c])); return
        state[c] = 1
        for b in items[c]["truoc"]: walk(b, trail + [c])
        state[c] = 2
    for c in items: walk(c, [])
    return items, errs

def main():
    items, errs = read()
    for e in errs: print("SAI ", e)
    by = collections.Counter((i["moc"], i["muc"]) for i in items.values())
    print(f"{len(items)} việc, {len(errs)} chỗ phải sửa")
    for m in sorted({i["moc"] for i in items.values()}): print(m, " ".join(f"{k}: {by[m, k]}" for k in MUC))
    if "--ghi" in sys.argv:
        out = ["# Mục lục mọi việc", "", f"{len(items)} việc, dựng bằng `tools/mucluc.py` từ sáu chương. Sửa ở chương rồi chạy lại, đừng sửa tay ở đây.", ""]
        for m in sorted({i["moc"] for i in items.values()}):
            now = sorted((i for i in items.values() if i["moc"] == m), key=lambda i: (MUC.index(i["muc"]), i["tep"], i["ma"]))
            out += [f"## {m}: {len(now)} việc", "", "| Mã | Việc | Mức | Cỡ | Cần trước |", "|---|---|---|---|---|"]
            out += [f"| [{i['ma']}]({i['tep']}) | {i['ten']} | {i['muc']} | {i['co']} | {', '.join(i['truoc']) or ''} |" for i in now] + [""]
        open(os.path.join(DIR, "MUC-LUC.md"), "w").write("\n".join(out))
    sys.exit(bool(errs))
main()
