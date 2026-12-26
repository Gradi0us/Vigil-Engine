#!/usr/bin/env python3
"""So các hàm `external` trong Engine.kt với bảng JNINativeMethod trong vigil_android.c, và hai hàm C gọi ngược sang Kotlin."""
import os, re, sys
H = os.path.dirname(os.path.abspath(__file__))
kt = open(H + "/app/src/main/kotlin/com/vigil/engine/Engine.kt", encoding="utf-8").read(); c = open(H + "/vigil_android.c", encoding="utf-8").read()
TYPES = {"Int": "I", "Long": "J", "Boolean": "Z", "Float": "F", "Double": "D", "String": "Ljava/lang/String;", "Array<String>": "[Ljava/lang/String;", "ByteArray": "[B", "IntArray": "[I", "FloatArray": "[F", "Surface": "Landroid/view/Surface;", "": "V"}
CT = {"I": "jint", "J": "jlong", "Z": "jboolean", "F": "jfloat", "D": "jdouble", "Ljava/lang/String;": "jstring", "[Ljava/lang/String;": "jobjectArray", "[B": "jbyteArray", "[I": "jintArray", "[F": "jfloatArray", "Landroid/view/Surface;": "jobject", "V": "void"}
TYPES["DoubleArray"] = "[D"
CT["[D"] = "jdoubleArray"
def sig(args, ret): return "(" + "".join(TYPES[a.split(":")[1].strip().rstrip("?")] for a in args.split(",") if a.strip()) + ")" + TYPES[(ret or "").strip().rstrip("?")]
def split(s): return re.findall(r"\[*(?:L[^;]+;|[A-Z])", s)
bad = 0
want = {m[1]: sig(m[2], m[3]) for m in re.finditer(r"@JvmStatic external fun (\w+)\(([^)]*)\)(?::\s*([\w<>?]+))?", kt)}
table = c[c.index("JNINativeMethod fn[]"):]; table = table[:table.index("};")]
have = {m[1]: (m[2], m[3]) for m in re.finditer(r'\{ "(\w+)", "([^"]+)", \(void \*\)(\w+) \}', table)}
if len(re.findall(r"external fun", kt)) != len(want): print("có hàm external không đọc được"); bad += 1
for n in sorted(want.keys() | have.keys()):
    if n not in have: print(f"thiếu trong C: {n} {want[n]}"); bad += 1; continue
    if n not in want: print(f"thừa trong C: {n}"); bad += 1; continue
    if want[n] != have[n][0]: print(f"khác kiểu: {n} Kotlin {want[n]}, C {have[n][0]}"); bad += 1; continue
    a, r = re.fullmatch(r"\((.*)\)(.+)", want[n]).groups()
    d = re.search(r"static (\w+) " + have[n][1] + r"\(JNIEnv \*\w+, jclass \w+((?:, \w+ \w+)*)\)", c)
    if not d: print(f"không thấy {have[n][1]} đúng khuôn"); bad += 1; continue
    got = [x.split()[0] for x in d[2].split(",") if x.strip()]
    if d[1] != CT[r] or got != [CT[x] for x in split(a)]: print(f"{have[n][1]}: hàm C là {d[1]}({', '.join(got)}), chữ ký là {want[n]}"); bad += 1
for m in re.finditer(r'GetStaticMethodID\(e, k, "(\w+)", "([^"]+)"\)', c):
    k = re.search(r"@JvmStatic (?:private )?fun " + m[1] + r"\(([^)]*)\)", kt)
    if not k or sig(k[1], "") != m[2]: print(f"hàm gọi ngược {m[1]} {m[2]} không khớp"); bad += 1
pk = re.search(r'FindClass\(e, "([\w/]+)"\)', c)[1]
if pk != re.search(r"package ([\w.]+)", kt)[1].replace(".", "/") + "/Engine": print("tên lớp khác nhau: " + pk); bad += 1
print(f"{len(want)} hàm JNI, {bad} chỗ lệch")
sys.exit(bad != 0)
