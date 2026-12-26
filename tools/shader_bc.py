"""Dựng và kiểm tra shader BC nhúng trong engine/d3d_bc.c."""
import os
from pathlib import Path
import re
import shutil
import struct
import subprocess

source = Path(__file__).resolve().parents[1] / "engine/d3d_bc.c"
text = source.read_text(encoding="utf8")
sdk = Path(os.environ.get("ANDROID_HOME", Path.home() / "AppData/Local/Android/Sdk"))
ndk = sorted(sdk.glob("ndk/*/shader-tools/windows-x86_64/glslc.exe"))
compiler = shutil.which("glslc") or (ndk[-1] if ndk else None)
if not compiler:
    raise SystemExit("Cần glslc trong PATH hoặc Android NDK")
validator = shutil.which("spirv-val", path=str(Path(compiler).parent)) or "spirv-val"

tables = []
for name, values in re.findall(r"static const u(?:16|32) (\w+)\[\d+\] = \{ (.*?) \};",
                               text.split("// ======== CPU")[0]):
    data = ",".join(v.strip() + "u" for v in values.split(","))
    tables.append(f"const uint {name}[] = uint[]({data});")
start = text.index("#version")
glsl = text[start:text.index("#endif", start)].replace("//TABLES", "\n".join(tables))
spv = subprocess.run([compiler, "--target-env=vulkan1.3", "-fshader-stage=compute", "-", "-o", "-"],
                     input=glsl.encode(), stdout=subprocess.PIPE, check=True).stdout
subprocess.run([validator, "--target-env", "vulkan1.3", "-"], input=spv, check=True)
words = struct.unpack(f"<{len(spv)//4}I", spv)
start = text.index("\n", text.index("static const u32 bc_code[]")) + 1
end = text.index("};", start)
body = "".join("    " + ",".join(map(hex, words[i:i+32])) + ",\n" for i in range(0, len(words), 32))
if text[start:end] != body:
    source.write_text(text[:start] + body + text[end:], encoding="utf8", newline="\n")
print(f"SPIR-V Vulkan 1.3 OK ({len(spv)} bytes)")
