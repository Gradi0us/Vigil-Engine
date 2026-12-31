"""Synthetic captures use fixture hashes and never need adb or an Android SDK."""
import json
from pathlib import Path
import tempfile
import unittest

if __package__:
    from . import r38_measure as m
    from .s17_bench import GOLDEN
else:
    import r38_measure as m
    from s17_bench import GOLDEN


def fake(name, pid, t=4000):
    bits = 32 if name.endswith("x86") else 64
    if name.startswith("s17_cpu"):
        rows = [f"S17_CPU width={bits} controls=65536 errors=0"]
        rows += [f"S17_CPU sample={i} iterations=1048576 hash={h} us={t+i-2}" for i, h in enumerate(GOLDEN)]
        rows += ["S17_CPU DONE errors=0"]
    else:
        rows = [f"FS17 exact n=4096 sum=28672 us={t+i-1}" for i in range(3)]+[f"FS17 bits={bits} OK"]
    rows += [f"[R182] ms=100 pid={pid} ppid=2 tid=0 role=app image=- event=start code=00000000",
             "[R315CPU] cache=1 strict=0 tso=0",
             f"[R182] ms=125 pid={pid} ppid=2 tid=1 role=app image={name}.exe event=exit code=00000000",
             "[R315JIT] phase=exit build_us=105 restore_us=12 clear_us=8 link_us=1"]
    return ("\r\n".join(rows)+"\r\n").encode()


def sample(directory, pid, t):
    directory.mkdir()
    manifest = dict(apk=m.digest(str(t).encode()), files={}, results={})
    for name in ("libvigilrun.so", "libvigilengine.so"):
        manifest["files"][name] = m.digest((name+str(t)).encode())
    for case in m.CASES:
        key = case+"-vivo"
        raw = fake(case, pid, t)
        manifest["files"][case+".exe"] = m.digest(case.encode())
        manifest["results"][key] = dict(rc=0, issues=[], log_sha=m.digest(raw))
        (directory/(key+".log")).write_bytes(raw)
    (directory/"results.json").write_text(json.dumps(manifest))
    return manifest


def frame(base, start=10**12, sample="walk", package="com.vigil.pc"):
    end = start+20_000_000_000
    # 20 gaps. 18 x 20 ms, one 40 ms, one 100 ms. A long trailing stall is visible in FPS.
    stamps = [start-1, *(start+i*20_000_000 for i in range(19)), start+400_000_000, start+500_000_000, end]
    readings = "".join(f"1 {x} 1\n" for x in stamps)
    path = base.with_suffix(".txt")
    path.write_bytes((f"{start} {start}\n{end} {end}\n" + readings*2).encode())
    meta = dict(surface=m.presented(path), package=package, sample=sample)
    base.with_suffix(".json").write_text(json.dumps(meta))
    return meta


class Measure(unittest.TestCase):
    def setUp(self):
        temp = tempfile.TemporaryDirectory()
        self.addCleanup(temp.cleanup)
        self.root = Path(temp.name)
        self.a, self.b = self.root/"a", self.root/"b"

    def test_guest_and_jit_have_different_units_from_process(self):
        sample(self.a, 27, 5000)
        sample(self.b, 43, 4000)
        r = m.compare_s17([self.a], [self.b])
        self.assertFalse(r["same_native_libraries"])
        for row in r["metrics"].values():
            self.assertEqual(row["guest_us"]["delta_pct"], -20)
            self.assertEqual(row["jit_exit_us"]["after"]["median"], 126)
            self.assertEqual(row["process_ms"]["before"]["median"], 25)
        self.assertIsNone(m.delta([0], [2])["delta_pct"])

    def test_reject_unrelated_executable_and_runner_error(self):
        sample(self.a, 27, 5000)
        doc = sample(self.b, 43, 4000)
        doc["files"][m.CASES[0]+".exe"] = "7"*64
        (self.b/"results.json").write_text(json.dumps(doc))
        with self.assertRaisesRegex(ValueError, "exes"):
            m.compare_s17([self.a], [self.b])
        doc["results"][m.CASES[0]+"-vivo"]["rc"] = 1
        (self.b/"results.json").write_text(json.dumps(doc))
        with self.assertRaisesRegex(ValueError, "runner"):
            m.compare_s17([self.a], [self.b])

    def test_duplicate_or_tampered_log(self):
        sample(self.a, 27, 5000)
        sample(self.b, 27, 5000)
        with self.assertRaisesRegex(ValueError, "duplicate"):
            m.compare_s17([self.a], [self.b])
        (self.a/(m.CASES[0]+"-vivo.log")).write_bytes(b"corrupt")
        with self.assertRaisesRegex(ValueError, "changed log"):
            m.compare_s17([self.a], [self.b])

    def test_reject_impossible_jit_and_failure(self):
        raw = fake(m.CASES[0], 29)
        for bad in (raw.replace(b"=105 ", b"=99999 "), raw.replace(b"exit code=00000000", b"exit code=000008fd"),
                    raw.replace(b"ms=100 pid=29", b"ms=100 pid=30"), raw.replace(b"phase=exit", b"phase=image"),
                    raw.replace(GOLDEN[0].encode(), b"aaaaaaaa")):
            with self.assertRaises(ValueError):
                m.fixture(bad, m.CASES[0])

    def driver(self):
        rows = []
        for i, mode in enumerate(("full", "off", "off", "full", "full", "off")):
            for name in m.CASES[:2]:
                raw = fake(name, 8+i, 8000 if i < 2 else 4000+10*i)
                flags, extra = m.DRIVER[mode]
                samples = m.parse_guest(raw, name, 64)
                rows.append(dict(mode=mode, i=i, temperature=352, flags=flags, extra=extra,
                                 cpu_or_fs_us=samples, name=name, log_sha256=m.digest(raw),
                                 median=m.median(samples)))
                (self.root/f"{i:02d}-{mode}-{name}.log").write_bytes(raw)
        (self.root/"driver.json").write_text(json.dumps(rows))
        return rows

    def test_first_driver_pair_excluded_and_battery_scaled(self):
        self.driver()
        report = m.compare_driver(self.root)
        self.assertEqual(report["pairs"], 2)
        cpu = report["metrics"][m.CASES[0]]
        self.assertEqual(cpu["battery_c"]["full"]["median"], 35.2)
        self.assertEqual(cpu["guest_us"]["before"], dict(n=2, median=4035, mad=15))
        self.assertEqual(cpu["guest_us"]["after"], dict(n=2, median=4035, mad=5))

    def test_malformed_driver_pairs_rejected(self):
        rows = self.driver()
        for bad in (rows[1:], rows+rows, rows[:4]+rows[8:]):
            (self.root/"driver.json").write_text(json.dumps(bad))
            with self.assertRaises(ValueError):
                m.compare_driver(self.root)
        rows[1]["extra"] = ""
        (self.root/"driver.json").write_text(json.dumps(rows))
        with self.assertRaisesRegex(ValueError, "config"):
            m.compare_driver(self.root)

    def test_actual_frame_intervals_and_missing_heat(self):
        frame(self.a)
        frame(self.b, start=2*10**12)
        self.b.with_suffix(".skin").write_text(f"{2*10**12} {2*10**12}\nThermal Status: 2\ntemperature: 351\n")
        report = m.compare_frames(self.a, self.b)
        r = report["before"]
        self.assertEqual((r["p50_ms"], r["p95_ms"], r["max_ms"]), (20, 40, 100))
        self.assertEqual(r["zero_frame_seconds"], 19)
        self.assertEqual(r["longest_hold_in_window_ms"], 19500)
        self.assertEqual(r["thermal"], {})
        self.assertEqual(report["after"]["thermal"]["battery_c"]["peak"], 35.1)
        self.assertNotIn("hal_cpu_c", report["after"]["thermal"])

    def test_mismatched_scene_or_clock_rejected(self):
        frame(self.a)
        frame(self.b, start=2*10**12, sample="static")
        with self.assertRaisesRegex(ValueError, "incompatible"):
            m.compare_frames(self.a, self.b)
        self.a.with_suffix(".skin").write_text(f"{2*10**12} {2*10**12}\ntemperature: 351\n")
        with self.assertRaisesRegex(ValueError, "thermal"):
            m.frame_trace(self.a)

    def test_stale_metadata_and_duplicate_frames_rejected(self):
        meta = frame(self.a)
        frame(self.b)
        with self.assertRaisesRegex(ValueError, "duplicate"):
            m.compare_frames(self.a, self.b)
        meta["surface"]["count"] += 1
        self.a.with_suffix(".json").write_text(json.dumps(meta))
        with self.assertRaisesRegex(ValueError, "metadata"):
            m.frame_trace(self.a)


if __name__ == "__main__":
    unittest.main()
