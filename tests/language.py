"""Kiểm chuỗi Kotlin và bảng dịch dùng khi chạy ứng dụng."""
from pathlib import Path
import json
import re
import sys

ROOT = Path(__file__).resolve().parents[1]
VI = re.compile(r"[ÀÁÂÃÈÉÊÌÍÒÓÔÕÙÚÝĂĐĨŨƠƯẠ-ỹ]", re.I)
# Nhật ký và dấu phân cách stderr của engine, không phụ thuộc ngôn ngữ.
LOG = {
    ("App.kt", "không đặt được biến môi trường"),
    ("Tune.kt", "CPU mỗi khung ([0-9.]+) ms"),
    ("Tune.kt", "công tắc"),
    ("EngineText.kt", "công tắc"),
}
TOKEN = re.compile(r"""//[^\n]*|/\*.*?\*/|'(?:\\.|[^'\\])'|""" + '"""' + r"""|"|\w+|[^\s]""", re.S)


def scan(path, source):
    # Theo dõi cả chuỗi con trong biểu thức nội suy.
    literal = list(source)
    stack, previous, pos = [], "", 0
    while pos < len(source):
        if stack and stack[-1][0] in ('"', '"""'):
            quote, start, paired = stack[-1]
            if source.startswith(quote, pos):
                value = "".join(literal[start:pos])
                stack.pop()
                line = source[source.rfind("\n", 0, start) + 1:start-len(quote)]
                table = (path.name == "EngineText.kt" and source.startswith(" to \"", pos + 1)
                         or path.name == "EnginePanel.kt" and ("enum class Page(" in line or "Item(Page." in line)
                         or path.name == "PadView.kt" and re.search(r"\b(NONE|PAD|KEYS)\($", line))
                if VI.search(value) and not (paired or table or (path.name, value) in LOG):
                    yield f"{path}:{source.count(chr(10), 0, start)+1}: {value}"
                pos += len(quote)
                previous = ""
            elif source.startswith("${", pos):
                stack.append(("{", pos, False))
                previous = ""
                pos += 2
            else:
                pos += 2 if quote == '"' and source[pos] == "\\" else 1
            continue
        match = TOKEN.search(source, pos)
        if not match:
            break
        token, pos = match.group(), match.end()
        if token.startswith(("//", "/*")):
            continue
        if token in ('"', '"""'):
            stack.append((token, pos, bool(stack and stack[-1][0] == "t(")))
        elif token in ("(", "{", "["):
            stack.append(("t(" if token == "(" and previous == "t" else token, pos, False))
        elif token in (")", "}", "]") and stack:
            _, begin, _ = stack.pop()
            if stack and stack[-1][0] in ('"', '"""'):
                literal[begin:pos] = " " * (pos - begin)
        previous = token


def main():
    errors = []
    files = [p for p in ROOT.rglob("*.kt") if not {"build", ".gradle"} & set(p.relative_to(ROOT).parts)]
    for path in files:
        errors.extend(scan(path.relative_to(ROOT), path.read_text(encoding="utf-8")))
    app = ROOT / "android/app/src/main"
    catalog = json.loads((app / "assets/moi-truong.json").read_text(encoding="utf-8"))
    for item in catalog:
        if not item.get("use") or not item.get("en") or VI.search(item["en"]):
            errors.append(item["id"])
    header = (ROOT / "engine/toi_uu.h").read_text(encoding="utf-8")
    table = (app / "kotlin/com/vigil/engine/EngineText.kt").read_text(encoding="utf-8")
    codes = re.findall(r'^\s*X\(\w+,\s*"([^"]+)",\s*\d,\s*\d,', header, re.M)
    for code in codes:
        if f'"{code}" to "' not in table:
            errors.append(code)
    if errors:
        print("\n".join(errors), file=sys.stderr)
        return 1
    print(f"OK: {len(files)} Kotlin, {len(codes)} options, {len(catalog)} packages")
    return 0


if __name__ == "__main__":
    sys.exit(main())
