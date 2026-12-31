"""Check data minimization and interval semantics of the opt-in startup sampler."""
import unittest
import json

try:
    from .client_resources import summarize
except ImportError:
    from client_resources import summarize


def row(i, birth=233311111, ms=None):
    return (f"{9000000000+i*200 if ms is None else ms} 234123 {birth} {7*i} {3*i} {i} 13 "
            f"{3000000*i} {6000000*i} {4096*i} {100000-i} {20000+i} -1\n").encode()


class Startup(unittest.TestCase):
    def test_busy_workers_skip_recycled_and_unrelated_threads(self):
        def group(i):
            def worker(tid, birth, scale, wait=0, pid=234123):
                return (f"w {9000000000+i*200} {pid} 233311111 {tid} {birth} "
                        f"{i * scale} {i * wait}\n").encode()
            return (row(i) + worker(654321, 14444444, 190000000, 5300000)
                    + worker(654322, 14444448, 3000000) + worker(654323, 20 + i, 199000000)
                    + worker(234123, 14444444, 90000000) + worker(654325, 30, 199000000, pid=7777))
        data = summarize(b"hz 100\n" + b"".join(group(i) for i in range(9)))
        p, = data["processes"]
        self.assertEqual(p["last_interval"]["workers"],
                         dict(matched=2, busy_10pct=1, cpu_ms=965,
                              busiest_cpu_ms=950, busiest_runnable_ms=26.5))
        self.assertEqual(p["sample_interval"]["workers"]["busiest_cpu_ms"], 1520)
        for value in ("654321", "14444444", "234123"):
            self.assertNotIn(value, json.dumps(data))

    def test_worker_counter_reset_and_missing_data(self):
        a = summarize(b"hz 100\n" + row(0) + b"w 9000000000 234123 233311111 85 10 900 50\n"
                      + row(1) + b"w 9000000200 234123 233311111 85 10 2 2\n")
        self.assertNotIn("workers", a["processes"][0]["sample_interval"])

    def test_high_water_mark_optional_on_old_devices_and_captures(self):
        a = summarize(b'hz 100\n' + row(0) + row(1).rstrip() + b' 44777\n'
                      + row(2).rstrip() + b' -1\n' + row(3).rstrip() + b' 44500\n')
        p, = a['processes']
        self.assertEqual(p['peak_rss_kib'], 44777)
        self.assertEqual(p['max_rss_kib'], 20003)
        self.assertEqual(p['samples'], 4)

    def test_intervals_and_privacy(self):
        a = summarize(b'hz 100\n' + b''.join(row(i) for i in range(9)))
        self.assertEqual(a['status'], 'sampled')
        p, = a['processes']
        self.assertEqual(p['sample_interval']['span_ms'], 1600)
        self.assertEqual(p['last_interval']['span_ms'], 1000)
        self.assertEqual(p['last_interval']['user_ms'], 350)
        self.assertEqual(p['last_interval']['kernel_ms'], 150)
        self.assertEqual(p['last_interval']['leader_cpu_ms'], 15)
        self.assertEqual(p['last_interval']['leader_runnable_ms'], 30)
        self.assertEqual(p['last_interval']['major_faults'], 5)
        self.assertEqual(p['last_interval']['disk_read_bytes'], 20480)
        self.assertEqual(p['max_rss_kib'], 20008)
        self.assertEqual(p['min_available_kib'], 99992)
        self.assertNotIn('max_swap_kib', p)
        self.assertNotIn('peak_rss_kib', p)
        for word in ['234123', '233311111', '9000000000']:
            self.assertNotIn(word, json.dumps(a))

    def test_different_process_lifetimes(self):
        a = summarize(b'hz 100\n' + row(0) + row(1) + row(7, 67) + row(8, 67))
        self.assertEqual(len(a['processes']), 2)
        for p in a['processes']:
            self.assertEqual(p['sample_interval']['user_ms'], 70)
            self.assertNotIn('last_interval', p)

    def test_missing_and_discontinuous_data(self):
        self.assertEqual(summarize(b'hz 0\n')['status'], 'no_clock')
        self.assertEqual(summarize(b'hz 100\nbad private\n')['status'], 'no_samples')
        for sample in [row(1), row(1) + row(0), row(1) + row(12), row(1) + row(1)]:
            self.assertEqual(summarize(b'hz 100\n' + sample)['status'], 'insufficient_samples')
        a = summarize(b'hz 100\n' + row(1) + row(0, ms=9000000400))
        self.assertNotIn('user_ms', a['processes'][0]['sample_interval'])

if __name__ == '__main__':
    unittest.main()
