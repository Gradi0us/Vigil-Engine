"""Chạy từng công tắc riêng, luôn dùng ổ C thử mới."""
import os
from pathlib import Path
import subprocess
import struct
import sys
import tempfile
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
for enabled in ((), *[(name,) for name in names], names):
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
        result = subprocess.run(sys.argv[1:], env=env, check=True, timeout=10,
                                stdout=subprocess.PIPE)
        sys.stdout.buffer.write(result.stdout)
        sys.stdout.flush()
        if b"nhan OK" not in result.stdout:
            raise SystemExit("EXE chua chay xong")
