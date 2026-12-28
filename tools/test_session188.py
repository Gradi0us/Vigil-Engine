import unittest
from pathlib import Path
from tempfile import TemporaryDirectory
from session188 import summarize


class HistoryTest(unittest.TestCase):
    def test_exception_site(self):
        s = "[R1815] pid=1 tid=4 phase=dump exception=c0000005 location=example.dll+0x45\n"
        r = self.parse(self.mark(1,"start") + s + s.replace("example", "C:/private/example"))
        self.assertEqual(r["processes"][0]["exception_sites"],
                         [dict(tid=4, phase="dump", code="c0000005", location="example.dll+0x45")])

    def test_missing_samples(self):
        line = "[R1811] pid=7 tid=2 missing=3 category=other_drive ext=other disposition=3\n"
        result = self.parse(line + self.mark(7, "start") + line +
                            line.replace("other_drive", "private") +
                            line.replace("3 category=other_drive", "203 category=TEMP"))
        rows = result["processes"][0]["missing_samples"]
        self.assertEqual([r["category"] for r in rows], ["other_drive", "TEMP"])
        self.assertNotIn("private", str(rows))

    def parse(self, rows, encoding="utf-8"):
        with TemporaryDirectory() as d:
            path = Path(d) / "trace.log"
            path.write_bytes(rows.encode(encoding))
            return summarize(path)

    def mark(self, pid, event, code="00000000"):
        return (f"[R182] ms=100 pid={pid} ppid=1 tid=2 role=app image=C:/private/user/game.exe "
                f"event={event} code={code}\n")

    def test_filter_and_occlusion(self):
        rows = self.mark(8, "start") + self.mark(8, "dxgi_first_present", "087a0001")
        rows += "[R189] pid=8 tid=276 filter_exit=c0000005 location=sample.dll+0x123\n"
        rows += "[R189] pid=8 tid=277 filter_exit=c0000005 location=C:/private/sample.dll+0x123\n"
        result = self.parse(rows)["processes"][0]
        self.assertFalse(result["present_ok_observed"])
        self.assertEqual(result["filter_exit"]["tid"], 276)
        self.assertTrue(self.parse(rows + self.mark(8, "dxgi_present_ok"))["processes"][0]["present_ok_observed"])

    def test_outcomes(self):
        rows = self.mark(12, "start")
        rows += "[R189] pid=12 tid=2 api=ws2_32.recv state=pending code=00002733 entered_us=103000\n"
        rows += "[R189] pid=12 tid=2 api=ws2_32.recv state=value code=00000000 entered_us=105000\n"
        rows += "[R189] pid=12 tid=2 api=ws2_32.recv state=value code=00000000 entered_us=105000 private\n"
        values = self.parse(rows)["processes"][0]["outcomes"]
        self.assertEqual([(r["state"], r["ms"]) for r in values], [("pending", 3), ("value", 5)])

    def test_interleaved(self):
        rows = self.mark(12, "start") + self.mark(2, "start") + self.mark(2, "d3d11_begin")
        rows += self.mark(12, "exit", "00000901")
        rows += "[R186] pid=12 slot=0 tid=7 group=network candidates=4 first=ws2_32.connect/W00002733@101000 last=ws2_32.recv/W00002733@103000\n"
        rows += "[R186] pid=12 reserved=1 emitted=1 pending=0 overflow=0 lost_events=0\n"
        rows += "[R182] pid=12 tid=7 first=99 kernel32.ExitProcess?0@104000+0:-\nprivate text\n"
        for encoding in ("utf-16", "utf-8-sig", "utf-8"):
            a, b = self.parse(rows, encoding)["processes"]
            self.assertNotIn("private", str([a, b]))
            self.assertEqual(a["exit_api_tid"], 7)
            self.assertEqual(a["exit_code"], "00000901")
            self.assertFalse(a["d3d11_observed"])
            self.assertTrue(b["d3d11_observed"])
            self.assertFalse(a["candidate_loss"])
            self.assertEqual(a["candidates"][0]["last"]["ms"], 3)
            self.assertFalse(b["candidates"])

    def test_reused_pid(self):
        rows = self.mark(3, "image") + "[R186] pid=3 reserved=1 emitted=0 pending=1 overflow=0 lost_events=0\n"
        a, b = self.parse(rows + self.mark(3, "start"))["processes"]
        self.assertFalse(a["complete_start"])
        self.assertTrue(a["candidate_loss"])
        self.assertIsNone(b["candidate_loss"])
        self.assertIsNone(b["exit_code"])

    def test_termination_before_child_fault(self):
        trace = self.mark(1,"start") + self.mark(2,"start")
        trace += self.mark(1,"terminate","00000003").replace("ms=100","ms=155")
        trace += self.mark(2,"unhandled","80000003").replace("ms=100","ms=190")
        parent, child = self.parse(trace)["processes"]
        self.assertIsNone(parent["exit_code"])
        self.assertEqual(parent["termination"]["code"],"00000003")
        self.assertEqual(child["unhandled_at_ms"]-parent["termination"]["at_ms"],35)

    def test_not_flushed(self):
        with self.assertRaises(ValueError):
            self.parse("awaiting guest output")


if __name__ == "__main__":
    unittest.main()
