"""Only fixed categories and before/after state may go into a support summary."""
import json
import unittest

try:
    from .client_log_status import delta, snapshot
except ImportError:
    from client_log_status import delta, snapshot

EXE = "/storage/ABCD-1234/Games/Space ' in name/GenshinImpact.exe"
TEMP = b"VG_TEMP_DIR=/storage/abcd-1234/Android/data/com.vigil.engine/cache/vigil-win-temp\n"
SAMPLE = b"12 1700000001 1700000002 123456789\n"


class SupportLogs(unittest.TestCase):
    def test_separate_access_and_no_contents_in_summary(self):
        seen = []

        def app(cmd):
            self.assertIn("files/c/Users/vigil/", cmd)
            self.assertNotIn("/storage/", cmd)
            seen.append("private")
            return b"absent\n"

        def media(cmd):
            self.assertIn("/storage/ABCD-1234/", cmd)
            self.assertNotIn("files/c/Users", cmd)
            seen.append("media")
            return SAMPLE if "driverError.log" in cmd else b""

        before = snapshot(EXE, app, media)
        self.assertEqual(seen.count("private"), 2)
        self.assertEqual(seen.count("media"), 2)
        after = snapshot(EXE, lambda _: SAMPLE, media)
        report = delta(before, after, TEMP, EXE)
        self.assertEqual(report, dict(output_log="created", mihoyocrash_local="created",
                                      mihoyocrash_otg="absent", driver_log="unchanged",
                                      temp_configured="otg"))
        for forbidden in ("123456789", "Users", "ABCD", "Space", "/storage"):
            self.assertNotIn(forbidden, json.dumps(report))

    def test_malformed_or_unreadable_is_never_missing(self):
        for bad in (b"unavailable\n", b"private.log\n", SAMPLE * 129, SAMPLE + b"unavailable\n"):
            data = snapshot(EXE, lambda _: bad, lambda _: bad)
            self.assertEqual(delta(data, data, b"", EXE)["output_log"], "unknown")
            self.assertEqual(delta(data, data, b"", EXE)["driver_log"], "unknown")

    def test_changes_and_temp_mapping(self):
        a = snapshot(EXE, lambda _: SAMPLE, lambda _: SAMPLE)
        b = snapshot(EXE, lambda _: b"", lambda _: SAMPLE.replace(b"12 ", b"21 "))
        r = delta(a, b, b"", EXE)
        self.assertEqual(r["temp_configured"], "local")
        self.assertEqual(r["output_log"], "removed")
        self.assertEqual(r["driver_log"], "changed")
        for env in (TEMP + TEMP, TEMP.replace(b"abcd", b"eeee"), b"VG_TEMP_DIR=/tmp"):
            self.assertEqual(delta(a, b, env, EXE)["temp_configured"], "other_or_unknown")

    def test_invalid_paths_cannot_issue_a_command(self):
        for bad in (EXE + "\n", EXE.replace("Games", ".."), EXE.replace("Games", "."),
                    EXE.replace("Games", "Games//"), EXE.replace("ABCD-1234", "emulated"),
                    EXE.replace("GenshinImpact", "other")):
            with self.assertRaises(ValueError):
                snapshot(bad, self.fail, self.fail)


if __name__ == "__main__":
    unittest.main()
