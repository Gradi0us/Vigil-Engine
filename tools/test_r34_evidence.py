"""R34 saved evidence and mount receipts, without a device or live server."""
import base64
import hashlib
import json
from pathlib import Path
import struct
import tempfile
from types import SimpleNamespace
import unittest

if __package__:
    from . import r34_usb as usb, r34_report as report
else:
    import r34_usb as usb
    import r34_report as report


class FakeDevice:
    def __init__(self):
        self.values = {}
        self.calls = []

    def ensure(self, base):
        if not usb.PREFIX.fullmatch(base):
            raise ValueError("invalid session")

    def app(self, script):
        self.calls.append(script)
        return self.values[script.rsplit("/", 1)[1]]


class MountChecks(unittest.TestCase):
    def setUp(self):
        self.device = FakeDevice()
        self.base = usb.BASE + "a1b2c3d4" * 2
        self.server = SimpleNamespace(usb_port=25000, requests=1, bytes_sent=1)
        self.device.values["ready"] = b"525 25000 3 1\n"

    def receipt(self):
        return usb.mounted(self.device, self.server, self.base, 3, 1)

    def test_mount(self):
        self.assertEqual(self.receipt(), 525)

    def test_wrong_or_missing_receipt(self):
        for value in (b"", b"0 25000 3 1", b"525 25001 3 1", b"525 25000 3 0",
                      b"525 25000 2 1", b"525 25000 3 1 more", b"x 25000 3 1"):
            with self.subTest(value=value):
                self.device.values["ready"] = value
                with self.assertRaises(RuntimeError):
                    self.receipt()

    def test_no_transfer(self):
        for key in ("requests", "bytes_sent"):
            setattr(self.server, key, 0)
            with self.assertRaises(RuntimeError):
                self.receipt()
            setattr(self.server, key, 1)

    def test_invalid_path_is_never_passed_to_shell(self):
        self.base += "/../another"
        with self.assertRaises(ValueError):
            self.receipt()
        self.assertFalse(self.device.calls)

    def test_index_is_checked(self):
        store = SimpleNamespace(rows=[1, 2, 3], snapshot=b"J",
                                write_index=lambda path: path.write_bytes(b"index"))
        self.device.values.update(snapshot=b"4a", **{"usb.vgi": base64.b64encode(b"index")})
        for raw in (b"", b"\0", struct.pack("<I", 3), struct.pack("<II", 1, 1),
                    struct.pack("<II", 2, 1)):
            self.device.values["remote"] = base64.b64encode(raw)
            with self.assertRaises(ValueError):
                usb.verify_stage(self.device, store, self.base)
        self.device.values["remote"] = base64.b64encode(struct.pack("<II", 0, 2))
        self.assertEqual(usb.verify_stage(self.device, store, self.base), [0, 2])
        self.device.values["usb.vgi"] = base64.b64encode(b"changed")
        with self.assertRaises(ValueError):
            usb.verify_stage(self.device, store, self.base)


class SavedRuns(unittest.TestCase):
    def setUp(self):
        temp = tempfile.TemporaryDirectory()
        self.addCleanup(temp.cleanup)
        self.folder = Path(temp.name)
        self.runs = self.folder / "B3" / "runs"
        self.runs.mkdir(parents=True)
        (self.runs.parent / "engine.apk").write_bytes(b"apk")
        self.put(self.folder / "vol-game.json", dict(copied=6037, remote=2700,
                 local_bytes=1, remote_bytes=1, seconds=1))
        sample = b"r34_io bits=64 errors=0\n"
        (self.folder / "iotestb32583.log").write_bytes(sample)
        self.put(self.folder / "iotestb32583.json",
                 dict(log_sha=hashlib.sha256(sample).hexdigest(), requests=10,
                      transferred=8388732, rc=0, issues=[], rows=[sample.decode().strip()]))
        for name in ("local", "connected", "trace"):
            remote = name != "local"
            self.put(self.runs / (name + ".evidence.json"), dict(
                apk_sha256=hashlib.sha256(b"apk").hexdigest(), build=675,
                temp_requested="internal", external_selected=False,
                public_media_mounted_at_boundaries=False, qa_close_requested=False,
                effective_flags={}, history_requested="on",
                source="usb-private" if remote else "internal-startup-subset"))
            marker = "[USB] ready entries=8733 remote=2700\n" if remote else ""
            (self.runs / (name + ".log")).write_text(marker + "process_exit 2301\n")
            self.put(self.runs / (name + ".usb.json"), dict(
                exit=[2301], usb=remote, closed=False, flags={}, requests=int(remote),
                transferred=int(remote), confirmed=remote, game_requests=0, game_bytes=0))

    @staticmethod
    def put(path, data):
        path.write_text(json.dumps(data), encoding="utf8")

    def test_check_byte_is_excluded(self):
        rows = report.summarize(self.folder)["sessions"]
        self.assertEqual([r["extra_bytes"] for r in rows if "extra_bytes" in r], [0, 0])

    def test_do_not_count_an_unmounted_game(self):
        (self.runs / "trace.log").write_text("process_exit 2301\n")
        with self.assertRaises(ValueError):
            report.summarize(self.folder)

    def test_reject_conflicting_exit(self):
        (self.runs / "local.log").write_text("process_exit 0\n")
        with self.assertRaises(ValueError):
            report.summarize(self.folder)

    def test_reject_missing_summary(self):
        (self.runs / "connected.usb.json").unlink()
        with self.assertRaises(ValueError):
            report.summarize(self.folder)


if __name__ == "__main__":
    unittest.main()
