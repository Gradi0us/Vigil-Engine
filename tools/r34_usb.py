"""Private USB test tree. Only copies to a fresh private debug directory."""
import base64
import contextlib
import hashlib
import io
import json
import os
from pathlib import Path
import re
import secrets
import shlex
import struct
import subprocess
import tarfile
import tempfile
import time
if __package__:
    from . import r34_store, r33_pc_manifest
else:
    import r34_store, r33_pc_manifest

PKG = "com.vigil.engine"
BASE = "/data/user/0/" + PKG + "/cache/qa-usb-"
PREFIX = re.compile(re.escape(BASE) + "[0-9a-f]{16}")
BULK = (".blk", ".usm", ".pck")
DEFAULT = Path(r"C:\Program Files\HoYoPlay\games\Genshin Impact game")
MIN_FREE = 4 << 30


class Device:
    def __init__(self):
        self.serial = subprocess.check_output(["adb", "-d", "get-serialno"], timeout=10).decode().strip()
        if not re.fullmatch("[a-zA-Z0-9_-]{5,128}", self.serial) or self.serial == "unknown":
            raise RuntimeError("expected exactly one authorized USB device")
        self.app("test $(pwd) = /data/user/0/com.vigil.engine")

    def adb(self, *args, data=None, timeout=40):
        return subprocess.check_output(["adb", "-s", self.serial, *args], input=data, timeout=timeout)

    def shell(self, script, **kwargs):
        return self.adb("shell", "-T", script, **kwargs)

    def app(self, script, **kwargs):
        return self.shell("run-as " + PKG + " sh -c " + shlex.quote(script), **kwargs)

    def free(self):
        return int(self.app("df -k . | tail -1").split()[3]) * 1024

    def ensure(self, base):
        if not PREFIX.fullmatch(base):
            raise ValueError("invalid private session")
        self.app(f'test "$(realpath {base})" = {base} && test -f {base}/.r34 && '
                 f'test -z "$(find {base} -type l -print -quit)"', timeout=80)

    def put(self, base, label, data):
        if not PREFIX.fullmatch(base) or not re.fullmatch("[a-z0-9_.-]+", label) or label in (".", ".."):
            raise ValueError("invalid leaf")
        self.app(f"cd {base} && umask 077 && base64 -d >{label}.new && "
                 f"test $(stat -c %s {label}.new) = {len(data)} && mv {label}.new {label}",
                 data=base64.b64encode(data))

    def cleanup(self, base):
        self.ensure(base)
        if self.shell("pidof libvigilrun.so com.vigil.engine:engine com.vigil.engine:desk || :").strip():
            raise RuntimeError("guest still running")
        self.app("rm -rf " + base, timeout=120)


def partition(rows, remote_suffixes=BULK):
    local, remote, dirs = [], [], set()
    for i, (name, size, digest) in enumerate(rows):
        if size > 0 and name.lower().endswith(remote_suffixes):
            remote.append(i)
            if "/" in name:
                dirs.add(name.rsplit("/", 1)[0])
        else:
            local.append((name, size, digest))
    return local, remote, dirs


def stage(dev, store, root, work, remote_suffixes=BULK, game=True, extra=()):
    """Copy local binaries and directory structure. The engine creates remote entries."""
    root = Path(root)
    rows = store.rows
    local, remote, dirs = partition(rows, remote_suffixes)
    if game:
        for name in (*r33_pc_manifest.LISTS, "config.ini"):
            data = r33_pc_manifest.checked(root, name).read_bytes()
            if len(data) > 16 << 20:
                raise ValueError("extra file too large")
            local.append((name, len(data), hashlib.md5(data, usedforsecurity=False).hexdigest()))
    if not remote:
        raise ValueError("no remote data")
    for path in extra:
        if not re.fullmatch(r"r34_[a-z0-9_-]+\.exe", path.name):
            raise ValueError("unrecognized auxiliary probe")
    need = sum(r[1] for r in local)
    if need > 3 << 30 or dev.free() < MIN_FREE + 2 * need + (512 << 20):
        raise RuntimeError("insufficient space")
    base = BASE + secrets.token_hex(8)
    begin = time.monotonic()
    dev.app(f"umask 077 && mkdir {base} && cd {base} && mkdir game && touch .r34")
    print("stage", base.rsplit("/", 1)[1], len(local), need, len(remote), flush=True)
    with tempfile.TemporaryDirectory(dir=work) as temp:
        archive = Path(temp) / "initial.tar"
        index = Path(temp) / "usb.vgi"
        store.write_index(index)
        checks = []
        with tarfile.open(archive, "w", format=tarfile.USTAR_FORMAT) as tar:
            for directory in sorted(dirs):
                m = tarfile.TarInfo(directory)
                m.type, m.mode = tarfile.DIRTYPE, 0o700
                tar.addfile(m)
            for name, size, digest in local:
                f = r33_pc_manifest.checked(root, name)
                data = f.read_bytes()
                actual = hashlib.md5(data, usedforsecurity=False).hexdigest()
                if len(data) != size or digest != actual:
                    raise RuntimeError("source changed")
                checks.append(f"{digest}  {name}\n")
                info = tarfile.TarInfo(name)
                info.mode, info.size, info.mtime = 0o600, size, int(f.stat().st_mtime)
                tar.addfile(info, io.BytesIO(data))
                del data
            for exe in extra:
                tar.add(exe, exe.name, recursive=False)
        dev.put(base, "usb.vgi", index.read_bytes())
        dev.put(base, "remote", b"".join(struct.pack("<I", i) for i in remote))
        dev.put(base, "local.md5", "".join(checks).encode())
        dev.put(base, "snapshot", store.snapshot.hex().encode())
        # Use adb sync for binary files. Old Windows adb shell reads stdin
        # in text mode and treats 0x1a as EOF, even with shell -T.
        tmp = "/data/local/tmp/" + base.rsplit("/", 1)[1]
        dev.shell(f"mkdir -m 700 {tmp}")
        try:
            dev.adb("push", str(archive), tmp + "/initial.tar", timeout=600)
            extract = shlex.quote(f"cd {base}/game && umask 077 && tar -xf -")
            dev.shell(f"test $(stat -c %s {tmp}/initial.tar) = {archive.stat().st_size} && "
                      f"cat {tmp}/initial.tar | run-as {PKG} sh -c {extract}", timeout=280)
        finally:
            dev.shell(f"rm -f {tmp}/initial.tar && rmdir {tmp}")
        dev.ensure(base)
        if checks:
            out = dev.app(f"cd {base}/game && md5sum -c ../local.md5", timeout=240)
            if out.count(b": OK") != len(checks):
                raise RuntimeError("local checksum count mismatch")
    return dict(base=base, snapshot=store.snapshot.hex(), copied=len(local), local_bytes=need,
                remote=len(remote), remote_bytes=sum(rows[i][1] for i in remote),
                seconds=round(time.monotonic()-begin, 2))


@contextlib.contextmanager
def tunnel(dev, store, base):
    dev.ensure(base)
    if dev.app("cat " + base + "/snapshot").strip() != store.snapshot.hex().encode():
        raise ValueError("stale volume")
    token = secrets.token_bytes(32)
    with r34_store.serve(store, token) as server:
        dst = f"tcp:{server.port}"
        port = int(dev.adb("reverse", "--no-rebind", "tcp:0", dst).strip())
        try:
            if not 1024 <= port <= 65535:
                raise ValueError("unexpected reverse port")
            dev.app("cd " + base + " && rm -f ready ready.tmp")
            dev.put(base, "token", token)
            dev.put(base, "port", str(port).encode("ascii"))
            server.usb_port = port
            yield server
        finally:
            try:
                dev.app("cd " + base + " && rm -f token port")
            finally:
                if any(row.split()[-2:] == [f"tcp:{port}", dst] for row in
                       dev.adb("reverse", "--list").decode().splitlines()):
                    dev.adb("reverse", "--remove", f"tcp:{port}")


def sample(dev, folder, work):
    """Build a transport fixture outside of the game using three synthetic lists."""
    folder = Path(folder)
    tmp = work / "fixture"
    tmp.mkdir(exist_ok=True)
    names = ("r34-test.bin", "a.txt", "b.txt")
    for i, name in enumerate(names):
        data = (folder / name).read_bytes() if i == 0 else name.encode()
        target = tmp / name
        if not target.exists() or target.read_bytes() != data:
            target.write_bytes(data)
        if i == 0 and hashlib.sha256(data).hexdigest() != "188e628aeed9cfef2fb56d7dc286a35859e8326810337622bdeb66bd63110bc7":
            raise ValueError("unexpected I/O probe data")
        row = dict(remoteName=name, fileSize=len(data), md5=hashlib.md5(data, usedforsecurity=False).hexdigest())
        (tmp / r33_pc_manifest.LISTS[i]).write_text(json.dumps(row), encoding="utf8")
    store = r34_store.Store(tmp)
    result = stage(dev, store, tmp, work, (".bin",), game=False, extra=(folder / "r34_io_x64.exe",))
    return store, result


def verify_stage(dev, store, base):
    dev.ensure(base)
    if dev.app("cat " + base + "/snapshot").strip() != store.snapshot.hex().encode():
        raise ValueError("snapshot changed")
    index = base64.b64decode(dev.app("base64 " + base + "/usb.vgi"))
    with tempfile.TemporaryDirectory() as tmp:
        p = Path(tmp) / "index"
        store.write_index(p)
        if index != p.read_bytes():
            raise ValueError("index mismatch")
    ids = base64.b64decode(dev.app("base64 " + base + "/remote"))
    if not ids or len(ids) % 4:
        raise ValueError("invalid id list")
    groups = [i for (i,) in struct.iter_unpack("<I", ids)]
    if groups != sorted(set(groups)) or groups[-1] >= len(store.rows):
        raise ValueError("invalid ids")
    return groups


def mounted(dev, server, base, total, remote):
    """Check the native startup receipt after a fresh tunnel, before teardown."""
    if not PREFIX.fullmatch(base):
        raise ValueError("invalid base")
    receipt = dev.app(f"cat {base}/ready").decode("ascii").split()
    if len(receipt) != 4 or not all(item.isdecimal() for item in receipt):
        raise RuntimeError("missing mount receipt")
    pid, port, entries, count = map(int, receipt)
    if (pid <= 0 or port != server.usb_port or entries != total or count != remote or
            server.requests < 1 or server.bytes_sent < 1):
        raise RuntimeError("invalid mount receipt")
    return pid
