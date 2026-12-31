"""Offline acceptance tests for R37. No ADB or GPU required."""
import json
from pathlib import Path
import tempfile
import unittest

if __package__:
    from . import r37_gfx_check as gfx
else:
    import r37_gfx_check as gfx


def android(rows, rc=0):
    return ("\r\n".join([*rows, f"[R182] pid=1 image=r37_gfx.exe event=exit code={rc:08x}", ""])).encode()


class RasterTest(unittest.TestCase):
    def test_known_hardware_and_warp_digests(self):
        for level, slot, sums in (
                ("b100", 63, "de442b4c dfbb2468 801c9a88 1379e108 8f8b0ad2"),
                ("b000", 0, "005e2b4c 340f2468 c38c9a88 1379e108 e7410ad2")):
            rows = gfx.expected(level, slot)
            self.assertEqual([line.split()[2].split("=")[1] for line in rows[1:-1]], sums.split())
            self.assertEqual(gfx.classify(android(rows), 0, level, slot, True), "pass")
            warp = "\n".join(rows).replace("hardware", "warp").encode()
            self.assertEqual(gfx.classify(warp, 0, level, slot, False, "warp"), "pass")
            self.assertNotEqual(gfx.classify(warp, 0, level, slot, False), "pass")

    def test_missing_duplicate_wrong_checksum_or_level(self):
        rows = gfx.expected("b100", 63)
        text = "\n".join(rows)
        for corrupt in (rows[1:], rows[:-1], rows + [rows[-1]], rows + ["FAIL other"],
                        [text.replace("de442b4c", "00000000")], [text.replace("words=25", "words=0")],
                        [text.replace("pixel_mismatch=0", "pixel_mismatch=1")],
                        gfx.expected("b000", 1), gfx.expected("b100", 1)):
            self.assertEqual(gfx.classify(android(corrupt), 0, "b100", 63, True), "failed")

    def test_guest_exit_and_timeout(self):
        rows = gfx.expected("b100", 1)
        for data in (android(rows, 4), android(rows) * 2, "\n".join(rows).encode()):
            self.assertEqual(gfx.classify(data, 0, "b100", 1, True), "invalid-exit")
        self.assertNotEqual(gfx.classify(android(rows), 124, "b100", 1, True), "pass")

    def test_blocked_is_not_pass(self):
        rows = ["R37_GFX driver=hardware request=b100 selected=0000 vs_slot=63 hr=887a0004",
                "R37_GFX stage=device hr=887a0004 blocked=1"]
        self.assertEqual(gfx.classify(android(rows, 4), 4, "b100", 63, True), "blocked-device")
        rows = [gfx.expected("b000", 1)[0], "R37_GFX stage=CreateVertexShader hr=80070057 blocked=1"]
        self.assertEqual(gfx.classify(android(rows, 4), 4, "b000", 1, True), "blocked-replay")
        self.assertEqual(gfx.classify(android(rows, 4), 4, "b100", 1, True), "failed")

    def test_raw_evidence_hash_and_required_set(self):
        with tempfile.TemporaryDirectory() as tmp:
            folder = Path(tmp)
            exe = folder / "r37_gfx.exe"
            exe.write_bytes(b"sample")
            raw = android(gfx.expected("b100", 63))
            log = folder / "r37_gfx-vivo.log"
            log.write_bytes(raw)
            record = {"files": {exe.name: gfx.sha(exe.read_bytes())},
                      "results": {"r37_gfx-vivo": {"rc": 0, "log_sha": gfx.sha(raw), "issues": []}}}
            (folder / "results.json").write_text(json.dumps(record), encoding="utf-8")
            results = gfx.check(folder, exe)
            self.assertEqual(results["r37_gfx-vivo"], "pass")
            self.assertEqual(list(results.values()).count("missing"), 2)
            log.write_bytes(b"modified")
            with self.assertRaises(ValueError):
                gfx.check(folder, exe)
            log.write_bytes(raw)
            exe.write_bytes(b"other")
            with self.assertRaises(ValueError):
                gfx.check(folder, exe)


if __name__ == "__main__":
    unittest.main()
