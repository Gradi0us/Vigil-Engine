#!/usr/bin/env python3
"""duonggang.py: lần đường găng của khung hình qua cả CPU lẫn GPU.

  python3 duonggang.py BAN_GHI.pf TIEN_TRINH_GAME [LUONG_CHUYEN_LENH] [SO_KHUNG]

Đi ngược từ cuối bản ghi. Ở mỗi thời điểm chỉ có đúng một thứ đang giữ khung hình lại: một luồng đang chạy,
một luồng chờ nhân, GPU đang vẽ, GPU trống giữa hai việc, hay một khoảng trễ báo tin. Tổng các mục bằng đúng
thời gian đo, nên bớt 1 ms ở mục nào thì khung ngắn đi gần 1 ms, cho tới khi đường khác dài hơn.

Lõi (`walk`) không phụ thuộc Perfetto và được kiểm bằng tests/test_duonggang.py.
"""
import bisect, collections, sys

RUN, READY, SLEEP = 'R', 'W', 'S'


class Trace:
    """threads: {tid: [(t0, t1, trạng thái, người đánh thức hoặc None)]} xếp theo thời gian, không chồng nhau.
    gpu: [(t0, t1, tên, mã submit)]; submits: {mã: (thời điểm, tid)}; relay: luồng chỉ chuyển lệnh cho GPU."""

    def __init__(self, threads, gpu, submits, main, relay=None, relay_from=None, gpu_wakers=()):
        self.threads, self.submits, self.main = threads, submits, main
        self.relay, self.relay_from = relay, relay_from or {}
        self.gpu_wakers = set(gpu_wakers)
        self.starts = {k: [x[0] for x in v] for k, v in threads.items()}
        self.gpu = sorted(gpu, key=lambda x: x[1])
        self.gpu_ends = [x[1] for x in self.gpu]

    def at(self, tid, t):
        i = bisect.bisect_left(self.starts[tid], t) - 1
        return self.threads[tid][i] if i >= 0 else None

    def gpu_before(self, t):
        i = bisect.bisect_right(self.gpu_ends, t) - 1
        return self.gpu[i] if i >= 0 else None


def walk(tr, t0, t1, eps=1e-9):
    path, order = collections.Counter(), []
    t, tid, on_gpu, stuck = t1, tr.main, None, 0

    def add(kind, a, b):
        a = max(a, t0)
        if b > a:
            path[kind] += b - a
            order.append((a, b, kind))

    while t > t0 + eps:
        before = t
        if on_gpu:
            s, e, name, sub = on_gpu
            add('GPU vẽ', s, t)
            t = s
            prev, submitted = tr.gpu_before(s + eps), tr.submits.get(sub)
            if prev and prev[0] >= s:                                   # không được đi tới
                prev = None
            ready = submitted[0] if submitted else None
            if ready is not None and (prev is None or ready >= prev[1]):  # GPU đói: CPU nộp muộn
                add('GPU khởi động', ready, t)
                t, tid, on_gpu = min(t, ready), submitted[1], None
            elif prev:                                                  # việc đã xếp hàng mà GPU vẫn trống
                add('GPU trống giữa hai việc', prev[1], t)
                t, on_gpu = min(t, prev[1]), prev
            else:
                add('không rõ', t0, t)
                break
        else:
            seg = tr.at(tid, t)
            if seg is None:
                add('không rõ', t0, t)
                break
            a, b, state, waker = seg
            name = 'luồng chính' if tid == tr.main else 'luồng chuyển lệnh' if tid == tr.relay else 'luồng khác'
            if state == RUN:
                src = tr.relay_from.get(a) if tid == tr.relay else None
                add(name + ' chạy', a, t)
                t = a
                if src is not None:
                    t, tid = min(t, src[0]), src[1]
            elif state == READY:
                add(name + ' chờ nhân', a, t)
                t = a
            elif waker in tr.gpu_wakers:                                # GPU báo xong
                g = tr.gpu_before(b + eps)
                if g and g[1] > a:
                    add('trễ báo GPU xong', g[1], t)
                    t, on_gpu = min(t, g[1]), g
                else:
                    add('ngủ, không rõ lý do', a, t)
                    t = a
            elif waker in tr.threads and waker != tid:
                add('trễ đánh thức', b, t)
                t, tid = min(t, b), waker
            else:
                add('ngủ, không rõ lý do', a, t)
                t = a
        stuck = stuck + 1 if t >= before - eps else 0
        if stuck > 64:                                                  # hai luồng đánh thức nhau ở cùng một mốc
            tid, on_gpu = tr.main, None
            add('không rõ', t - 1e-3, t)
            t -= 1e-3
            stuck = 0
    return path, order


def sleeps(tr, tid, least=.5):
    """Ai đánh thức `tid` sau những giấc ngủ dài từ `least` ms: {người đánh thức: [tổng ms, số lần]}."""
    out = collections.defaultdict(lambda: [0., 0])
    for a, b, s, w in tr.threads[tid]:
        if s == SLEEP and b - a >= least:
            out[w][0] += b - a
            out[w][1] += 1
    return dict(out)


def load_perfetto(file, game, relay_name=None):
    from perfetto.trace_processor import TraceProcessor
    tp = TraceProcessor(trace=file)
    q = lambda s: list(tp.query(s))
    m = q("select utid, upid from thread join process using(upid) where process.name like '%%%s%%' and thread.is_main_thread" % game)[0]
    names = {r.utid: (r.name or '') for r in q('select utid, name from thread')}
    th = collections.defaultdict(list)
    for r in q('select utid, ts, dur, state, waker_utid w from thread_state where dur>0 order by utid, ts'):
        s = RUN if r.state == 'Running' else READY if r.state[0] == 'R' else SLEEP
        a, b = r.ts / 1e6, (r.ts + r.dur) / 1e6
        if s == READY and th[r.utid] and th[r.utid][-1][2] == SLEEP and r.w is not None:
            x = th[r.utid][-1]
            th[r.utid][-1] = (x[0], x[1], x[2], r.w)                    # người đánh thức nằm ở dòng R sau giấc ngủ
        th[r.utid].append((a, b, s, r.w))
    gpu, sub, last = [], {}, {}
    for r in q('select ts, dur, name, submission_id s from gpu_slice where dur>=0 order by ts'):
        if r.name == 'vkQueueSubmit':
            last[r.s] = (r.ts + r.dur) / 1e6
        else:
            gpu.append((r.ts / 1e6, (r.ts + r.dur) / 1e6, r.name, r.s))
    relay = next((u for u, n in names.items() if relay_name and n == relay_name and u in th), None)
    sub = {k: (v, relay if relay is not None else m.utid) for k, v in last.items()}
    irq = [u for u, n in names.items() if 'mali' in n.lower() or 'kgsl' in n.lower() or n.startswith('swapper')]
    tr = Trace(dict(th), gpu, sub, m.utid, relay, None, irq)
    tr.names = names
    return tr


def report(path, total, frames):
    print('%.1f ms, %d khung, %.2f ms mỗi khung' % (total, frames, total / frames))
    for k, v in path.most_common():
        print('  %-28s %6.2f ms/khung  %5.1f%%' % (k, v / frames, 100 * v / total))


if __name__ == '__main__':
    if len(sys.argv) < 3:
        sys.exit(__doc__)
    tr = load_perfetto(sys.argv[1], sys.argv[2], sys.argv[3] if len(sys.argv) > 3 else None)
    seg = tr.threads[tr.main]
    a, b = seg[0][0], seg[-1][1]
    if tr.gpu:                                                          # chỉ đo đoạn có đủ cả hai bản ghi
        a, b = max(a, tr.gpu[0][0]), min(b, tr.gpu[-1][1])
    p, _ = walk(tr, a, b)
    frames = max(1, int(sys.argv[4]) if len(sys.argv) > 4 else 1)
    report(p, b - a, frames)
    print('luồng chính ngủ từ 0,5 ms trở lên, ai đánh thức:')
    for w, (ms, n) in sorted(sleeps(tr, tr.main).items(), key=lambda x: -x[1][0])[:8]:
        print('  %-28s %6.2f ms/khung  %5.2f lần/khung' % (tr.names.get(w, 'hẹn giờ hoặc nhân hệ điều hành'), ms / frames, n / frames))
