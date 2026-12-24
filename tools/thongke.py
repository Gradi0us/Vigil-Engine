#!/usr/bin/env python3
"""Đo từng lớp tối ưu của Vigil Engine: tắt rồi bật, xen kẽ A B B A để trừ nhiễu, lấy trung vị và khoảng dao động.

  python3 tools/thongke.py [--may x64,arm64] [--vong 6] [--lop cpu.gop,mem.heap,tat-ca] [--out build] [--ra docs/THONG-KE-TOI-UU.md] [--giay 600]

  --may    x64: bản thông dịch chạy thẳng trên PC. arm64: bản dịch mã, qua qemu nếu máy này không phải ARM64
  --vong   số cặp tắt/bật cho mỗi bài
  --giay   hết chừng này giây thì thôi, bài chưa kịp đo để trống
Cần: make all arm64 guest vkguest. Bài đo riêng guest/do.c được tự dịch vào OUT/guest.
Bài nào báo dòng "kq" (kết quả tính toán) thì bản tắt và bản bật phải ra y hệt, lệch là in SAI KẾT QUẢ.
"""
import argparse, os, platform, re, shutil, statistics as st, subprocess, sys, tempfile, time

HERE = os.path.dirname(os.path.abspath(__file__)); ENGINE = os.path.join(HERE, '..', 'engine')
COUNT_C = r'''
// Đếm lệnh ARM64 đã chạy từ nhật ký của qemu (-d in_asm,exec,nochain): mỗi khối có bao nhiêu lệnh, và mỗi khối chạy mấy lần.
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
enum { N = 1 << 22 };
static struct { unsigned long pc; unsigned n; } *t;
static unsigned *at(unsigned long pc) { unsigned h = (pc >> 2) * 2654435761u & (N - 1); while (t[h].pc && t[h].pc != pc) h = (h + 1) & (N - 1); t[h].pc = pc; return &t[h].n; }
int main(void) {
    static char s[4096]; unsigned long total = 0, pc = 0; unsigned n = 0; int in = 0; t = calloc(N, sizeof *t);
    while (fgets(s, sizeof s, stdin)) {
        if (!strncmp(s, "Trace ", 6)) { if (in && pc) *at(pc) = n; in = 0; char *p = strchr(s, '['); if (p && (p = strchr(p, '/'))) total += *at(strtoul(p + 1, 0, 16)); }
        else if (!strncmp(s, "IN:", 3)) { if (in && pc) *at(pc) = n; in = 1; pc = 0; n = 0; }
        else if (in && !strncmp(s, "0x", 2)) { if (!pc) pc = strtoul(s, 0, 16); n++; }
    }
    printf("%lu\n", total); return 0;
}'''

# (lớp, bài đo, EXE, tham số, số đo, máy, phải đo trên điện thoại vì sao). Số đo: "do:tên" là dòng "do tên giá trị đơn vị" của EXE,
# "cpu" là giây CPU của tiến trình, "giay" là thời gian tường, "lenh" là số lệnh ARM64 đã chạy, "khung", "lech", "nop", "thap" lấy từ tóm tắt khung.
PH_CHIP = 'có: qemu không biết giá thật của lệnh trên chip'
PH_GPU = 'có: ở đây GPU giả bằng CPU, không có bộ nhớ ngăn (tile)'
CASES = [
    ('cpu.cache', 'mở chương trình lần thứ hai', 'crt.exe', [], 'lenh', 'arm64', 'nên: thời gian mở thật'),
    ('cpu.cache', 'mở chương trình lần thứ hai', 'crt.exe', [], 'cpu', 'arm64', 'nên: thời gian mở thật'),
    ('cpu.nong', 'tính toán nặng (cpu.exe)', 'cpu.exe', ['1'], 'cpu', 'arm64', PH_CHIP),
    ('cpu.rao', 'heap ở 4 luồng', 'do.exe', ['heap', '3000'], 'lenh', 'arm64', PH_CHIP),
    ('cpu.ve', 'chương trình C thường (crt.exe)', 'crt.exe', [], 'lenh', 'arm64', PH_CHIP),
    ('cpu.ve', 'tính toán nặng (cpu.exe)', 'cpu.exe', ['1'], 'cpu', 'arm64', PH_CHIP),
    ('cpu.gop', 'chương trình C thường (crt.exe)', 'crt.exe', [], 'lenh', 'arm64', PH_CHIP),
    ('cpu.gop', 'tính toán nặng (cpu.exe)', 'cpu.exe', ['1'], 'cpu', 'arm64', PH_CHIP),
    ('cpu.chep', 'vòng chép, xóa, so viết tay', 'do.exe', ['chep', '6'], 'lenh', 'arm64', PH_CHIP),
    ('cpu.chep', 'vòng chép, xóa, so viết tay', 'do.exe', ['chep', '100'], 'do:us_moi_vong', 'arm64', PH_CHIP),
    ('mem.heap', 'HeapAlloc ở 4 luồng', 'do.exe', ['heap', '40000'], 'do:ns_moi_lan', 'x64', 'nên: khóa đắt hơn trên chip nhiều cụm nhân'),
    ('mem.heap', 'HeapAlloc ở 4 luồng', 'do.exe', ['heap', '40000'], 'do:ns_moi_lan', 'arm64', 'nên: khóa đắt hơn trên chip nhiều cụm nhân'),
    ('mem.tranglon', 'tính toán nặng (cpu.exe)', 'cpu.exe', ['1'], 'cpu', 'arm64', 'có: qemu không có bảng tra địa chỉ thật'),
    ('mem.thang', 'khối xoay Direct3D 11', 'd3d11cube.exe', ['60'], 'cpu', 'x64', PH_GPU),
    ('io.thumuc', 'mở 2.000 lần tệp gõ sai hoa thường', 'do.exe', ['tep', '5'], 'do:us_moi_tep', 'x64', 'nên: bộ nhớ máy chậm hơn'),
    ('io.doctruoc', 'đọc tuần tự 32 MB', 'do.exe', ['doc', '32'], 'do:ms_moi_mb', 'x64', 'có: tệp vừa ghi nằm sẵn trong RAM, không thấy được độ trễ của bộ nhớ máy'),
    ('gpu.gop', 'khối xoay Direct3D 11', 'd3d11cube.exe', ['60'], 'cpu', 'x64', PH_GPU),
    ('gpu.nap', 'khối xoay Direct3D 11', 'd3d11cube.exe', ['60'], 'cpu', 'x64', PH_GPU),
    ('gpu.rao', 'khối xoay Direct3D 12', 'd3d12cube.exe', ['60'], 'cpu', 'x64', PH_GPU),
    ('gpu.nen', 'khối xoay Direct3D 11', 'd3d11cube.exe', ['60'], 'cpu', 'x64', PH_GPU),
    ('gpu.dungnen', 'khối xoay Direct3D 11, mở lạnh', 'd3d11cube.exe', ['10'], 'giay', 'x64', PH_GPU),
    ('gpu.cache', 'khối xoay Direct3D 11, mở lần hai', 'd3d11cube.exe', ['3'], 'giay', 'x64', PH_GPU),
    ('gpu.luong', 'khối xoay Direct3D 11', 'd3d11cube.exe', ['60'], 'cpu', 'x64', PH_GPU),
    ('gpu.shader', 'khối xoay Direct3D 11', 'd3d11cube.exe', ['60'], 'cpu', 'x64', PH_GPU),
    ('gpu.trung', 'khối xoay Direct3D 9', 'd3d9cube.exe', ['60'], 'cpu', 'x64', PH_GPU),
    ('nhip.deu', 'khối xoay Direct3D 11, hai khung liền nhau lệch', 'd3d11cube.exe', ['120'], 'lech', 'x64', 'có: cần màn hình thật'),
    ('nhip.dem', 'khối xoay Direct3D 12', 'd3d12cube.exe', ['120'], 'khung', 'x64', PH_GPU),
    ('nhip.ngu', '8 luồng việc trên 4 nhân: CPU đốt mỗi khung', 'do.exe', ['quay', '60'], 'do:cpu', 'x64', 'nên: điện và nhiệt chỉ đo được trên máy thật'),
    ('nhip.ngu', '8 luồng việc trên 4 nhân: độ dài khung', 'do.exe', ['quay', '60'], 'do:khung', 'x64', 'nên'),
    ('nhip.ngu', '8 luồng việc trên 4 nhân: việc xong rồi luồng chính biết sau', 'do.exe', ['quay', '60'], 'do:chinh_tre_giua', 'x64', 'nên'),
    ('nhip.ngu', 'hỏi một tín hiệu liên tục: CPU đốt mỗi lượt chờ 3 ms', 'do.exe', ['cho', '60'], 'do:cpu', 'x64', 'nên'),
    ('nhip.ngu', 'hỏi một tín hiệu liên tục: độ trễ thức dậy', 'do.exe', ['cho', '60'], 'do:tre_giua', 'x64', 'nên'),
    ('nhip.ngu', 'quay vòng hỏi giờ 2 ms: CPU đốt', 'do.exe', ['cho', '60'], 'do:gio_cpu', 'x64', 'nên'),
    ('nhip.ngu', 'quay vòng hỏi giờ 2 ms: lố mốc', 'do.exe', ['cho', '60'], 'do:gio_lo_giua', 'x64', 'nên'),
    ('nhip.nhan', None, None, None, None, None, 'có: máy này mọi nhân như nhau'),
    ('nhip.nop', 'khối xoay Direct3D 11, số lần nộp mỗi khung', 'd3d11cube.exe', ['60'], 'nop', 'x64', PH_GPU),
    ('nhip.tuchon', None, None, None, None, None, 'có: xem tests/nhac_thu.c cho phần mô phỏng'),
    ('tat-ca', 'tính toán nặng (cpu.exe)', 'cpu.exe', ['1'], 'cpu', 'arm64', PH_CHIP),
    ('tat-ca', 'chương trình C thường, mở lần hai', 'crt.exe', [], 'lenh', 'arm64', PH_CHIP),
    ('tat-ca', 'HeapAlloc ở 4 luồng', 'do.exe', ['heap', '40000'], 'do:ns_moi_lan', 'x64', 'nên'),
    ('tat-ca', 'mở 2.000 lần tệp gõ sai hoa thường', 'do.exe', ['tep', '5'], 'do:us_moi_tep', 'x64', 'nên'),
    ('tat-ca', '8 luồng việc trên 4 nhân: CPU đốt mỗi khung', 'do.exe', ['quay', '60'], 'do:cpu', 'x64', 'nên'),
    ('tat-ca', 'cửa sổ vẽ bằng CPU (khoi.exe)', 'khoi.exe', ['60'], 'cpu', 'x64', 'nên'),
    ('tat-ca', 'khối xoay Direct3D 9', 'd3d9cube.exe', ['60'], 'cpu', 'x64', PH_GPU),
    ('tat-ca', 'khối xoay Direct3D 11', 'd3d11cube.exe', ['60'], 'cpu', 'x64', PH_GPU),
    ('tat-ca', 'khối xoay Direct3D 12', 'd3d12cube.exe', ['60'], 'cpu', 'x64', PH_GPU),
]
UNIT = {'cpu': 's CPU', 'giay': 's', 'lenh': 'triệu lệnh', 'khung': 'ms', 'lech': 'ms', 'nop': 'lần', 'thap': 'FPS'}
COLD = {'gpu.dungnen'}                   # mỗi lần chạy là một thư mục mới
VK = '/usr/share/vulkan/icd.d/lvp_icd.json'


def knobs():
    """Tên, mặc định, việc làm của từng công tắc, đọc thẳng từ toi_uu.h"""
    src = open(os.path.join(ENGINE, 'toi_uu.h'), encoding='utf-8').read()
    return [(n, d == '1', w) for n, d, w in re.findall(r'X\([A-Z_0-9]+,\s*"([^"]+)",\s*(\d),\s*\d,\s*"([^"]*)"\)', src)]


class Lab:
    def __init__(self, out):
        self.out = out; self.tmp = tempfile.mkdtemp(prefix='thongke-'); self.native = platform.machine() == 'aarch64'; self.last = ''
        if not os.path.exists(os.path.join(out, 'guest', 'do.exe')) or os.path.getmtime(os.path.join(out, 'guest', 'do.exe')) < os.path.getmtime(os.path.join(ENGINE, 'guest', 'do.c')):
            os.makedirs(os.path.join(out, 'guest'), exist_ok=True)
            subprocess.check_call(['x86_64-w64-mingw32-gcc', '-O2', '-static', '-s', '-o', os.path.join(out, 'guest', 'do.exe'), os.path.join(ENGINE, 'guest', 'do.c'), '-lwinmm'])
        self.counter = os.path.join(self.tmp, 'dem')
        subprocess.run(['cc', '-O2', '-x', 'c', '-', '-o', self.counter], input=COUNT_C.encode(), check=True)

    def run(self, machine, exe, args, opt, root, metric):
        """Chạy một lần. Trả về (số đo hoặc None, dòng kết quả, số lần từng lớp được dùng)"""
        vk = exe.startswith('d3d')
        cmd = [os.path.join(self.out, 'vigil-run' if machine == 'x64' or self.native else 'vigil-run-arm64')]
        count = metric == 'lenh'
        if machine == 'arm64' and not self.native: cmd = ['qemu-aarch64', '-cpu', 'max'] + ([] if vk else ['-L', '/usr/aarch64-linux-gnu']) + (['-d', 'in_asm,exec,nochain', '-D', '/dev/fd/3'] if count else []) + cmd
        elif count: self.last = 'đếm lệnh cần qemu'; return None, '', {}
        cmd += [os.path.join(self.out, 'guest', exe)] + args
        env = dict(os.environ, VIGIL_ROOT=root, VIGIL_OPT=opt, VIGIL_STATS='1'); env.pop('VIGIL_OPT_FILE', None)
        if vk and os.path.exists(VK): env['VK_DRIVER_FILES'] = VK
        o, e = os.path.join(self.tmp, 'o'), os.path.join(self.tmp, 'e'); insns = None
        with open(o, 'wb') as fo, open(e, 'wb') as fe:
            t = time.monotonic()
            if count:
                r, w = os.pipe()
                c = subprocess.Popen([self.counter], stdin=r, stdout=subprocess.PIPE); os.close(r)
                p = subprocess.Popen(['sh', '-c', 'exec "$@" 3>&%d' % w, 'sh'] + cmd, stdin=subprocess.DEVNULL, stdout=fo, stderr=fe, env=env, pass_fds=(w,)); os.close(w)
            else: p = subprocess.Popen(cmd, stdin=subprocess.DEVNULL, stdout=fo, stderr=fe, env=env)
            stop = time.monotonic() + (240 if count else 90); done = False
            while time.monotonic() < stop:
                pid, status, ru = os.wait4(p.pid, os.WNOHANG)
                if pid: done = True; break
                time.sleep(.002)
            if not done: p.kill(); _, status, ru = os.wait4(p.pid, 0)
            p.returncode = status; wall = time.monotonic() - t
            if count: insns = int(c.communicate()[0] or 0) / 1e6
        text = open(o, errors='replace').read().replace('\r', ''); err = open(e, errors='replace').read()
        if not done or status: self.last = 'hết giờ' if not done else 'thoát với mã %d' % (os.waitstatus_to_exitcode(status)); return None, '', {}
        used = {m[1]: int(m[2]) for m in re.finditer(r'^([a-z]+\.[a-z0-9]+)\s+(?:bật|tắt)\s+(\d+)', err, re.M)}
        kq = '\n'.join(l for l in text.splitlines() if l.startswith('kq'))
        if exe in ('cpu.exe', 'crt.exe'): kq = text
        v = None
        if metric == 'cpu': v = ru.ru_utime + ru.ru_stime
        elif metric == 'giay': v = wall
        elif metric == 'lenh': v = insns
        elif metric.startswith('do:'):
            m = re.search(r'^do %s ([\d.]+) (\S+)' % metric[3:], text, re.M); v = float(m[1]) if m else None
            if m: UNIT[metric] = m[2].replace('us', 'µs')
        else:
            m = re.search({'khung': r'khung ([\d.]+) ms', 'lech': r'lệch ([\d.]+) ms', 'nop': r'nộp lệnh ([\d.]+)', 'thap': r'([\d.]+) FPS ở 1%'}[metric], err); v = float(m[1]) if m else None
            if not m: self.last = 'chưa có tóm tắt khung'
        return v, kq, used


def fmt(v): return ('%.0f' if v >= 100 else '%.2f' if v >= 1 else '%.3f').__mod__(v).replace('.', ',')


def spread(x):
    x = sorted(x); return x[len(x) // 4], x[-1 - len(x) // 4]


def measure(lab, case, defaults, rounds, deadline):
    name, what, exe, args, metric, machine, _ = case
    off, on = ('tat', 'bat;nhip.tuchon=0') if name == 'tat-ca' else (name + '=0', name + '=1') # các lớp khác để đúng mặc định
    if not os.path.exists(os.path.join(lab.out, 'guest', exe)): return 'chưa có ' + exe
    roots = [tempfile.mkdtemp(dir=lab.tmp) for _ in (0, 1)]
    if name not in COLD:                 # chạy nháp: kho trên đĩa đã có sẵn ở cả hai bên, nên đây là "lần mở thứ hai"
        for k, opt in enumerate((off, on)):
            if lab.run(machine, exe, args, opt, roots[k], 'cpu')[0] is None: return 'chạy hỏng khi %s (%s)' % ('bật' if k else 'tắt', lab.last)
    val = ([], []); res = [None, None]; hits = 0
    if metric == 'lenh': rounds = min(rounds, 2) # số lệnh gần như không dao động
    for r in range(rounds):
        for k in ((0, 1) if r % 2 == 0 else (1, 0)):
            if name in COLD: shutil.rmtree(roots[k], True); os.mkdir(roots[k])
            v, kq, used = lab.run(machine, exe, args, (off, on)[k], roots[k], metric)
            if v is None: return 'chạy hỏng khi %s (%s)' % ('bật' if k else 'tắt', lab.last)
            val[k].append(v); res[k] = kq
            if k: hits = used.get(name, 0) if name != 'tat-ca' else sum(used.values())
        if time.monotonic() > deadline and len(val[0]) >= 2: break
    if res[0] != res[1]: return 'SAI KẾT QUẢ: bản bật khác bản tắt'
    a, b = st.median(val[0]), st.median(val[1])
    pair = [100 * (y / x - 1) for x, y in zip(*val) if x > 0]
    diff = 100 * (b / a - 1) if a else 0; lo, hi = min(pair or [0]), max(pair or [0])
    same = sum((p > 0) == (diff > 0) for p in pair)
    if metric == 'lenh': trust = 'chắc (đếm lệnh, không phụ thuộc máy bận)'
    elif len(pair) >= 4 and same == len(pair): trust = 'chắc (%d/%d cặp cùng chiều)' % (same, len(pair))
    elif len(pair) >= 4 and same >= .8 * len(pair) and abs(diff) > 3: trust = 'khá (%d/%d cặp cùng chiều)' % (same, len(pair))
    elif len(pair) < 4 and same == len(pair) and abs(diff) > 3: trust = 'mới %d cặp, đều cùng chiều' % len(pair)
    else: trust = 'nhiễu, chưa kết luận (%d/%d)' % (same, len(pair))
    return dict(a=a, b=b, sa=spread(val[0]), sb=spread(val[1]), diff=diff, lo=lo, hi=hi, trust=trust, hits=hits, unit=UNIT.get(metric, ''), n=len(pair))


def main():
    p = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    p.add_argument('--may', default='x64,arm64'); p.add_argument('--vong', type=int, default=6); p.add_argument('--lop', default='')
    p.add_argument('--out', default=os.path.join(ENGINE, 'build')); p.add_argument('--ra', default=''); p.add_argument('--giay', type=float, default=1e9)
    a = p.parse_args(); a.out = os.path.abspath(a.out)
    K = knobs(); info = {n: (d, w) for n, d, w in K}; pick = set(filter(None, a.lop.split(','))); lab = Lab(a.out)
    start = time.monotonic(); deadline = start + a.giay; load = os.getloadavg()[0]
    missing = {c[0] for c in CASES} - set(info) - {'tat-ca'}
    if missing: sys.exit('bài đo có lớp lạ: ' + ', '.join(missing))
    rows = []; bad = 0
    order = CASES + [(n, None, None, None, None, None, 'chưa có bài đo') for n in info if n not in {c[0] for c in CASES}]
    for c in order:
        name, what, exe, args, metric, machine, phone = c
        if pick and name not in pick: continue
        d, w = info.get(name, (None, 'tắt hết so với bật hết'))
        head = ['tất cả' if name == 'tat-ca' else '`%s`' % name, w + ('' if d is None else ' (mặc định %s)' % ('bật' if d else 'tắt'))]
        if not what: rows.append(head + ['', '', '', '', '', '', phone]); continue
        where = '%s, %s' % (what, 'bản x64' if machine == 'x64' else 'bản ARM64' + ('' if lab.native else ' qua qemu'))
        if machine not in a.may.split(',') or time.monotonic() > deadline: rows.append(head + [where, '', '', '', 'chưa đo lượt này', '', phone]); continue
        r = measure(lab, c, info, a.vong, deadline)
        if isinstance(r, str):
            bad += r.startswith('SAI'); rows.append(head + [where, '', '', '', r, '', phone]); print('%-13s %s: %s' % (name, what, r), flush=True); continue
        cell = lambda v, s: '%s %s (%s đến %s)' % (fmt(v), r['unit'], fmt(s[0]), fmt(s[1]))
        rows.append(head + [where, cell(r['a'], r['sa']), cell(r['b'], r['sb']), '%+.1f%% (%+.0f đến %+.0f)'.__mod__((r['diff'], r['lo'], r['hi'])).replace('.', ','), r['trust'] if r['hits'] or name == 'tat-ca' else r['trust'] + '; bài này chưa dùng tới lớp', '{:,}'.format(r['hits']).replace(',', '.'), phone])
        print('%-13s %-62s tắt %10s  bật %10s %-10s %+6.1f%%  %s  dùng %d lần' % (name, where, fmt(r['a']), fmt(r['b']), r['unit'], r['diff'], r['trust'], r['hits']), flush=True)
    shutil.rmtree(lab.tmp, True)
    if a.ra:
        cpu = next((l.split(':', 1)[1].strip() for l in open('/proc/cpuinfo') if l.startswith('model name')), platform.machine())
        with open(a.ra, 'w', encoding='utf-8') as f:
            f.write('# Thống kê các lớp tối ưu của Vigil Engine\n\n')
            f.write('Bảng này do `tools/thongke.py` tự ghi, ngày %s. Muốn đo lại thì chạy lại lệnh đó.\n\n' % time.strftime('%d/%m/%Y %H:%M', time.localtime()))
            f.write('- **Máy đo:** %s, %d nhân, tải lúc bắt đầu %.1f và lúc xong %.1f. Bản ARM64 %s. GPU là bộ vẽ bằng CPU (lavapipe). **Không phải điện thoại.**\n' % (cpu, os.cpu_count(), load, os.getloadavg()[0], 'chạy thẳng' if lab.native else 'chạy qua qemu'))
            f.write('- **Cách đo:** mỗi bài chạy tắt rồi bật xen kẽ (A B B A), tối đa %d cặp. Số trong ô là trung vị, trong ngoặc là khoảng giữa của các lần đo. Các lớp khác để đúng mặc định.\n' % a.vong)
            f.write('- **Chênh âm là tốt:** ít thời gian, ít CPU hay ít lệnh hơn. Trong ngoặc là cặp thấp nhất và cao nhất.\n')
            f.write('- **"Nhiễu, chưa kết luận"** nghĩa là các cặp không cùng chiều, đừng đọc con số đó thành lãi hay lỗ. Ô trống là chưa đo, không phải bằng 0.\n\n')
            f.write('| Lớp | Việc nó làm | Bài đo | Tắt | Bật | Chênh | Độ tin | Số lần dùng tới | Phải đo trên điện thoại |\n|---|---|---|---|---|---|---|---|---|\n')
            for r in rows: f.write('| ' + ' | '.join(x.replace('|', '/') for x in r) + ' |\n')
    return bad


if __name__ == '__main__': sys.exit(main())
