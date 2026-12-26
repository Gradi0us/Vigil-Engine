"""Chấm nhật ký tạm, không mở chương trình trong kho."""
from pathlib import Path
from runpy import run_path
from tempfile import TemporaryDirectory

evaluate = run_path(str(Path(__file__).resolve().parents[2] / "tools/kho_thu.py"))["evaluate"]
with TemporaryDirectory() as folder:
    dest = Path(folder)
    names = ["UnityMain", "mono_init", "TestAW", "TestWW", "GetWindowTextW", "#17"]
    rows = [f"GetProcAddress\tUSER32.dll!{name}\tapp\tapp\t1\n" for name in names]
    (dest / "missing.tsv").write_text("".join(rows), encoding="utf8")
    log = dest / "log"
    log.write_text("noise\nvigil: lỗi đầu\nvigil: lỗi sau\n", encoding="utf8")
    item = {"success": {}}
    failure = evaluate(item, dest, 127)
    assert failure["missing"] == ["user32.dll!GetWindowTextW", "user32.dll!#17"]
    assert failure["reason"].startswith("vigil: lỗi đầu")
    assert evaluate(item, dest, 0)["ok"]
    log.write_text("", encoding="utf8")
    assert evaluate(item, dest, None)["reason"].startswith("hết giờ")
