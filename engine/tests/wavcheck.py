#!/usr/bin/env python3
"""Đo tệp WAV mà engine ghi khi chạy snd.exe với VIGIL_WAV. Dùng: wavcheck.py tep.wav ket-qua-snd.txt
Mỗi dòng "đoạn TÊN Hz TRÁI PHẢI" ứng với một quãng có tiếng, cách nhau ít nhất 120 ms im lặng."""
import math, struct, sys, wave

def fit(x, hz, rate):  # biên độ sin tần số hz và phần dư, bình phương tối thiểu
    ss = cc = sc = xs = xc = xx = 0.0
    for i, v in enumerate(x):
        a = 2 * math.pi * hz * i / rate; s, c = math.sin(a), math.cos(a)
        ss += s * s; cc += c * c; sc += s * c; xs += v * s; xc += v * c; xx += v * v
    d = ss * cc - sc * sc; a = (xs * cc - xc * sc) / d; b = (xc * ss - xs * sc) / d
    rest = max(xx - a * xs - b * xc, 1e-12)
    return math.hypot(a, b), 10 * math.log10(rest / max(xx, 1e-12))

def main():
    w = wave.open(sys.argv[1]); rate, n = w.getframerate(), w.getnframes()
    assert (w.getnchannels(), w.getsampwidth(), rate) == (2, 2, 48000)
    raw = struct.unpack('<%dh' % (2 * n), w.readframes(n))
    ch = [[v / 32767 for v in raw[k::2]] for k in (0, 1)]
    want = [l.split()[1:] for l in open(sys.argv[2], encoding='utf-8') if l.startswith('đoạn ')]
    step = rate // 100
    loud = [max(map(abs, ch[0][i:i + step])) > 0.01 for i in range(0, n - step, step)]
    runs, start, quiet = [], None, 0
    for i, on in enumerate(loud + [False] * 20):
        if on: start = i if start is None else start; quiet = 0
        elif start is not None:
            quiet += 1
            if quiet > 12: runs.append((start * step, (i - quiet + 1) * step)); start = None
    print('%.2f giây, %d quãng có tiếng, cần %d' % (n / rate, len(runs), len(want)))
    bad = len(runs) != len(want)
    for (a, b), (name, hz, left, right) in zip(runs, want):
        hz = float(hz); m = (b - a) // 8; seg = [c[a + m:b - m] for c in ch]; seg = [s[:24000] for s in seg]
        line = '%-13s %.2f..%.2f s' % (name, a / rate, b / rate)
        if float(left):
            for side, x, amp in zip('TP', seg, (float(left), float(right))):
                best = max((fit(x, hz + d / 4, rate)[0], hz + d / 4) for d in range(-12, 13))[1]
                got, rest = fit(x, hz, rate)
                ok = abs(best - hz) <= 0.5 and abs(20 * math.log10(got / amp)) < 0.2 and rest < -60
                bad |= not ok
                line += '  %s: %.2f Hz, %.4f/%.4f, dư %.1f dB %s' % (side, best, got, amp, rest, 'ok' if ok else 'SAI')
        print(line)
    print('CÓ SAI' if bad else 'WAV đạt'); return bad
sys.exit(main())
