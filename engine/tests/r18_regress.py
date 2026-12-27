"""Chạy guest tin cậy qua vigil-run, so mã thoát và stdout (chuẩn hóa CRLF)."""
import argparse
from concurrent.futures import ThreadPoolExecutor
import hashlib
import json
import os
from pathlib import Path
import shlex
import signal
import subprocess
import tempfile

ARGS = {"maywin81": ["81"], "maywin10": ["10"], "dialog": ["sheet"],
        "dialog_32": ["sheet"], "vkcube": ["8"], "d3d9cube": ["8"],
        "d3d11cube": ["8"], "d3d12cube": ["8"]}
OPTIONS = {"driver": "he.driver=1", "driver_32": "he.driver=1",
           "kmdf": "he.driver=1", "ban": "ban.chung=1"}


def execute(command, exe, timeout):
    name = exe.stem.lower()
    with tempfile.TemporaryDirectory(prefix="r18-") as tmp:
        root = Path(tmp).resolve()
        run = root / "run"
        run.mkdir(mode=0o700)
        env = dict(os.environ, VIGIL_ROOT=str(root / "c"), VIGIL_RUN=str(run),
                   HOME=str(root), TMPDIR=str(root))
        if name == "maywin81":
            env["TZ"] = "UTC-7"
        if name in OPTIONS:
            env["VIGIL_OPT"] = ";".join(filter(None, (env.get("VIGIL_OPT"), OPTIONS[name])))
        argv = [*command, str(exe), *ARGS.get(name, [])]
        with subprocess.Popen(argv, cwd=root, env=env, stdin=subprocess.DEVNULL,
                              stdout=subprocess.PIPE, stderr=subprocess.PIPE,
                              start_new_session=os.name == "posix") as proc:
            try:
                out, err = proc.communicate(timeout=timeout)
            except subprocess.TimeoutExpired:
                if os.name == "posix":
                    try:
                        os.killpg(proc.pid, signal.SIGKILL)
                    except ProcessLookupError:
                        pass
                else:
                    proc.kill()
                proc.communicate()
                raise TimeoutError("quá hạn") from None
        if proc.returncode < 0:
            raise RuntimeError(f"tín hiệu {-proc.returncode}")
        return proc.returncode, out.replace(b"\r\n", b"\n"), err


def command_line(s):
    # Giữ đường dẫn tương đối khi chuyển sang thư mục riêng của mỗi ca.
    return [str(Path(x).resolve()) if Path(x).is_file() else x for x in shlex.split(s)]


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--guest", type=Path, default=Path("build/guest"))
    parser.add_argument("--runner", default="build/vigil-run", type=command_line)
    parser.add_argument("-j", type=int, default=4)
    parser.add_argument("--timeout", type=float, default=180)
    parser.add_argument("--logs", type=Path)
    mode = parser.add_mutually_exclusive_group(required=True)
    mode.add_argument("--golden", type=Path, help="JSON chuẩn đã duyệt")
    mode.add_argument("--record", type=Path, help="ghi chuẩn mới từ bản tin cậy")
    mode.add_argument("--reference", type=command_line, help="lệnh chạy bản chuẩn độc lập")
    args = parser.parse_args()
    if args.j < 1 or args.timeout <= 0 or not args.runner or args.reference == []:
        parser.error("kiểm tra lệnh, số luồng và thời hạn")
    folder = args.guest.resolve()
    cases = {p.relative_to(folder).as_posix(): p for p in sorted(folder.rglob("*"))
             if p.is_file() and p.suffix.lower() == ".exe"}
    if not cases:
        parser.error("không tìm thấy guest .exe")
    if args.record and args.record.exists():
        parser.error("tệp chuẩn đã tồn tại")
    expected = json.loads(args.golden.read_text(encoding="utf8")) if args.golden else {}

    def run_case(key):
        def run(cmd, label):
            code, out, err = execute(cmd, cases[key], args.timeout)
            if args.logs:
                dest = args.logs / (key + "." + label)
                dest.parent.mkdir(parents=True, exist_ok=True)
                Path(str(dest) + ".out").write_bytes(out)
                Path(str(dest) + ".err").write_bytes(err)
            return {"exit": code, "sha256": hashlib.sha256(out).hexdigest()}

        try:
            actual = run(args.runner, "test")
            if args.record:
                return actual, "" if actual["exit"] == 0 else "mã khác 0, không ghi chuẩn"
            if args.reference:
                want = run(args.reference, "ref")
                if want["exit"]:
                    return actual, f'bản chuẩn lỗi {want["exit"]}'
            elif key in expected:
                want = expected[key]
            else:
                return actual, "thiếu chuẩn"
            errors = []
            if actual["exit"] != want["exit"]:
                errors.append(f'cần mã {want["exit"]}')
            if actual["sha256"] != want["sha256"]:
                errors.append("khác stdout")
            return actual, ", ".join(errors)
        except (OSError, RuntimeError, KeyError, TypeError) as exc:
            return {}, str(exc)

    print(f'{"Guest":36} {"Mã":>5}  Kết quả')
    results = {}
    with ThreadPoolExecutor(args.j) as pool:
        for key, (actual, error) in zip(cases, pool.map(run_case, cases)):
            status = "HỎNG " + error if error else "GHI" if args.record else "ĐẠT"
            print(f'{key:36} {actual.get("exit", "-"):>5}  {status}', flush=True)
            if not error:
                results[key] = actual
    missing = sorted(set(expected) - set(cases))
    for key in missing:
        print(f"{key:36}     -  HỎNG thiếu EXE")
    failed = len(cases) + len(missing) - len(results)
    print(f'{"Thu mẫu" if args.record else "Đạt"} {len(results)}, hỏng {failed}')
    if args.record and not failed:
        with args.record.open("x", encoding="utf8") as f:
            json.dump(results, f, ensure_ascii=False, indent=2)
    return int(bool(failed))


if __name__ == "__main__":
    raise SystemExit(main())
