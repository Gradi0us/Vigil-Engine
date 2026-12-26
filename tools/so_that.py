"""So engine với Windows thật, từng dòng một.

guest/that.c in sự thật (giá trị trả về, mã lỗi, đầu ra), không tự chấm. Đáp án là bản ghi chạy trên Windows thật.

  python tools/so_that.py ghi  that.exe engine/tests/that/windows.txt     chạy trên Windows, ghi đáp án
  python tools/so_that.py so   engine/tests/that/windows.txt engine.txt [engine/tests/that/biet.txt [trần]]

biet.txt: các dòng lệch đã biết, mỗi dòng là phần trước dấu = hoặc dấu :. Nhiều lệch hơn trần (mặc định 0) thì mã thoát 1; sửa bớt được thì hạ trần.
"""
import difflib, os, re, subprocess, sys
sys.stdout.reconfigure(encoding="utf-8")
PARTS = "handles sync threads memory files modules registry text window gdi net native".split()

def read(path):
    return [l.rstrip("\r\n") for l in open(path, encoding="utf-8", errors="replace")]

def record(exe, out):
    lines = []
    for p in PARTS:  # mỗi nhóm một tiến trình: nhóm này sập thì nhóm kia vẫn có đáp án
        r = subprocess.run([os.path.abspath(exe), p], stdin=subprocess.DEVNULL, stdout=subprocess.PIPE, timeout=60)
        lines += r.stdout.decode("utf-8", "replace").splitlines()
        if r.returncode: lines.append(f"[{p} thoát với mã {r.returncode & 0xffffffff:#x}]")
    text = "\n".join(l.rstrip() for l in lines) + "\n"
    bad = [v for v in (os.environ.get("USERNAME"), os.environ.get("COMPUTERNAME")) if v and v.lower() in text.lower()]
    if bad: sys.exit("đáp án có tên người dùng hay tên máy, không ghi")
    os.makedirs(os.path.dirname(os.path.abspath(out)), exist_ok=True)
    open(out, "w", encoding="utf-8", newline="\n").write(text)
    print(f"{len(lines)} dòng")

def same(w, g):  # hàm xong việc mà có đặt lại mã lỗi 0 hay không thì chương trình không dựa vào
    return re.sub(r" \| (0|-)(?= \||$)", " | -", w) == re.sub(r" \| (0|-)(?= \||$)", " | -", g)

def key(line):
    return re.split(r" = | :", line, maxsplit=1)[0]

def compare(want, got, known=None, most=0):
    a, b = read(want), read(got); known = {l for l in read(known) if l and l[0] != "#"} if known else set()
    new = old = 0
    for op, i, j, k, l in difflib.SequenceMatcher(None, a, b, autojunk=False).get_opcodes():
        if op == "equal": continue
        for n in range(max(j - i, l - k)):
            w = a[i + n] if i + n < j else "(không có dòng này)"; g = b[k + n] if k + n < l else "(không có dòng này)"
            if same(w, g): continue
            name = key(w if i + n < j else g)
            if name in known: old += 1; continue
            new += 1; print(f"Windows: {w}\nengine : {g}\n")
    print(f"{len(a)} dòng đáp án, {old} lệch đã biết, {new} lệch mới"); return 1 if new > int(most) else 0

if len(sys.argv) >= 4 and sys.argv[1] == "ghi": record(sys.argv[2], sys.argv[3])
elif len(sys.argv) >= 4 and sys.argv[1] == "so": sys.exit(compare(*sys.argv[2:6]))
else: sys.exit(__doc__)
