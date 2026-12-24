#!/usr/bin/env python3
"""Mô hình khung hình CPU và GPU chờ nhau, khớp với số đo trên máy ngày 24/12/2026.

  python3 sim/khung.py khop      tìm lại bộ tham số khớp năm số đo
  python3 sim/khung.py don       thử từng đòn một, rồi ghép
  python3 sim/khung.py nhac      để nhạc trưởng (core/nhip.c) tự chọn công tắc trong mô hình
"""
import ctypes, os, random, subprocess, sys, tempfile
from multiprocessing import Pool
HERE = os.path.dirname(os.path.abspath(__file__))
sys.path[:0] = [os.path.join(HERE, '..', 'tests'), os.path.join(HERE, '..', 'tools')]
from test_duonggang import game, MAIN, IRQ

# Số đo dùng để khớp: khung 39,4 ms; GPU bận 86,8%; luồng chính ngủ chờ GPU 4,5 ms; GPU trống vì CPU chưa nộp
# khoảng 3 ms; bớt 10% chu kỳ luồng chính cho +2 tới +4% FPS.
FIT = dict(gate=1, main=28., phase=6.2, gpu=34.2, bub=.2)


def stats(params, scale=None, seeds=range(1, 9), frames=500):
    out = []
    for sd in seeds:
        tr, end, n, t = game(sd, scale=scale, frames=frames, **params)
        ends = [g[1] for g in tr.gpu][8::9]
        d = sorted(b - a for a, b in zip(ends, ends[1:]))
        starve = sum(max(0, tr.submits[g[3]][0] - p[1]) for p, g in zip(tr.gpu, tr.gpu[1:]))
        out.append((t / n, sum(g[1] - g[0] for g in tr.gpu) / t,
                    sum(b - a for a, b, s, w in tr.threads[MAIN] if s == 'S' and w == IRQ) / n, d[int(.95 * len(d))], starve / n))
    return [sum(x) / len(x) for x in zip(*out)]


def fit_one(a):
    p = dict(gate=a[0], main=a[1], gpu=a[2], bub=a[3])
    s, c = stats(p, None, [5], 300), stats(p, dict(main=.9), [5], 300)
    cpu = 100 * (s[0] / c[0] - 1)
    e = ((s[0] - 39.4) / .6) ** 2 + ((s[1] - .868) / .015) ** 2 + (s[2] - 4.5) ** 2 + ((s[4] - 3) / 1.5) ** 2 + (cpu - 3) ** 2
    return e, a, s, cpu


def khop():
    grid = [(g, m, u, b) for g in range(9) for m in (24, 26, 28, 30) for u in (32.5, 33.3, 34.2) for b in (.05, .2, .35, .5)]
    with Pool() as p:
        for e, a, s, cpu in sorted(p.map(fit_one, grid, 8))[:6]:
            print('chờ trước đoạn %d, luồng chính %d ms, GPU %.1f ms, bọt %.2f: khung %.1f, GPU %.0f%%, ngủ %.1f, đói %.1f, CPU -10%% cho %+.1f%% | lệch %.1f' % (*a, s[0], 100 * s[1], s[2], s[4], cpu, e))


CASES = [('nền', 1, {}), ('kiểm: CPU chậm 8% như lúc nóng (đo thật -4%)', 1, dict(main=1.08, worker=1.08)),
         ('A thêm một khung đệm', 2, {}), ('B GPU trống giữa hai việc còn 1/3', 1, dict(bubble=.33)), ('C GPU -5%', 1, dict(gpu=.95)),
         ('D pha việc -12%', 1, dict(worker=.88)), ('E báo GPU xong nhanh hơn 0,2 ms', 1, dict(irq=.33)), ('F luồng chính -5%', 1, dict(main=.95)),
         ('B + C', 1, dict(bubble=.33, gpu=.95)), ('B + C + D + F', 1, dict(bubble=.33, gpu=.95, worker=.88, main=.95)),
         ('A + B + C', 2, dict(bubble=.33, gpu=.95)), ('A + D + F', 2, dict(worker=.88, main=.95)),
         ('A + B + C + D + F', 2, dict(bubble=.33, gpu=.95, worker=.88, main=.95)),
         ('A + B + C + D + F, mỗi thứ nửa mức', 2, dict(bubble=.67, gpu=.975, worker=.94, main=.975))]


def case(c): return stats(dict(FIT, depth=c[1]), c[2])


def don():
    with Pool() as p: R = p.map(case, CASES, 1)
    for c, r in zip(CASES, R):
        print('%-46s FPS %5.1f (%+5.1f%%)  GPU %3.0f%%  luồng chính ngủ %4.1f  p95 %4.1f ms' % (c[0], 1000 / r[0], 100 * (R[0][0] / r[0] - 1), 100 * r[1], r[2], r[3]))


class Live:
    """Cùng mô hình, chạy từng khung một để công tắc đổi được giữa chừng."""

    def __init__(self, seed):
        self.r = random.Random(seed); self.t = self.gf = self.pf = 0.; self.done = [0.]; self.scene = 1.

    def step(self, depth, main, worker, bubble, gpu):
        r = self.r; self.scene = 1 + .995 * (self.scene - 1) + r.gauss(0, .003); sc = self.scene
        ln = lambda m: m * sc * r.lognormvariate(-.06, .35)
        for i in range(9):
            if i == FIT['gate']:
                self.t = max(self.t, (self.done[-depth] if len(self.done) >= depth else 0) + .3)
            self.t += ln(FIT['main'] / 9) * main + .13 + ln(FIT['phase'] / 9) * worker
            self.pf = max(self.t, self.pf) + .35
            s = max(self.pf, self.gf) + (FIT['bub'] * bubble if self.gf >= self.pf else .2)
            self.gf = s + ln(FIT['gpu'] / 9) * gpu
        prev = self.done[-1]; self.done.append(self.gf); return self.gf - prev


KNOBS = [('thêm một khung đệm', dict(depth=2)), ('nới rào chắn (bọt còn 1/3)', dict(bubble=.33)), ('ảnh nén (GPU -5%)', dict(gpu=.95)),
         ('luồng chờ nhường nhân (pha -12%)', dict(worker=.88)), ('công tắc vô dụng', {}), ('quay chờ lâu hơn (luồng chính +4%)', dict(main=1.04))]


def nhac(runs=60):
    so = os.path.join(tempfile.mkdtemp(), 'nhip.so')
    subprocess.check_call(['cc', '-O2', '-shared', '-fPIC', '-I' + os.path.join(HERE, '..', 'core'), os.path.join(HERE, '..', 'core', 'nhip.c'), '-lm', '-o', so])
    lib = ctypes.CDLL(so)
    class Cfg(ctypes.Structure): _fields_ = [(n, ctypes.c_int) for n in ('block', 'settle', 'min_rounds', 'max_rounds')] + [(n, ctypes.c_double) for n in ('min_gain', 't_keep', 'guard')]
    lib.nt_defaults.restype = Cfg; lib.nt_init.argtypes = [ctypes.c_void_p, ctypes.c_int, Cfg]
    lib.nt_frame.argtypes = [ctypes.c_void_p, ctypes.c_double]; lib.nt_frame.restype = ctypes.c_uint32
    lib.nt_done.argtypes = [ctypes.c_void_p]; lib.nt_done.restype = ctypes.c_bool
    kept = [0] * len(KNOBS); total = 0; fps0 = fps1 = 0.
    for seed in range(runs):
        buf = ctypes.create_string_buffer(4096); lib.nt_init(buf, len(KNOBS), lib.nt_defaults()); m = Live(seed); on = 0
        def params(on):
            p = dict(depth=1, main=1., worker=1., bubble=1., gpu=1.)
            for i, (_, d) in enumerate(KNOBS):
                if on >> i & 1: p.update(d)
            return p
        base = [m.step(**params(0)) for _ in range(1500)][100:]
        while not lib.nt_done(buf): on = lib.nt_frame(buf, m.step(**params(on))); total += 1
        after = [m.step(**params(on)) for _ in range(1500)][100:]
        fps0 += 1000 * len(base) / sum(base); fps1 += 1000 * len(after) / sum(after)
        for i in range(len(KNOBS)): kept[i] += on >> i & 1
    for (n, _), k in zip(KNOBS, kept): print('  %-38s giữ lại %3.0f%% số lần chơi' % (n, 100 * k / runs))
    print('  FPS trước %.1f, sau khi tự chọn xong %.1f; thời gian dò trung bình %.0f giây' % (fps0 / runs, fps1 / runs, total / runs / (fps0 / runs)))


if __name__ == '__main__':
    f = dict(khop=khop, don=don, nhac=nhac).get(sys.argv[1] if len(sys.argv) > 1 else '')
    sys.exit(__doc__) if not f else f()
