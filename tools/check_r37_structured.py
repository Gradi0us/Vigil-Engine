"""Offline Windows check for the R37 DXBC replay path. Pass --ndk for alternate SDKs."""
from __future__ import annotations

import argparse
import os
from pathlib import Path
import shutil
import subprocess
import tempfile

ROOT = Path(__file__).resolve().parents[1]


def check(ndk: Path) -> None:
    finder = Path(os.environ["ProgramFiles(x86)"]) / "Microsoft Visual Studio/Installer/vswhere.exe"
    vs = subprocess.check_output(
        [finder, "-latest", "-products", "*", "-requires",
         "Microsoft.VisualStudio.Component.VC.Tools.x86.x64", "-property", "installationPath"],
        text=True,
    ).strip()
    vc = Path(vs) / "VC/Auxiliary/Build/vcvars64.bat"
    clang = ndk / "toolchains/llvm/prebuilt/windows-x86_64/bin/clang.exe"
    validate = ndk / "shader-tools/windows-x86_64/spirv-val.exe"
    for exe in (vc, clang, validate):
        if not exe.is_file():
            raise FileNotFoundError(exe)
    with tempfile.TemporaryDirectory(prefix="vigil-sm5-") as temp:
        work = Path(temp)
        # Host isolation. Keep the exact Shader/ShOpts definitions and real
        # optimization pass, excluding unrelated Android runtime dependencies.
        header = (ROOT / "engine/d3d.h").read_text(encoding="utf-8")
        types = header[header.index("enum { SH_VS"):header.index("// ======== d3d_gfx.c:")]
        (work / "d3d.h").write_text(
            """#pragma once
#include <stdint.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>
typedef uint8_t u8;
typedef uint16_t u16;
typedef uint32_t u32;
typedef uint64_t u64;
typedef int8_t i8;
typedef int16_t i16;
typedef int32_t i32;
typedef int64_t i64;
#define strcasecmp _stricmp
#define strncasecmp _strnicmp
""" + types, encoding="utf-8")
        (work / "toi_uu.h").write_text(
            "extern bool useopt;\n#define opt_count(a,b) ((void)0)\n#define opt_on(a) (useopt)\n",
            encoding="ascii")
        for name in ("d3d_sm5.c", "d3d_spv.h", "d3d_spvopt.c", "tests/r37_structured.c"):
            shutil.copyfile(ROOT / "engine" / name, work / Path(name).name)
        (work / "check.cmd").write_text(
            f'''@echo off
call "{vc}" >nul || exit /b 1
call "{ROOT / "tools/build_r37_structured.cmd"}" "%CD%" || exit /b 2
"{clang}" --target=x86_64-pc-windows-msvc -std=gnu11 -O1 -I"{ROOT / "android/khronos"}" -D_CRT_SECURE_NO_WARNINGS -c d3d_sm5.c d3d_spvopt.c r37_structured.c || exit /b 3
link.exe /nologo /out:check.exe d3d_sm5.o d3d_spvopt.o r37_structured.o libcmt.lib libucrt.lib libvcruntime.lib kernel32.lib || exit /b 4
''', encoding="utf-8")
        subprocess.run(["cmd.exe", "/d", "/c", "check.cmd"], check=True, cwd=work)
        subprocess.run([work / "check.exe"], check=True, cwd=work)
        modules = sorted(work.glob("*.spv"))
        if len(modules) != 20:
            raise RuntimeError(f"expected 20 modules, got {len(modules)}")
        for module in modules:
            subprocess.run([validate, "--target-env", "vulkan1.3", module], check=True, cwd=work)
        print(f"R37_SM5 spirv_val={len(modules)} failures=0")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--ndk", type=Path, default=Path(os.environ.get("LOCALAPPDATA", "")) /
                        "Android/Sdk/ndk/27.1.12297006")
    check(parser.parse_args().ndk.resolve())
