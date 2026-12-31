"""Verify R37 off-screen raster output in a directory from r32_parity.py.

Checks the raw logs, executable identity, exact level, five per-draw checksums,
word and pixel counts and the guest's own exit. No device access is performed.
"""
import argparse
import json
from pathlib import Path
import re

if __package__:
    from .r32_parity import EXIT, sha
else:
    from r32_parity import EXIT, sha

# (R32 runner key, requested D3D feature level, VS UAV slot or 0 for no UAV)
REQUIRED = (("r37_gfx", "b100", 63), ("r37_gfx_--uav1", "b100", 1),
            ("r37_gfx_--fl110", "b000", 0))
OPTIONAL = ("r37_gfx_--fl110_--uav1", "b000", 1)
DRAWS = (
    ("direct",   0, 0, 67, 37),
    ("indexed",  3, 2, 65, 34),
    ("indirect", 1, 4, 53, 36),
    ("empty",    0, 0,  0,  0),
    ("deferred", 5, 6, 66, 37),
)


def expected(level, slot, driver="hardware"):
    """Derive the expected image independently of the guest's readback."""
    rows = [f"R37_GFX driver={driver} request={level} selected={level} vs_slot={slot} hr=00000000"]
    for name, left, top, right, bottom in DRAWS:
        checksum = 2166136261
        for y in range(37):
            for x in range(67):
                pixel = 0xffffffff if name == "empty" else 0xffff00ff
                if left <= x < right and top <= y < bottom:
                    pixel = (0xffc50000 if slot else 0xff5b0000) | y << 8 | x
                checksum = ((checksum ^ pixel) * 16777619) & 0xffffffff
        rows.append(f"R37_GFX case={name} checksum={checksum:08x} pixel_mismatch=0 word_mismatch=0")
    rows.append(f"R37_GFX level={level} vs_slot={slot} pixels=12395 words={25 if slot else 0} "
                "pixel_mismatch=0 word_mismatch=0 failures=0 blocked=0")
    return rows


def classify(raw, rc, level, slot, android, driver="hardware"):
    text = raw.decode("utf-8-sig", "replace")
    if android and EXIT.findall(text) != [("r37_gfx.exe", f"{rc:08x}")]:
        return "invalid-exit"
    if re.search(r"^(?:FAIL|ERROR)\b", text, re.MULTILINE):
        return "failed"
    rows = [row for row in text.splitlines() if row.startswith("R37_GFX")]
    want = expected(level, slot, driver)
    if rc == 0 and rows == want:
        return "pass"
    if rc == 4:
        for hr in ("887a0004", "80070057"):
            if rows == [f"R37_GFX driver={driver} request={level} selected=0000 vs_slot={slot} hr={hr}",
                        f"R37_GFX stage=device hr={hr} blocked=1"]:
                return "blocked-device"
        if level == "b000" and slot == 1 and rows == [
                want[0], "R37_GFX stage=CreateVertexShader hr=80070057 blocked=1"]:
            return "blocked-replay"
    return "failed"


def check(directory, executable, windows=False):
    report = json.loads((directory / "results.json").read_text(encoding="utf-8"))
    if report["files"]["r37_gfx.exe"] != sha(executable.read_bytes()):
        raise ValueError("r37_gfx.exe SHA-256 differs from the runner's file")
    states = {}
    for platform in (("windows", "vivo") if windows else ("vivo",)):
        for case in (*REQUIRED, OPTIONAL):
            name, level, slot = case
            key = f"{name}-{platform}"
            if key not in report["results"]:
                if case != OPTIONAL:
                    states[key] = "missing"
                continue
            record = report["results"][key]
            raw = (directory / (key + ".log")).read_bytes()
            if record["log_sha"] != sha(raw):
                raise ValueError(f"{key} log SHA-256 mismatch")
            state = classify(raw, record["rc"], level, slot, platform == "vivo")
            if state == "pass" and record["issues"]:
                state = "runner-issue"
            states[key] = state
    return states


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("directory", type=Path)
    parser.add_argument("--exe-dir", type=Path, required=True)
    parser.add_argument("--windows", action="store_true", help="also require the hardware Windows logs")
    args = parser.parse_args()
    try:
        states = check(args.directory, args.exe_dir / "r37_gfx.exe", args.windows)
    except (KeyError, TypeError, ValueError, OSError) as exc:
        parser.error(str(exc))
    print(json.dumps(states, indent=2))
    # A blocked 11.0 VS UAV experiment is allowed only as an explicit diagnostic.
    return int(any(v != "pass" and not (k.startswith(OPTIONAL[0] + "-") and v == "blocked-replay")
                   for k, v in states.items()))


if __name__ == "__main__":
    raise SystemExit(main())
