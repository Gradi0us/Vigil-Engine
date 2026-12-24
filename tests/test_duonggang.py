#!/usr/bin/env python3
"""Kiểm lõi đường găng bằng khung hình giả lập, nơi biết trước đáp án.

Phép kiểm mạnh nhất: bớt 2% của từng thành phần rồi chạy lại mô hình. Mức khung ngắn đi phải khớp phần
thành phần đó chiếm trên đường găng."""
import os, random, sys
sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', 'tools'))
from duonggang import Trace, walk, sleeps, RUN, READY, SLEEP

MAIN, WORK, PRISM, IRQ = 1, 2, 3, 99


def game(seed, frames=400, scale=None, main=27.8, phase=6.2, gpu=34.2, bub=.5, gate=0, subs=9, depth=1, first=1.):
    """Luồng chính làm việc, giao pha cho luồng phụ rồi ngủ chờ, nộp GPU qua Prism. Trước đoạn `gate` nó chờ GPU xong khung thứ `depth` về trước. `first` kéo giãn đoạn CPU đầu tiên sau lúc chờ."""
    x = dict(main=1, worker=1, gpu=1, bubble=1, prism=1, wake=1, irq=1); x.update(scale or {})
    r = random.Random(seed); ln = lambda m: m * r.lognormvariate(-.06, .35)
    t, gf, done = 0., 0., [0.] * depth
    th = {MAIN: [], WORK: [], PRISM: []}; gs = []; sub = {}; src = {}; pf = 0.; wf = 0.; n = 0
    def put(k, a, b, s, w=None):
        if b > a: th[k].append((a, b, s, w))
    for f in range(frames):
        for i in range(subs):
            m, p, g, pr = ln(main / subs) * x['main'] * (first if i == gate else 1), ln(phase / subs) * x['worker'], ln(gpu / subs) * x['gpu'], .35 * x['prism']
            if i == gate and f and done[f] + .3 * x['irq'] > t:
                w = done[f] + .3 * x['irq']; put(MAIN, t, w, SLEEP, IRQ); t = w
            put(MAIN, t, t + m, RUN); t += m
            put(WORK, wf, t, SLEEP, MAIN); ws = t + .08 * x['wake']; put(WORK, t, ws, READY); put(WORK, ws, ws + p, RUN); wf = ws + p
            put(MAIN, t, wf, SLEEP, WORK); put(MAIN, wf, wf + .05 * x['wake'], READY); t = wf + .05 * x['wake']
            a = max(t, pf); put(PRISM, pf, a, SLEEP, MAIN); put(PRISM, a, a + pr, RUN); pf = a + pr
            n += 1; sub[n] = (pf, PRISM); s = max(pf, gf) + (bub * x['bubble'] if gf >= pf else .2)
            gs.append((s, s + g, 'main', n)); gf = s + g
        done.append(gf)
    end = min(t, gf)
    return Trace(th, gs, sub, MAIN, PRISM, src, [IRQ]), end, frames, t


def total(tr, end): return walk(tr, 0, end)[0]


def main():
    bad = 0
    def check(ok, text):
        nonlocal bad
        bad += not ok; print(('đạt   ' if ok else 'HỎNG  ') + text)
    for label, k in (('GPU giữ nhịp', dict()), ('CPU giữ nhịp', dict(gpu=20.)), ('xen kẽ', dict(gate=5, gpu=31.)), ('xen kẽ, GPU nhẹ', dict(gate=8, gpu=24.))):
        tr, end, n, t = game(3, **k); p = total(tr, end)
        check(abs(sum(p.values()) - end) < 1e-6 * end, f'{label}: tổng các mục bằng thời gian đo ({sum(p.values()):.3f} / {end:.3f})')
        groups = dict(main=['luồng chính chạy'], worker=['luồng khác chạy'], gpu=['GPU vẽ'], bubble=['GPU trống giữa hai việc'])
        for comp, names in groups.items():
            share = sum(p[x] for x in names) / end
            moved = 1 - game(3, scale={comp: .98}, **k)[3] / t
            check(abs(moved - .02 * share) < .0025, f'{label}: bớt 2% {comp:7s} khung ngắn {100*moved:5.2f}%, đường găng đoán {2*share:5.2f}%')
        print('      ' + ', '.join(f'{a} {100*b/end:.0f}%' for a, b in p.most_common(5)))
    tr, end, n, t = game(3, gate=1); w = sleeps(tr, MAIN, 0)
    truth = sum(b - a for a, b, s, k in tr.threads[MAIN] if s == SLEEP and k == IRQ)
    check(abs(w[IRQ][0] - truth) < 1e-6 and w[IRQ][1] <= n, 'tách đúng phần ngủ chờ GPU và phần ngủ chờ luồng phụ')
    print('HỎNG %d phép kiểm' % bad if bad else 'Tất cả đạt'); return bad


if __name__ == '__main__': sys.exit(main())
