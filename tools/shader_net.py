"""Sinh mã SPIR-V cho lượt trình khung."""
import os
from pathlib import Path
import shutil
import struct
import subprocess
import tempfile

engine = Path(__file__).resolve().parents[1] / "engine"
sdk = Path(os.getenv("ANDROID_SDK_ROOT") or os.getenv("ANDROID_HOME") or
           Path(os.getenv("LOCALAPPDATA", ".")) / "Android/Sdk")
ndk = sorted(sdk.glob("ndk/*/shader-tools/windows-x86_64/glslc.exe"))
compiler = shutil.which("glslc") or (ndk[-1] if ndk else shutil.which("glslangValidator"))
if not compiler:
    raise SystemExit("Cần glslc trong NDK hoặc glslangValidator trong PATH")
flags = ["-V", "-Os"] if "glslangValidator" in Path(compiler).name else ["-O"]
lines = ["// Sinh bằng tools/shader_net.py", "#pragma once"]
with tempfile.TemporaryDirectory() as tmp:
    output = Path(tmp) / "net.spv"
    for stage in ("vert", "frag"):
        subprocess.run([compiler, *flags, engine / "shader" / ("net." + stage),
                        "-o", output], check=True)
        words = [f"0x{x:08x}" for x, in struct.iter_unpack("<I", output.read_bytes())]
        assert words[0] == "0x07230203"
        lines.append(f"static const u32 net_{stage}[] = {{")
        for i in range(0, len(words), 8):
            lines.append("    " + ", ".join(words[i:i+8]) + ",")
        lines.append("};")
(engine / "d3d_net_spv.h").write_bytes(("\n".join(lines)+"\n").encode())
