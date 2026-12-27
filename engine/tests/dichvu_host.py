"""Thử trên Linux thật, dùng ổ C riêng và đếm cả luồng host."""
import fcntl
import os
from pathlib import Path
import struct
import subprocess
import sys
import tempfile
import time


def idle(enabled):
    env = dict(settings, VIGIL_OPT=f"he.dichvu={enabled}")
    with subprocess.Popen([*command, "idle"], env=env, stdout=subprocess.PIPE) as proc:
        assert proc.stdout.readline().strip() == b"ready"
        tasks = Path(f"/proc/{proc.pid}/task")
        counts = []
        for _ in range(20):
            counts.append(len(list(tasks.iterdir())))
            time.sleep(0.02)
        assert proc.wait(timeout=10) == 0
    print("he.dichvu", enabled, "threads", min(counts), max(counts))
    return min(counts), max(counts)


def locked():
    # Chỉ tiến trình con mở tệp. SIGKILL không chạy mã dọn dẹp.
    read_fd, write_fd = os.pipe()
    pid = os.fork()
    if not pid:
        import signal
        os.close(read_fd)
        with open(run / "services-v3", "a+b") as db:
            lock = struct.pack("hhqqi4x", fcntl.F_WRLCK, 0, 0, 1, 0)
            fcntl.fcntl(db, fcntl.F_OFD_SETLK, lock)
            os.write(write_fd, b"1")
            signal.alarm(15)
            signal.pause()
        os._exit(1)
    os.close(write_fd)
    try:
        assert os.read(read_fd, 1) == b"1"
        with subprocess.Popen([*command, "locked"], env=settings, stdout=subprocess.PIPE) as proc:
            try:
                assert proc.stdout.readline().strip() == b"unlock"
            finally:
                os.kill(pid, 9)
                os.waitpid(pid, 0)
                pid = 0
            assert proc.wait(timeout=10) == 0
    finally:
        os.close(read_fd)
        if pid:
            os.kill(pid, 9)
            os.waitpid(pid, 0)


command = sys.argv[1:]
with tempfile.TemporaryDirectory() as tmp:
    run = Path(tmp) / "run"
    run.mkdir()
    settings = dict(os.environ, VIGIL_ROOT=str(Path(tmp) / "c"), VIGIL_RUN=str(run),
                    VIGIL_OPT="he.dichvu=0")
    assert idle(0) == idle(1), "SCM làm tăng số luồng khi rảnh"
    locked()
    log = run / "eventlog.txt"
    with log.open("wb") as f:
        f.truncate(1024 * 1024)
    subprocess.run([*command, "internal"], env=settings, check=True, timeout=10)
    assert 0 < log.stat().st_size <= 1024
    assert b"dichvu_scm" in log.read_bytes()
