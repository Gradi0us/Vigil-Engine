import tempfile
from pathlib import Path
import unittest
from vigil_frame_report import chip_level, engine_metrics, heat_snapshots, heat_sample, presented, trace
from vigil_frame_capture import poll_delay


def chunk(ns, born, run, wait, ticks, busy, idle):
    # stat indices start at field 3 after handling the parenthesised name.
    fields = ["S"] + ["0"]*36
    fields[11] = str(ticks)
    fields[19] = str(born)
    fields[36] = "5"
    return (f"{ns} {ns}\nthreads_begin\n"
            f"101 (Render (1) pass) {' '.join(fields)}\nthreads_end\n"
            f"cpu5 {busy} 0 0 {idle} 0 0 0 0 0 0\nsched_start\n"
            f"101 {run} {wait} 33\nsched_end\n")


class CpuReport(unittest.TestCase):
    def setUp(self):
        t = tempfile.TemporaryDirectory()
        self.addCleanup(t.cleanup)
        self.path = Path(t.name)/"sample.mem"
        self.n = 100_000_000_000_000
        self.first = chunk(self.n, 3, 0, 0, 10, 1230, 210)

    def test_core_and_runnable(self):
        self.path.write_text(self.first + chunk(self.n+1_000_000_000,3,300000000,140000000,40,1290,250))
        data = trace(self.path)
        self.assertEqual(data["device_cpu"], {5:60})
        self.assertEqual(data["core_equivalent"],0.3)
        row = data["threads"][0]
        self.assertEqual(row["name"], "Render (1) pass")
        self.assertEqual((row["running_pct"], row["runnable_wait_pct"], row["other_pct"]), (30,14,56))

    def test_reused_thread_id(self):
        self.path.write_text(self.first + chunk(self.n+1_000_000_000,9,400000000,0,40,1290,250))
        self.assertFalse(trace(self.path)["threads"])

    def test_broken_end(self):
        self.path.write_text(self.first + f"{self.n+1_000_000_000} {self.n}\nthreads_begin\n")
        with self.assertRaises(ValueError):
            trace(self.path)

    def test_surface_timestamps(self):
        start, end = self.n, self.n+20_000_000_000
        times = range(start-50_000_000,end+50_000_001,50_000_000)
        lines = "".join(f"1\t{x}\t5\n" for x in times)
        self.path.write_text(f"{start} {start}\n{end} {end}\n" + lines*2 + "0 9223372036854775807 0\n")
        result = presented(self.path)
        self.assertEqual((result["fps"], result["count"], result["p95_ms"]), (20,400,50))
        self.assertEqual(result["per_second"], [20]*20)

    def test_surface_p95_exact_rank(self):
        start, end = self.n, self.n+20_000_000_000
        # 19 normal gaps and a single stall in the measurement window.
        times = [start-1, *(start+i*50_000_000 for i in range(20)), start+1_100_000_000, end]
        lines = "".join(f"1 {x} 5\n" for x in times)
        self.path.write_text(f"{start} {start}\n{end} {end}\n" + lines)
        result = presented(self.path)
        self.assertEqual((result["p95_ms"], result["max_ms"]), (50, 150))

    def test_comparison_window(self):
        start, end = self.n, self.n+36_000_000_000
        times = range(start-50_000_000,end+50_000_001,50_000_000)
        lines = "".join(f"1\t{x}\t5\n" for x in times)
        self.path.write_text(f"pgpgout 112\n{start} {start}\n{end} {end}\npgpgout 207\n" + lines*2)
        result = presented(self.path)
        self.assertEqual((result["fps"],result["count"],result["per_second"]), (20,720,[20]*36))
        self.path.write_text(f"{start} {start}\n{end+800_000_000} {end}\n"+lines)
        with self.assertRaisesRegex(ValueError, "duration"):
            presented(self.path)

    def test_lost_buffer_invalidates_fps(self):
        start, end = self.n, self.n+20_000_000_000
        self.path.write_text(f"{start} {start}\n{end} {end}\n8333333\n"
                             f"1 {start-1} 1\n1 {start+1} 1\n8333333\n1 {end-1} 1\n1 {end+1} 1\n")
        with self.assertRaisesRegex(ValueError,"Non-overlapping"):
            presented(self.path)
        ring = "8333333\n" + "1 2 3\n"*63
        self.assertLess(poll_delay(ring), .4)
        with self.assertRaises(RuntimeError):
            poll_delay("0\n")

    def test_skin_prefers_current_hal_and_never_guesses_cpu(self):
        src = ("Thermal Status: 2\nCached temperatures:\n"
               "Temperature{mValue=43.2, mType=3, mName=SKIN, mStatus=3}\n"
               "Current temperatures from HAL:\n"
               "Temperature{mValue=81.1, mType=0, mName=CPU, mStatus=0}\n"
               "Temperature{mValue=39.8, mType=3, mName=SKIN, mStatus=1}\n"
               "  temperature: 305\n")
        self.path.write_text(f"{self.n} {self.n}\n{src}\n{self.n+1} {self.n+1}\n" + src)
        samples = heat_snapshots(self.path)
        self.assertEqual(len(samples), 2)
        self.assertEqual(samples[0], dict(mono_ns=self.n, os_level=2, skin_c=39.8, battery_c=30.5,
                                          hal_cpu_c=81.1, hal_cpu_level=0))
        self.assertEqual(chip_level(samples[0]),0)
        self.assertIsNone(chip_level({"os_level":3, "hal_cpu_c":105}))
        self.assertEqual(chip_level(heat_sample(src.replace("mName=CPU, mStatus=0","mName=CPU, mStatus=5"))), 5)
        self.assertNotIn("skin_c", heat_sample(src.split("Current temperatures")[0]))
        self.assertNotIn("skin_c", heat_sample(src.replace("39.8","NaN")))
        self.assertEqual(heat_sample("  temperature: -999\n"), {})
        self.assertEqual(heat_sample(""), {})
        # Earlier Vivo captures had no section headings, always cache then live.
        self.assertEqual(heat_sample("\n".join(l for l in src.splitlines() if "mName=SKIN" in l)),
                         dict(skin_c=39.8))

    def test_exact_clock_and_missing_sensor(self):
        rows = [{"mono_ns":str(self.n+x), "giay":"2", "muc_nhiet":level, "fps":fps, "gpu_ms":"NaN"}
                for x,level,fps in [(-1,"2","30"),(0,"0","26"),(1,"3","24"),(20_000_000_000,"6","10")]]
        r = engine_metrics(rows, self.n, self.n - 2_000_000_000)
        self.assertEqual(r["samples"], 2)
        self.assertEqual((r["os_level_peak"],r["os_level_min"],r["fps"]), (3,0,25))
        self.assertNotIn("battery_c",r)
        self.assertNotIn("gpu_ms",r)
        self.assertEqual(engine_metrics([{"giay":"2","fps":"22"}],self.n,self.n)["fps"],22)
        self.assertEqual(engine_metrics([{"giay":"2","fps":"22"}],self.n),{"samples":0})


if __name__ == "__main__":
    unittest.main()
