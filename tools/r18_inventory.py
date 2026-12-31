"""Windows x64 DLL inventory against a local unstripped Android engine build.
Install pefile and pyelftools. Run from the checkout using 64-bit Python.
Reads DLL metadata only. Never loads DLLs or executes the inspected engine.
"""
import argparse
import hashlib
import json
import os
from pathlib import Path
import re
import struct
import sys

from dophu import NHOM

ROOT = Path(__file__).resolve().parents[1]
EXTRA = """kernelbase sechost normaliz gdi32full combase shcore atlthunk
mdmregistration msmpeg2vdec msvproc urlmon netapi32 schannel dxcore d3d8
d3dcompiler_43 dxcompiler glu32 vulkan-1 xinput1_3 xinput9_1_0 xaudio2_7
xaudio2_8 xaudio2_9 msvcr100 msvcr110 msvcr120 msvcp100 msvcp110 msvcp120
vcruntime140 vcruntime140_1 msvcp140 msvcp140_1 msvcp140_2 concrt140 vcomp140"""
DLLS = sorted(set((" ".join(group for _, group in NHOM) + " " + EXTRA).split()))


def engine_exports(path):
    from elftools.elf.elffile import ELFFile
    source = (ROOT / "engine/pe.c").read_text(encoding="utf8")
    tables = set(re.findall(r"\bapi_\w+", re.search(r"tables\[\][^{]*\{(.*?)\}", source, re.S)[1]))
    tables.discard("api_nhan2")  # Runtime-filled .bss, not an ELF export table
    for src in (ROOT / "engine").glob("nt_them_nhan2*.c"):
        tables.update(re.findall(r"JOIN\((api_n2_\w+)\)", src.read_text(encoding="utf8")))
    aliases = dict(re.findall(r'\{\s*"([^"]+)",\s*"([^"]+)"\s*\}',
                              re.search(r"alias\[\]\[2\].*?\{(.*?)\};", source, re.S)[1]))
    names = {}
    with path.open("rb") as f:
        elf = ELFFile(f)
        symbols = elf.get_section_by_name(".symtab")
        if not symbols or not elf.get_section_by_name(".relr.dyn") or elf["e_machine"] != "EM_AARCH64":
            raise ValueError("Expected unstripped ARM64 engine with RELR")
        ro = elf.get_section_by_name(".rodata")
        strings = ro.data()
        def decode(addr):
            index = addr - ro["sh_addr"]
            if not 0 <= index < len(strings):
                raise ValueError("Unsupported API string address")
            return strings[index:strings.index(b"\0", index)].decode("ascii")
        data = elf.get_section_by_name(".data.rel.ro")
        block = data.data()
        for sym in symbols.iter_symbols():
            if sym.name not in tables or not sym["st_size"]:
                continue
            offset = sym["st_value"] - data["sh_addr"]
            if offset < 0 or offset + sym["st_size"] > len(block) or sym["st_size"] % 32:
                raise ValueError(f"Unexpected Api layout in {sym.name}")
            for pos in range(offset, offset + sym["st_size"], 32):
                dll, name = struct.unpack_from("<QQ", block, pos)
                if not name:
                    break
                names.setdefault(decode(dll), set()).add(decode(name))
            tables.remove(sym.name)
        if tables:
            raise ValueError(f"Missing API tables {sorted(tables)}")
    return {dll: set().union(*(names.get(key, set()) for key in aliases.get(dll, dll).split()))
            for dll in DLLS}


def windows_exports(path):
    import pefile
    with pefile.PE(str(path), fast_load=True) as pe:
        if pe.FILE_HEADER.Machine != 0x8664:
            raise ValueError(f"{path.name} is not AMD64")
        pe.parse_data_directories(directories=[pefile.DIRECTORY_ENTRY["IMAGE_DIRECTORY_ENTRY_EXPORT"]])
        def string(value):
            return value.decode("ascii", "replace") if value else None
        return [(s.ordinal, string(s.name), string(s.forwarder))
                for s in getattr(getattr(pe, "DIRECTORY_ENTRY_EXPORT", None), "symbols", [])]


def classify(exports, registered):
    return [[ordinal, name, forwarder,
             "ordinal_only" if name is None else "registered" if name in registered else "unmatched"]
            for ordinal, name, forwarder in exports]


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--engine", type=Path)
    parser.add_argument("--out", type=Path)
    parser.add_argument("--version", choices=["R18.1","R18.2"], default="R18.1")
    args = parser.parse_args()
    args.out = args.out or ROOT / "docs" / args.version
    inventory = "R18.2-DLL-Inventory.json" if args.version == "R18.2" else "R18.1-Windows-DLL-Inventory.json"
    if sys.platform != "win32" or struct.calcsize("P") != 8:
        parser.error("Use Windows x64 Python")
    import winreg
    builds = list((ROOT / "android/app/build/intermediates/cxx/Debug").glob("*/obj/arm64-v8a/libvigilengine.so"))
    if args.engine is None and len(builds) != 1:
        parser.error("Specify an unstripped build with --engine")
    engine = args.engine or builds[0]
    registry = engine_exports(engine)
    with winreg.OpenKey(winreg.HKEY_LOCAL_MACHINE, r"SOFTWARE\Microsoft\Windows NT\CurrentVersion") as key:
        build = ".".join(str(winreg.QueryValueEx(key, v)[0]) for v in ("CurrentBuild", "UBR"))
    rows = {}
    lines = [f"# {args.version} — Windows DLL inventory", "",
             f"Windows x64 {build}. Android ARM64 debug.", "",
             "Registered means a matching export name in an engine API table or explicit DLL alias.",
             "This includes stubs. No ABI, return-value, ordinal or runtime behavior is certified.",
             "Includes static inputs to api_nhan2. Unmatched includes possible dynamic redirects and app-local runtime dependencies.",
             f"See {inventory} for individual names, ordinals and forwarders.", "",
             "| DLL | Registered | Unmatched | Ordinal only | Forwarders |",
             "|---|---:|---:|---:|---:|"]
    for dll in DLLS:
        path = Path(os.environ["SystemRoot"]) / "System32" / (dll + ".dll")
        if not path.is_file():
            rows[dll] = None
            lines.append(f"| {dll} | Absent on host | — | — | — |")
            continue
        entries = classify(windows_exports(path), registry[dll])
        rows[dll] = entries
        totals = [sum(row[3] == status for row in entries)
                  for status in ("registered", "unmatched", "ordinal_only")]
        totals.append(sum(bool(row[2]) for row in entries))
        lines.append("| " + dll + " | " + " | ".join(map(str, totals)) + " |")
    payload = {"windows_build": build, "machine": "AMD64", "engine_arm64_sha256":
               hashlib.sha256(engine.read_bytes()).hexdigest(),
               "columns": ["ordinal", "name", "forwarder", "registration"],
               "absent_on_host": [name for name, values in rows.items() if values is None],
               "dlls": rows}
    args.out.mkdir(exist_ok=True, parents=True)
    (args.out / inventory).write_text(
        json.dumps(payload, ensure_ascii=False, separators=(",", ":")) + "\n", encoding="utf8")
    (args.out / f"{args.version}-Missing-API.md").write_text("\n".join(lines) + "\n", encoding="utf8")


if __name__ == "__main__":
    main()
