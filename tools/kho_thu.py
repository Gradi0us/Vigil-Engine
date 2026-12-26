#!/usr/bin/env python3
"""Tải và chấm chương trình Windows bằng Vigil."""
import argparse
from collections import Counter
from concurrent.futures import ThreadPoolExecutor
import hashlib
from http.client import HTTPException
import json
import os
from pathlib import Path, PureWindowsPath
import re
import shlex
import shutil
import signal
import stat
import subprocess as sp
import sys
import tempfile
import time
from urllib.request import urlopen
import zipfile
import zlib

TOOLS = Path(__file__).resolve().parent
REMOTE = "/data/local/tmp/ve5/kho"
ERRORS = (OSError, ValueError, HTTPException, sp.SubprocessError,
          zipfile.BadZipFile, RuntimeError, EOFError, zlib.error)


def outside(path):
    path = path.expanduser().resolve()
    if path.is_relative_to(TOOLS.parent):
        raise ValueError("--kho phải nằm ngoài kho mã")
    return path


def unpack(package, dest, item):
    if item["format"] != "zip":
        shutil.copyfile(package, dest / item["url"].rsplit("/", 1)[1])
        return
    with zipfile.ZipFile(package) as archive:
        if sum(z.file_size for z in archive.infolist()) > 4 * 1024**3:
            raise ValueError("ZIP quá lớn")
        for z in archive.infolist():
            name = z.orig_filename.replace("\\", "/")
            parts = name.removesuffix("/").split("/")
            if (stat.S_ISLNK(z.external_attr >> 16) or "\0" in name or
                    any(not p or p.endswith((" ", ".")) or ":" in p or
                        PureWindowsPath(p).is_reserved() for p in parts)):
                raise ValueError("đường dẫn ZIP không an toàn")
            target = dest.joinpath(*parts)
            if not target.resolve().is_relative_to(dest.resolve()):
                raise ValueError("đường dẫn thoát khỏi gói")
            if z.is_dir():
                target.mkdir(parents=True, exist_ok=True)
            else:
                target.parent.mkdir(parents=True, exist_ok=True)
                with archive.open(z) as src, target.open("xb") as out:
                    shutil.copyfileobj(src, out)
    if not (dest / item["exe"]).is_file():
        raise ValueError("ZIP thiếu EXE")


def prepare(item, folder, download):
    package = folder / "goi"
    pin = folder / "sha256"
    expected = item["sha256"] or (pin.read_text().strip() if pin.exists() else None)
    with tempfile.TemporaryDirectory(dir=folder) as tmp:
        stage = Path(tmp)
        source = package
        if not package.exists():
            if not download:
                raise ValueError("chưa tải")
            source = stage / "goi"
            with urlopen(item["url"], timeout=60) as response, source.open("xb") as out:
                if item["url"].startswith("https:") and not response.url.startswith("https:"):
                    raise ValueError("mất HTTPS")
                while chunk := response.read(1024**2):
                    if out.tell() + len(chunk) > item["size"]:
                        raise ValueError("vượt kích thước")
                    out.write(chunk)
        if source.stat().st_size != item["size"]:
            raise ValueError("sai kích thước")
        with source.open("rb") as stream:
            digest = hashlib.file_digest(stream, "sha256").hexdigest()
        if expected != digest and (expected is not None or source == package):
            raise ValueError("sai hoặc thiếu SHA256")
        fresh = stage / "app"
        fresh.mkdir()
        unpack(source, fresh, item)
        if expected is None:
            with pin.open("x", encoding="ascii") as out:
                out.write(digest + "\n")
        if source != package:
            source.replace(package)
        app = folder / "app"
        if app.exists():
            app.rename(stage / "old")
        fresh.rename(app)
    return app


def build_msi(app, root):
    helper = root / "kho-msi.exe"
    if helper.is_file():
        shutil.copyfile(helper, app / helper.name)
    else:
        cc = shutil.which("x86_64-w64-mingw32-gcc")
        if cc:
            cmd = [cc, "-Os", "-s", TOOLS / "kho_msi.c", "-o", app / helper.name]
        elif os.name == "nt" and shutil.which("cl.exe"):
            cmd = [shutil.which("cl.exe"), "/nologo", "/utf-8", "/MT", "/O1",
                   "/Fekho-msi.exe", TOOLS / "kho_msi.c"]
        else:
            raise ValueError("thiếu MinGW, MSVC x64 hoặc kho-msi.exe")
        sp.run(cmd, cwd=app, check=True, timeout=60, stdout=sys.stderr)


def environment(dest, goal):
    env = {"VIGIL_ROOT": f"{dest}/c", "VIGIL_OPT": "so.thieu=1",
           "VIGIL_THIEU": f"{dest}/missing.tsv", "VIGIL_SCREEN_BACKEND": "headless",
           "HOME": str(dest), "TMPDIR": str(dest)}
    if "frames" in goal:
        n = goal["frames"]
        env["VIGIL_SHOT"] = f"{dest}/shot_%d.ppm:{n},{n+5},{n+30}"
    return env


def picture(dest, goal):
    # P6 RGB, đúng dạng engine/screen.c ghi.
    for path in dest.glob("shot_*.ppm"):
        match = re.fullmatch(r"shot_(\d+)\.ppm", path.name)
        if not match or int(match[1]) < goal["frames"]:
            continue
        with path.open("rb") as f:
            header = f.readline(32), f.readline(64), f.readline(32)
            if header[0] != b"P6\n" or header[2] != b"255\n":
                continue
            size = re.fullmatch(rb"(\d+) (\d+)\n", header[1])
            if not size:
                continue
            count = int(size[1]) * int(size[2])
            if not 0 < count <= 33554432 or path.stat().st_size != f.tell() + count * 3:
                continue
            data = f.read(count * 3)
            if len(data) == count * 3 and (not goal["image"] or data.count(data[:3]) != count):
                return int(match[1])
    return 0


def windows_job(proc):
    # Trình trung gian đợi vào nhóm rồi mới mở chương trình.
    import ctypes as ct
    from ctypes.wintypes import HANDLE
    api = ct.WinDLL("kernel32", use_last_error=True)
    api.CreateJobObjectW.restype = HANDLE
    api.AssignProcessToJobObject.argtypes = [HANDLE, HANDLE]
    api.TerminateJobObject.argtypes = [HANDLE, ct.c_uint]
    api.CloseHandle.argtypes = [HANDLE]
    job = api.CreateJobObjectW(None, None)
    if not job or not api.AssignProcessToJobObject(job, int(proc._handle)):
        error = ct.WinError(ct.get_last_error())
        if job:
            api.CloseHandle(job)
        proc.stdin.close()
        proc.kill()
        proc.wait()
        raise error
    return api, job


def stop(proc, group):
    if group:
        api, job = group
        try:
            if not api.TerminateJobObject(job, 1):
                import ctypes
                raise ctypes.WinError(ctypes.get_last_error())
        finally:
            api.CloseHandle(job)
    else:
        try:
            os.killpg(proc.pid, signal.SIGKILL)
        except ProcessLookupError:
            pass
    proc.wait()


def local(item, app, dest, template):
    exe = app / item["exe"]
    cmd = []
    for part in template:
        if part == "{args}":
            cmd.extend(item["args"])
        else:
            cmd.append(part.replace("{exe}", str(exe)))
    env = dict(os.environ, **environment(dest, item["success"]))
    with (dest / "log").open("wb") as log:
        windows = os.name == "nt"
        if windows:
            gate = ("import sys,subprocess; "
                    "sys.exit(subprocess.call(sys.argv[1:], stdin=subprocess.DEVNULL) "
                    "if sys.stdin.read(1)=='1' else 1)")
            cmd = [sys.executable, "-I", "-c", gate, *cmd]
        proc = sp.Popen(cmd, cwd=exe.parent, env=env, stdout=log, stderr=sp.STDOUT,
                        stdin=sp.PIPE if windows else sp.DEVNULL, start_new_session=not windows)
        group = windows_job(proc) if windows else None
        deadline = time.monotonic() + item["timeout"]
        try:
            if windows:
                with proc.stdin:
                    proc.stdin.write(b"1")
            while proc.poll() is None:
                if time.monotonic() >= deadline:
                    return None
                if "frames" in item["success"] and picture(dest, item["success"]):
                    return proc.poll() or 0
                time.sleep(.15)
            return proc.returncode
        finally:
            stop(proc, group)


def adb(*args, timeout=120, check=True):
    return sp.run(["adb", "-s", os.environ["VG_DEV"], *args], check=check,
                  stdin=sp.DEVNULL, stdout=sp.PIPE, stderr=sp.STDOUT, timeout=timeout)


def phone(item, app, dest):
    base = REMOTE + "/" + item["name"]
    out = base + "/out"
    adb("shell", f"mkdir -p {out} {base}/c")
    adb("push", str(app), base + "/app", timeout=600)
    exe = base + "/app/" + item["exe"]
    env = environment(out, item["success"])
    env.update(VIGIL_ROOT=base + "/c", HOME=base, TMPDIR=base)
    command = shlex.join(["env", *(f"{k}={v}" for k, v in env.items()),
                          REMOTE + "/libvigilrun.so", exe, *item["args"]])
    # Nhóm riêng, đồng hồ trên máy vẫn dọn được khi mất cáp.
    script = f"""
cd {shlex.quote(exe.rsplit('/', 1)[0])} || exit 1
( sleep {item['timeout']}; echo timeout > {out}/status; kill -9 0 ) &
{command} > {out}/log 2>&1
echo $? > {out}/status
kill -9 0
"""
    adb("shell", "setsid sh -c " + shlex.quote(script),
        timeout=item["timeout"] + 20, check=False)
    adb("pull", out + "/.", str(dest))
    status = (dest / "status").read_text().strip()
    if status == "timeout":
        if "frames" in item["success"] and picture(dest, item["success"]):
            return 0
        return None
    return int(status)


def evaluate(item, dest, code):
    missing = {}
    book = dest / "missing.tsv"
    if book.exists():
        for row in book.read_text("utf8", errors="replace").splitlines():
            fields = row.split("\t")
            if len(fields) == 5 and fields[0] in ("import", "GetProcAddress"):
                dll, sep, name = fields[1].partition("!")
                if sep and name and not (name.startswith(("Unity", "mono_"))
                                         or name.endswith(("AW", "WW"))):
                    missing[dll.lower() + sep + name] = None
    log = (dest / "log").read_text("utf8", errors="replace")
    crash = re.search(r"(?:unhandled exception|ngoại lệ|segmentation fault|access violation)"
                      r"(?:[\s:]+(?:0x)?[0-9a-f]{8})?", log, re.I)
    goal = item["success"]
    reason = ""
    if code is None:
        reason = "hết giờ"
    elif crash:
        reason = crash[0].strip()
    elif code != goal.get("exit", 0):
        reason = f"mã thoát {code}"
    elif goal.get("text", "") not in log:
        reason = "thiếu chữ " + goal["text"]
    elif "frames" in goal and not picture(dest, goal):
        reason = "thiếu khung hoặc ảnh đơn sắc"
    ok = not reason
    if reason:
        reason = next((line.strip() for line in log.splitlines()
                       if line.lstrip().startswith("vigil:")), reason)
    if reason and missing:
        reason += ", thiếu " + next(iter(missing))
    if ok:
        reason = (f"khung {picture(dest, goal)}, ảnh có màu khác nhau"
                  if "frames" in goal else f"mã {code} " + goal.get("text", ""))
    return {"ok": ok, "reason": reason, "missing": list(missing)}


def table(results):
    def cell(value):
        return value.replace("|", r"\|").replace("\n", " ").replace("\r", " ")

    print("| Tên | Loại | Kết quả | Lý do |")
    print("|---|---|---|---|")
    totals = Counter()
    for item in results:
        totals.update(set(item["missing"]))
        state = "Đạt" if item["ok"] else "Hỏng"
        print(f"| {item['name']} | {cell(item['type'])} | {state} | {cell(item['reason'])} |")
    print("\n| Hàm thiếu | Số chương trình |\n|---|---:|")
    for name, count in sorted(totals.items(), key=lambda x: (-x[1], x[0])):
        print(f"| {cell(name)} | {count} |")


def process(item, options):
    result = {"name": item["name"], "type": item["type"], "ok": False, "missing": []}
    try:
        folder = outside(options.kho / item["name"] / item["version"])
        folder.mkdir(parents=True, exist_ok=True)
        app = prepare(item, folder, options.action == "tai")
        if options.action == "tai":
            result.update(ok=True, reason="đã kiểm SHA256")
        else:
            if item["format"] == "msi":
                build_msi(app, options.kho)
            dest = Path(tempfile.mkdtemp(prefix="run-", dir=folder))
            (dest / "c").mkdir()
            if options.action == "dien-thoai":
                code = phone(item, app, dest)
            else:
                code = local(item, app, dest, options.template)
            result.update(evaluate(item, dest, code), run=dest.name)
    except ERRORS as exc:
        if isinstance(exc, (ValueError, zipfile.BadZipFile)):
            result["reason"] = str(exc)
        elif isinstance(exc, sp.TimeoutExpired):
            result["reason"] = "hết giờ khi chuẩn bị hoặc truyền tệp"
        elif isinstance(exc, sp.CalledProcessError):
            result["reason"] = f"{Path(exc.cmd[0]).name} trả mã {exc.returncode}"
        else:
            result["reason"] = type(exc).__name__
    print(item["name"], result["reason"], file=sys.stderr, flush=True)
    return result


def main(argv=None):
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--kho", type=Path, required=True)
    parser.add_argument("action", choices=["tai", "chay", "bang", "dien-thoai"])
    parser.add_argument("names", nargs="*")
    parser.add_argument("--lenh", help='Ví dụ "vigilrun {exe} {args}"')
    parser.add_argument("-j", type=int, default=1)
    parser.add_argument("--runner", type=Path, help="libvigilrun.so cho Android")
    opts = parser.parse_intermixed_args(argv)
    opts.kho = outside(opts.kho)
    report = opts.kho / "ket-qua.json"
    if opts.action == "bang":
        table(json.loads(report.read_text("utf8")))
        return 0
    catalog = json.loads((TOOLS / "kho-thu.json").read_text("utf8"))
    items = [x for x in catalog if not opts.names or x["name"] in opts.names]
    if len(items) != len(set(opts.names)) and opts.names:
        parser.error("tên không có trong kho-thu.json")
    if opts.j < 1:
        parser.error("-j phải dương")
    if opts.action == "chay":
        cmd = shlex.split(opts.lenh or "")
        if not cmd or "{" in cmd[0]:
            parser.error("cần --lenh bắt đầu bằng chương trình chạy Vigil")
        if not any("{exe}" in part for part in cmd):
            cmd.append("{exe}")
        if "{args}" not in cmd:
            cmd.append("{args}")
        runner = shutil.which(cmd[0])
        if not runner:
            parser.error("không tìm thấy chương trình chạy trong --lenh")
        cmd[0] = str(Path(runner).resolve())
        opts.template = cmd
    if opts.action == "dien-thoai":
        if not os.environ.get("VG_DEV") or not opts.runner or not opts.runner.is_file():
            parser.error("cần VG_DEV và --runner trỏ đến libvigilrun.so")
        lib = opts.runner.with_name("libvigilengine.so")
        if not lib.is_file():
            parser.error("cần libvigilengine.so cạnh libvigilrun.so")
        adb("shell", f"rm -rf {REMOTE} && mkdir -p {REMOTE}")
        adb("push", str(opts.runner), REMOTE + "/libvigilrun.so")
        adb("push", str(lib), REMOTE + "/libvigilengine.so")
        adb("shell", f"chmod 755 {REMOTE}/libvigilrun.so")
    with ThreadPoolExecutor(opts.j) as pool:
        results = list(pool.map(lambda x: process(x, opts), items))
    if opts.action != "tai":
        with tempfile.NamedTemporaryFile("w", dir=opts.kho, encoding="utf8", delete=False) as f:
            json.dump(results, f, ensure_ascii=False, indent=2)
        Path(f.name).replace(report)
        table(results)
    return int(any(not r["ok"] for r in results))


if __name__ == "__main__":
    sys.stdout.reconfigure(encoding="utf8")
    sys.stderr.reconfigure(encoding="utf8")
    try:
        sys.exit(main())
    except ERRORS as error:
        sys.exit(str(error))
