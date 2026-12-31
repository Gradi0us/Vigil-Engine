"""Compare an existing Android /storage game with its local pkg_version (read only).

The checks use the game's own manifest for corruption detection. They do not
authenticate the manifest. No game content, user identifiers or device paths
are written to the summary. ADB only runs stat and md5sum against named files.
"""
import argparse
import hashlib
import json
import os
from pathlib import Path, PurePosixPath
import re
import shlex
import subprocess
import struct
import time


BULK = {".blk", ".usm", ".pck", ".chroma"}


def entries(data):
    out = {}
    for line in data.decode("utf-8-sig").splitlines():
        if not line.strip():
            continue
        item = json.loads(line)
        if not isinstance(item, dict) or not {"remoteName", "md5", "fileSize"} <= item.keys():
            raise ValueError("malformed manifest entry")
        name, md5, size = item["remoteName"], item["md5"], item["fileSize"]
        if (not isinstance(name, str) or not name or name.startswith(("/", "-")) or
                "\\" in name or not name.isprintable() or len(name.encode()) > 2048 or
                any(p in ("", ".", "..") for p in name.split("/")) or name in out or
                not isinstance(md5, str) or not re.fullmatch("[0-9a-fA-F]{32}", md5) or
                type(size) is not int or size < 0):
            raise ValueError("invalid path, duplicate, digest or size")
        out[name] = (size, md5.lower())
    if not out:
        raise ValueError("empty manifest")
    return out


def batches(names, cap=3000, sizes=None):
    buf = []
    used = weight = 0
    for name in names:
        w = len(shlex.quote(name).encode()) + 1
        size = sizes[name][0] if sizes is not None else 0
        if buf and (used + w > cap or weight + size > 1 << 30):
            yield buf
            buf, used, weight = [], 0, 0
        buf.append(name)
        used += w
        weight += size
    if buf:
        yield buf


def guest_index(manifests):
    """Create an ephemeral, local RCDATA index for client_mount.c.

    Only relative paths and sizes are included. No game data or executables
    are copied. Keep the resulting test executable out of distributions.
    """
    names = set()
    records = bytearray()
    for data in manifests:
        for name, (size, _) in entries(data).items():
            key = name.casefold()
            if (key in names or any(c in name for c in ':*?"<>|') or
                    any(re.fullmatch(r"(?i:con|prn|aux|nul|conin\$|conout\$|(?:com|lpt)[0-9¹²³])",
                                     p.split(".")[0].rstrip()) for p in name.split("/")) or
                    any(p.endswith((" ", ".")) for p in name.split("/")) or size >= 1 << 63):
                raise ValueError("invalid Windows file name, size or duplicate")
            names.add(key)
            path = name.replace("/", "\\").encode("utf-16-le")
            records += struct.pack("<QH", size, len(path)//2) + path
    if not names:
        raise ValueError("empty index")
    return struct.pack("<4sI", b"VGM1", len(names)) + records


def parse_result(data, names, digest):
    result = {}
    expected = set(names)
    pattern = r"([0-9a-fA-F]{32}) [ *](.+)" if digest else r"(\d+) (.+)"
    for line in data.decode("utf8", "replace").splitlines():
        m = re.fullmatch(pattern, line)
        if not m:
            continue
        value, name = m.groups()
        if name in expected:
            if name in result:
                raise RuntimeError("duplicate tool output")
            result[name] = value.lower() if digest else int(value)
    return result


def compare(folder, manifest, policy, execute, report, *, manifest_name="pkg_version"):
    if policy not in {"none", "startup", "all"}:
        raise ValueError("invalid comparison policy")
    # Optional content has its own snapshot. Do not allow an arbitrary
    # directory or a shell option as the name of that snapshot.
    if not re.fullmatch(r"(?:[A-Za-z0-9][A-Za-z0-9_().-]{0,125}_)?pkg_version", manifest_name):
        raise ValueError("expected a pkg_version manifest name")
    if (not folder.startswith("/storage/") or ".." in folder.split("/") or
            not folder.isprintable() or not folder.removeprefix("/storage/").strip("/.")):
        raise ValueError("Android /storage directory required")
    files = entries(manifest)
    prefix = "cd " + shlex.quote(folder) + " || exit 3; "
    local_sha = hashlib.sha256(manifest).hexdigest()
    def verify_snapshot():
        remote = execute(prefix + "/system/bin/sha256sum " + shlex.quote(manifest_name), 30).split()
        if remote != [local_sha.encode("ascii"), manifest_name.encode("ascii")]:
            raise RuntimeError("device manifest does not match reference")
    verify_snapshot()
    names = [n for n in files if policy == "all" or
             (policy == "startup" and PurePosixPath(n).suffix.lower() not in BULK)]
    result = dict(manifest_sha256=local_sha, total=len(files),
                  bytes=sum(x[0] for x in files.values()), policy=policy,
                  digest_expected=len(names), issues=[], complete=False)
    start = time.monotonic()
    for digest, query, cmd in [(False, list(files), "/system/bin/stat -c '%s %n' "),
                               (True, names, "/system/bin/md5sum ")]:
        key = "digest" if digest else "size"
        result[key + "_ok"] = result[key + "_checked"] = result[key + "_bytes"] = 0
        for batch in batches(query, sizes=files if digest else None):
            args = " ".join(shlex.quote(n) for n in batch)
            # Failed reads produce no result for that name. Keep checking other files.
            data = execute(prefix + cmd + args + " 2>/dev/null", 450 if digest else 40)
            got = parse_result(data, batch, digest)
            for n in batch:
                result[key + "_checked"] += 1
                if got.get(n) == files[n][int(digest)]:
                    result[key + "_ok"] += 1
                    result[key + "_bytes"] += files[n][0]
                else:
                    result["issues"].append(dict(file=n, stage=key,
                        reason="unreadable" if n not in got else "mismatch"))
            result["seconds"] = round(time.monotonic() - start, 2)
            report(result)
    # A slow OTG scan can overlap reconnection or a launcher updating its
    # package. Keep the last progress snapshot incomplete in that case.
    verify_snapshot()
    result["seconds"] = round(time.monotonic() - start, 2)
    result["complete"] = True
    report(result)
    return result


def main():
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument("folder")
    p.add_argument("reference", type=Path)
    p.add_argument("summary", type=Path)
    p.add_argument("--serial", default=os.environ.get("ANDROID_SERIAL"))
    p.add_argument("--digest", choices=("none", "startup", "all"), default="none")
    p.add_argument("--manifest-name", default="pkg_version",
                   help="Manifest in the device game directory, e.g. beyond_pkg_version")
    opt = p.parse_args()
    if opt.summary.exists() or opt.summary.suffix.lower() != ".json":
        p.error("choose a new .json summary")
    def execute(cmd, timeout):
        adb = ["adb"] + (["-s", opt.serial] if opt.serial else [])
        job = subprocess.run(adb + ["shell", "-T", cmd], stdout=subprocess.PIPE,
                             stderr=subprocess.PIPE, timeout=timeout)
        if job.returncode not in (0, 1) or (job.returncode and job.stderr):
            raise RuntimeError("ADB, mount or tool error")
        return job.stdout
    def report(data):
        opt.summary.write_text(json.dumps(data, indent=2, ensure_ascii=False) + "\n",
                               encoding="utf-8")
    summary = compare(opt.folder, opt.reference.read_bytes(), opt.digest, execute, report,
                      manifest_name=opt.manifest_name)
    print(json.dumps({k: v for k, v in summary.items() if k != "issues"}))
    return 2 if summary["issues"] else 0


if __name__ == "__main__":
    raise SystemExit(main())
