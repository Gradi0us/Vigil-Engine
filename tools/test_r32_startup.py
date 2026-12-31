"""Offline checks for the S15 direct and launcher startup evidence."""
from contextlib import redirect_stderr, redirect_stdout
from io import StringIO
import json
from pathlib import Path
import unittest
from unittest.mock import patch

if __package__:
    from . import r32_startup as startup
else:
    import r32_startup as startup


ZERO = "0x00000000"
EARLY = "0x000008fd"


class Startup(unittest.TestCase):
    def test_s15_reports_remain_independent(self):
        baseline = Path(__file__).resolve().parents[1] / "docs" / "R31.5.0-S15-evidence.json"
        evidence = startup.read_json(baseline)
        direct = {"exit": EARLY, "stages": evidence["api_direct"]}
        observed = {"exit": EARLY, "stages": evidence["api_hoyoplay"]}
        other = [{"exit": ZERO, "stages": {"graphics_device_ok": n}} for n in (0, 0, 0, 0, 1, 1)]
        runs = [{"reports": [direct]}, {"reports": other[:5] + [observed] + other[5:]}]
        out = StringIO()
        with patch.object(startup, "read_json", side_effect=runs), redirect_stdout(out):
            startup.main(["--direct", "private1", "--hoyoplay", "private2"])
        result = json.loads(out.getvalue())
        self.assertNotIn("private", out.getvalue())
        self.assertEqual(result["direct"]["reports"][0]["stages"]["recv_positive"], 72)
        session = result["hoyoplay_session"]
        self.assertEqual(session["exit_counts"], {ZERO: 6, EARLY: 1})
        match, = [r["stages"] for r in session["reports"] if r["exit"] == EARLY]
        self.assertEqual(match["recv_positive"], 62)
        for key in ("top_level_created", "graphics_device_entered", "dxgi_factory_entered", "output_log_open"):
            self.assertEqual(match[key], 0)
        self.assertNotIn("graphics_device_ok", match)
        self.assertEqual(sum(r["stages"]["graphics_device_ok"] for r in session["reports"]
                             if r["exit"] == ZERO), 2)

    def test_same_exit_different_reports_and_omitted_counters(self):
        data = {"reports": [{"exit": ZERO, "stages": {"dns_ok": 0, "comment": "private"}},
                            {"exit": ZERO, "outcomes": [{"api": "private"}]}],
                "exit_counts": {ZERO: 2}}
        self.assertEqual(startup.summarize(data)["reports"],
                         [{"exit": ZERO, "stages": {"dns_ok": 0}}, {"exit": ZERO, "stages": {}}])

    def test_invalid_reports(self):
        for bad in ({"reports": []}, {"reports": [{"exit": "0xfd"}]},
                    {"reports": [{"exit": EARLY}], "exit_counts": {ZERO: 1}},
                    {"reports": [{"exit": ZERO}], "exit_counts": {ZERO: True}}):
            with self.assertRaises(ValueError):
                startup.summarize(bad)
        for value in (True, "secret", -1, 2**64, 1.5):
            with self.assertRaises(ValueError):
                startup.summarize({"reports": [{"exit": ZERO, "stages": {"dns_ok": value}}]})

    def test_restore_request_is_separate(self):
        child = {"exit": EARLY, "elapsed_ms": 11}
        restore = {"exit": EARLY, "elapsed_ms": 12}
        data = {"events": {"events": [dict(child, event="child_exit", text="private"),
                                      dict(restore, event="restore_request")], "dropped": 1}}
        self.assertEqual(startup.notices(data), {"child_exit": [child], "restore_request": [restore],
                                                 "dropped": 1})

    def test_ambiguous_history_rejected(self):
        prefix = b" pid=10 ppid=1 tid=2 role=app image=private.exe event="
        log = (b"[R182] ms=100" + prefix + b"image code=00000000\n"
               b"[R182] ms=3248" + prefix + b"exit code=000008fd\n")
        self.assertEqual(startup.history(log), {"elapsed_ms": 3148, "exit": EARLY})
        for bad in (log + log, b"", log.replace(b"3248", b"99")):
            with self.assertRaises(ValueError):
                startup.history(bad)

    def test_cli_bad_input_no_path_or_partial_output(self):
        out, err = StringIO(), StringIO()
        with patch.object(startup, "read_json", side_effect=OSError("private")), \
                redirect_stdout(out), redirect_stderr(err), self.assertRaises(SystemExit) as exit_:
            startup.main(["--direct", "private"])
        self.assertEqual(exit_.exception.code, 2)
        self.assertEqual(out.getvalue(), "")
        self.assertNotIn("private", err.getvalue())


if __name__ == "__main__":
    unittest.main()
