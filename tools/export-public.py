"""Export the reviewed PC source tree to an empty directory, offline."""
import argparse
import hashlib
import json
import os
import re
import shutil
import tempfile
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
CLIPS = ("docs/img/demo.gif", "docs/img/fluidmotion.gif")
REVIEWED = json.loads(Path(__file__).with_name("public-reviewed.json").read_text(encoding="utf8"))
DOCS = ("README.md", "THIRD-PARTY.md", "RELEASE-CHECK.md", ".gitignore", "docs/img/banner.svg", *CLIPS)
DEMO = "android/app/src/pc/assets/demo/Beacon Bay.exe"
DEMO_SHA = "8d06ba036faf28b7d364a1c62aa8a559a5c77bdb87e094d5688712c758ef77e3"
WRAPPER = "android/gradle/wrapper/gradle-wrapper.jar"
WRAPPER_SHA = "7d3a4ac4de1c32b59bc6a4eb8ecb8e612ccd0cf1ae1e99f66902da64df296172"
OCTET = r"(?:25[0-5]|2[0-4]\d|1?\d?\d)"
RULES = {
    "machine path": r"(?<!\w)[a-z]:[/\\]+(?=[a-z0-9_.-]{2})(?!pagefile\.sys|0Z|windows\b|program files\b|programdata\b|users(?:[/\\]+(?:vigil|default|public|%s)\b|[\"']))|/(?:home|Users)/(?!vigil\b)[\w.-]+|/mnt/[a-z]/|/data/user/\d+/",
    "email": r"[\w.+%-]{1,128}@[\w.-]+\.[a-z]{2,}",
    "private IP": rf"(?<![\d.])(?:10\.{OCTET}|192\.168|172\.(?:1[6-9]|2\d|3[01])|169\.254)\.{OCTET}\.{OCTET}(?![\d.])|\b(?:f[cd][\da-f]{{2}}|fe80):[\da-f:]+:",
    "credential": r"-----BEGIN [A-Z0-9 ]*PRIVATE KEY-----|\b(?:AKIA|ASIA)[A-Z0-9]{16}|gh[pousr]_[\w-]{20,}|github_pat_[\w_]{20,}|AIza[\w-]{35}|sk-[\w-]{16,}|Bearer\s+[\w.-]{12,}|(?:api[_-]?key|access[_-]?key|private[_-]?key|client[_-]?secret|password|passwd)[\"']?\s*[:=]\s*[\"']?[\w+/.-]{4,}|(?:secret|token)[\"']?\s*[:=]\s*[\"'][\w+/.-]{4,}[\"']|^\s*(?:secret|token)\s*=\s*[\w+/.-]{5,}\s*$",
    "private name": "NotiGuard",
    "device serial": r"(?:\b(?:android_serial|(?:device[ _-]?)?serial(?:no|number)?|ro\.serialno)[\"']?\s*[:= ]\s*[\"']?|\badb(?:\.exe)?\s+-s\s+)(?!(?:AtomicInteger|atomic_fetch_add|atomic_load|serial|malloc)\b)[a-z0-9_-]{5,}|\badb-[\w-]+\.|(?<![\w-])(?!0123456789ABCDEF|R16G16B16A16F|RGBA1010102)(?-i:(?=[A-Z0-9]{10,20}\b)(?=(?:[A-Z]*\d){5})(?=\d*[A-Z])[A-Z0-9]+)(?<!LL)\b",
}
for key in ("USERNAME", "USER", "ANDROID_SERIAL"):
    value = os.environ.get(key, "")
    if len(value) >= 6 and value.lower() not in ("administrator", "runner", "ubuntu", "android", "system"):
        RULES[key] = r"\b" + re.escape(value) + r"\b"
PATTERNS = {k: re.compile(v, re.I) for k, v in RULES.items()}


def check(name, line):
    # Synthetic path fixtures, fixed guest paths and C identifiers reviewed in full.
    if line.strip() in REVIEWED["exact"].get(name, ()):
        return
    # Fixed guest WIC version string.
    if name == "engine/nt_wic.c" and line.strip() == 'M(info, GetVersion) { return text_out(c, "10.0.0.0"); }':
        return
    for kind, pattern in PATTERNS.items():
        if kind == "email" and "@" not in line:
            continue
        if pattern.search(line):
            raise ValueError(kind)


def scan(file, name):
    check(name, name)
    # Unmodified Expat sources include upstream attribution email addresses.
    if name in REVIEWED["upstream"]:
        content = file.read_bytes().replace(b"\r\n", b"\n")
        if hashlib.sha256(content).hexdigest() != REVIEWED["upstream"][name]:
            raise ValueError(f"unreviewed upstream edit: {name}")
        return
    # Reproducible repo-owned guest built by tools/build_r40_play.cmd.
    if name == DEMO:
        if hashlib.sha256(file.read_bytes()).hexdigest() != DEMO_SHA:
            raise ValueError("unexpected demo executable")
        return
    if name == WRAPPER:
        with file.open("rb") as stream:
            digest = hashlib.sha256()
            while chunk := stream.read(65536):
                digest.update(chunk)
            if digest.hexdigest() != WRAPPER_SHA:
                raise ValueError("unexpected wrapper")
        return
    if name in CLIPS:
        from PIL import Image
        if file.stat().st_size > 8 * 1024 * 1024:
            raise ValueError(f"unexpected clip: {name}")
        with Image.open(file) as clip:
            if clip.format != "GIF" or clip.size != (600, 300) or not 2 <= clip.n_frames <= 120:
                raise ValueError(f"unexpected preview: {name}")
            for i in range(clip.n_frames):
                clip.seek(i)
                clip.load()
                if any(k in clip.info for k in ("comment", "xmp", "exif", "icc_profile")):
                    raise ValueError(f"metadata in {name}")
                if clip.info.get("extension", (b"NETSCAPE2.0",))[0] != b"NETSCAPE2.0":
                    raise ValueError(f"unexpected extension in {name}")
        return
    with file.open(encoding="utf8") as stream:
        for number, line in enumerate(stream, 1):
            try:
                if "\0" in line:
                    raise ValueError("binary data")
                check(name, line)
            except ValueError as error:
                raise ValueError(f"{name}:{number} {error}") from None


def export(root, dest, names):
    if dest.is_symlink() or getattr(dest, "is_junction", lambda: False)():
        raise ValueError("linked destination")
    dest.mkdir(parents=True, exist_ok=True)
    if any(dest.iterdir()):
        raise ValueError("destination must be empty")
    with tempfile.TemporaryDirectory(dir=dest.parent) as temp:
        stage = Path(temp)
        for name in names:
            if (name != DEMO and not re.fullmatch(r"[\w./-]+", name)) or any(p in ("", ".", "..") for p in name.split("/")):
                raise ValueError("invalid manifest path")
            src = root / "public" / name if name in DOCS else root / name
            if not src.is_file() or src.resolve() != src.absolute() or src.is_symlink():
                raise ValueError(f"missing or linked source: {name}")
            out = stage / name
            out.parent.mkdir(parents=True, exist_ok=True)
            with src.open("rb") as source, out.open("xb") as target:
                shutil.copyfileobj(source, target)
            shutil.copymode(src, out)
            scan(out, name)
        for entry in stage.iterdir():
            entry.rename(dest / entry.name)


def self_test():
    with tempfile.TemporaryDirectory() as temp:
        root = Path(temp).resolve()
        dest = root / "out"
        src = root / "sample.txt"
        for sample in [r"D:\private\build", "/home/test/cache", "x@example.org",
                       "10.2.3.4", "172.31.0.2", "192.168.0.1", "NotiGuard",
                       "api_key=abcd1234", "-----BEGIN RSA PRIVATE KEY-----",
                       "adb -s ABC123456", "ANDROID_SERIAL=12345678", "R58M12345AB"]:
            src.write_text(sample, encoding="utf8")
            try:
                export(root, dest, [src.name])
            except ValueError:
                if not any(dest.iterdir()):
                    continue
            raise AssertionError(sample)
        src.write_text("ok", encoding="utf8")
        (root / "unknown.kt").touch()
        export(root, dest, [src.name])
        assert list(dest.iterdir()) == [dest / src.name]
        try:
            export(root, dest, [src.name])
        except ValueError:
            print("Self-test passed")
            return
        raise AssertionError("nonempty destination")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("destination", type=Path, nargs="?")
    parser.add_argument("--self-test", action="store_true")
    args = parser.parse_args()
    try:
        if args.self_test:
            self_test()
        elif args.destination:
            manifest = Path(__file__).with_name("public-files.txt")
            names = [*DOCS, *manifest.read_text(encoding="utf8").splitlines()]
            export(ROOT, args.destination.absolute(), names)
            print(f"Exported {len(names)} files")
        else:
            parser.error("provide a destination or --self-test")
    except (OSError, ValueError) as error:
        parser.error(str(error))
