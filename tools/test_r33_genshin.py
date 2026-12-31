"""Offline-only tests of internal startup measurements and PC manifest checks."""
import hashlib
import json
from pathlib import Path
import tempfile
import unittest
from unittest.mock import patch

import r33_pc_manifest as manifests
import vivo_r21 as qa


class Startup(unittest.TestCase):
    path = "/data/user/0/com.vigil.engine/cache/qa-start-abcdef01234567/game/GenshinImpact.exe"

    def launch(self, work, volumes, path=None, tmp="/data/user/0/com.vigil.engine/cache/tmp", verified=True):
        calls = []
        states = iter(volumes)

        def shell(cmd, data=None):
            calls.append(cmd)
            if cmd == "sm list-volumes public":
                return next(states)
            if cmd.startswith("date "):
                return b"1231/001500"
            if cmd.startswith("am "):
                return b""
            raise AssertionError(cmd)

        def private(cmd, data=None):
            if cmd.startswith("sh -c "):
                self.assertIn("find /data/user/0/com.vigil.engine/cache/", cmd)
                self.assertIn("&& test -z", cmd)
                self.assertNotIn("\\data\\", cmd)
                return b"OK" if verified else b""
            if cmd.startswith("tee "):
                self.assertEqual(data.decode().splitlines(), ["configured", self.path, "off", "0", "internal"])
                return b""
            return {"head -n 1 cache/last-guest.log": b"prev",
                    "cat files/chay-gan-nhat.txt": self.path.encode(),
                    "cat cache/last-guest.log": b"new\nprocess_exit 2301\n",
                    "cat files/run.env": ("TMPDIR=" + tmp).encode()}[cmd]

        with patch.object(qa, "shell", shell), patch.object(qa, "private", private), \
             patch.object(qa, "foreground", side_effect=[True, True, False, False, True]), \
             patch.object(qa.time, "sleep"), patch.object(qa, "adb", side_effect=AssertionError):
            qa.run(work, "internal-gs", "configured", "local", path or self.path, 675, "a"*64,
                   hud=0, history="off", temp="internal")
        return json.loads((work/"local.evidence.json").read_text())

    def test_internal_only(self):
        with tempfile.TemporaryDirectory() as tmp:
            evidence = self.launch(Path(tmp), [b"", b""])
            self.assertEqual(evidence["source"], "internal-startup-subset")
            self.assertFalse(evidence["public_media_mounted_at_boundaries"])
            self.assertFalse(evidence["external_selected"])

    def test_invalid_target(self):
        for p in ["/storage/FE4E-B880/GenshinImpact.exe", self.path.replace("game/", "../game/"),
                  self.path.replace("GenshinImpact", "Other"), self.path + "\n"]:
            with self.subTest(path=p), tempfile.TemporaryDirectory() as tmp, self.assertRaises(ValueError):
                self.launch(Path(tmp), [], path=p)

    def test_bad_link_check(self):
        with tempfile.TemporaryDirectory() as tmp, self.assertRaises(RuntimeError):
            self.launch(Path(tmp), [], verified=False)

    def test_media_present_or_status_unavailable(self):
        for v in [b"public:8,65 mounted FE4E-B880", b"public:8,65 mounted_ro FE4E-B880", b"failure"]:
            for states in [[v], [b"", v]]:
                with self.subTest(states=states), tempfile.TemporaryDirectory() as tmp, self.assertRaises(RuntimeError):
                    self.launch(Path(tmp), states)

    def test_unexpected_temp(self):
        with tempfile.TemporaryDirectory() as tmp, self.assertRaises(RuntimeError):
            self.launch(Path(tmp), [b""], tmp="/storage/FE4E-B880/temp")


class PC(unittest.TestCase):
    def setUp(self):
        tmp = tempfile.TemporaryDirectory()
        self.addCleanup(tmp.cleanup)
        self.pc = Path(tmp.name)/"game"
        self.pc.mkdir()
        self.out = Path(tmp.name)/"out"
        for idx, label in enumerate(manifests.LISTS):
            data = str(idx).encode()
            record = dict(remoteName=f"{idx}.bin", fileSize=len(data),
                          md5=hashlib.md5(data, usedforsecurity=False).hexdigest())
            (self.pc / f"{idx}.bin").write_bytes(data)
            (self.pc / label).write_text(json.dumps(record), encoding="utf8")

    def test_clean_copy(self):
        report = manifests.run(self.pc, self.out)
        self.assertTrue(report["ok"])
        self.assertEqual(report["matched_bytes"], 3)
        self.assertNotIn("0.bin", (self.out/"summary.json").read_text())

    def test_detects_changes(self):
        (self.pc/"0.bin").unlink()
        (self.pc/"1.bin").write_bytes(b"long")
        (self.pc/"2.bin").write_bytes(b"x")
        report = manifests.run(self.pc, self.out)
        self.assertFalse(report["ok"])
        self.assertEqual(report["totals"], dict(missing=1, size_mismatch=1, digest_mismatch=1))

    def test_ambiguous_manifest(self):
        (self.pc/manifests.LISTS[1]).write_bytes((self.pc/manifests.LISTS[0]).read_bytes())
        with self.assertRaises(ValueError):
            manifests.run(self.pc, self.out)

    def test_cannot_write_inside_game(self):
        with self.assertRaises(ValueError):
            manifests.run(self.pc, self.pc/"output")

    def test_invalid_windows_path(self):
        for name in ["../outside", "file:stream", "file.", "foo\\bar"]:
            with self.assertRaises(ValueError):
                manifests.checked(self.pc, name)


class Reports(unittest.TestCase):
    def setUp(self):
        import r33_internal_report as report
        self.report = report
        tmp = tempfile.TemporaryDirectory()
        self.addCleanup(tmp.cleanup)
        self.folder = Path(tmp.name)
        self.ev = self.folder/"one.evidence.json"
        self.data = dict(history_requested="apis", source="internal-startup-subset",
                         temp_requested="internal", external_selected=False,
                         qa_close_requested=False, profile="configured", apk_sha256="b"*64)
        self.ev.write_text(json.dumps(self.data))
        (self.folder/"one.log").write_bytes(b"process_exit 2301\n")
        self.api = self.folder/"one.apis.json"
        self.api.write_text(json.dumps({"reports":[dict(exit="0x000008fd", stages={"top_level_shown":0})]}))

    def test_unknown_remains_unknown(self):
        row = self.report.summarize_runs(self.folder)
        self.assertEqual(row["public_media_absent_at_boundaries"], 0)
        self.assertIsNone(row["sessions"][0]["public_media"])
        self.assertEqual(row["sessions"][0]["stages"], {"top_level_shown":0})

    def test_conflicting_exit(self):
        self.api.write_text(json.dumps({"reports":[dict(exit="0x000000fd")]}))
        with self.assertRaises(ValueError):
            self.report.session(self.ev)

    def test_unverified_fresh_prefix(self):
        self.data["history_requested"] = "apis-fresh"
        self.ev.write_text(json.dumps(self.data))
        with self.assertRaises(ValueError):
            self.report.session(self.ev)
