# Viết các DLL đã dựng thành một tệp C: thanh_c.py ra.c msvcp140.dll concrt140.dll
import os, struct, sys
out, files = sys.argv[1], [f for f in sys.argv[2:] if os.path.exists(f)]
with open(out, "w") as o:
    o.write("// Máy sinh từ guest/msvc/*140.cpp bằng guest/msvc/dung.sh, đừng sửa tay: ảnh PE x64 của các DLL C++ mà engine tự viết.\n#include \"vg.h\"\n#include <string.h>\nconst u8 *pe_nhung(const char *bare, u32 *size);\n")
    rows = []
    for f in files:
        b = open(f, "rb").read(); n = len(b); b += b"\0" * (-n % 8); name = os.path.basename(f)[:-4]
        o.write("static const u64 pe_%s[] = {\n" % name)
        w = struct.unpack("<%dQ" % (len(b) // 8), b)
        for i in range(0, len(w), 12): o.write(",".join("0x%x" % v if v > 9 else str(v) for v in w[i:i + 12]) + ",\n")
        o.write("};\n"); rows.append('    if (!strcmp(bare, "%s")%s) { *size = %d; return (const u8 *)pe_%s; }\n' % (name, ' || !strcmp(bare, "vgcpp140")' if name == "msvcp140" else "", n, name))
    o.write("// pe.c hỏi khi nạp DLL tích hợp: có ảnh thì nạp như tệp thật\nconst u8 *pe_nhung(const char *bare, u32 *size) {\n" + "".join(rows) + "    return NULL;\n}\n")
