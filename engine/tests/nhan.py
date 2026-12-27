"""Chạy từng công tắc riêng, luôn dùng ổ C thử mới."""
import os
from pathlib import Path
import re
from statistics import median
import subprocess
import struct
import sys
import tempfile
from time import monotonic
import zlib


def seed(root):
    # Bản ghi thứ hai vắt qua khối 64 KiB, bản cuối bị cắt.
    config = root / "Windows" / "System32" / "config"
    config.mkdir(parents=True)
    path = b"HKCU\\Software\\VigilReplay"
    with (config / "vigil.reglog").open("wb") as f:
        for name, value in ((b"first", bytes(65436)), (b"block", b"x" * 131073),
                            (b"end", b"OK")):
            body = struct.pack("<5I", 3, 3, len(path), len(name), len(value)) + path + name + value
            f.write(struct.pack("<II", len(body) + 8, zlib.crc32(body)))
            f.write(body)
        f.write(b"partial")

names = ("he.diachi", "he.cho", "he.sodangky")


def measure(enabled, deadline):
    with tempfile.TemporaryDirectory() as tmp:
        root = Path(tmp) / "c"
        run = Path(tmp) / "run"
        root.mkdir()
        run.mkdir()
        seed(root)
        options = ";".join(f"{name}={int(name in enabled)}" for name in names)
        print(options, flush=True)
        env = dict(os.environ, VIGIL_ROOT=str(root), VIGIL_RUN=str(run),
                   VIGIL_OPT=options, VIGIL_DEM="0", VIGIL_OPT_FILE="/dev/null")
        if enabled == names:
            # Tăng khả năng lộ con trỏ chưa khởi tạo trên glibc, ngoài lượt đo.
            env.setdefault("MALLOC_PERTURB_", "165")
        remaining = deadline - monotonic()
        if remaining <= 0:
            raise SystemExit("Het thoi gian do")
        result = subprocess.run(sys.argv[1:], env=env, check=True,
                                timeout=min(10, remaining), stdout=subprocess.PIPE)
        sys.stdout.buffer.write(result.stdout)
        sys.stdout.flush()
        if b"nhan OK" not in result.stdout:
            raise SystemExit("EXE chua chay xong")
        scores = {}
        for name in names:
            values = re.findall(rf"(?m)^{re.escape(name)} (\d+\.\d+) ns/call\r?$",
                                result.stdout.decode("ascii", "replace"))
            if len(values) != 1:
                raise SystemExit(f"Sai ket qua {name}")
            scores[name] = float(values[0])
        return scores


def main():
    start = monotonic()
    deadline = start + 58  # chừa thời gian dọn thư mục và in kết quả
    samples = {name: [] for name in ("off", *names)}
    for i in range(5):
        # Mốc tắt chung mỗi vòng, xoay thứ tự bật để giảm lệch do tải máy.
        samples["off"].append(measure((), deadline))
        offset = i % len(names)
        for name in names[offset:] + names[:offset]:
            samples[name].append(measure((name,), deadline))
    measure(names, deadline)  # thử tương tác riêng, không trộn vào trung vị
    print("median ns/call (n=5)", *names)
    for config, rows in samples.items():
        print(config, *(median(row[name] for row in rows) for name in names))
    print(f"{monotonic() - start:.2f} s")


if __name__ == "__main__":
    main()
