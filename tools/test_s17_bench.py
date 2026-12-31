"""Offline S17 capture tests using synthetic guest logs and raw-byte digests."""
from contextlib import redirect_stderr, redirect_stdout
import hashlib
from io import StringIO
import json
from pathlib import Path
from tempfile import TemporaryDirectory
import unittest

if __package__:
    from . import s17_bench
else:
    import s17_bench


class TestS17(unittest.TestCase):
    def setUp(self):
        temp = TemporaryDirectory()
        self.addCleanup(temp.cleanup)
        self.root = Path(temp.name)
        self.results = {}
        for arch, bits in (("x64", 64), ("x86", 32)):
            hashes = "68c22acf ea5d1c65 9d2b4f88 57d89196 37c1af8d".split()
            cpu = [f"S17_CPU width={bits} controls=65536 errors=0"]
            cpu += [f"S17_CPU sample={i} iterations=1048576 hash={h} us={us}"
                    for i, (h, us) in enumerate(zip(hashes, (90, 7, 3, 6, 4)))]
            self.capture("s17_cpu_" + arch, cpu + ["S17_CPU DONE errors=0"])
            fs = [f"FS17 exact n=4096 sum=28672 us={us}" for us in (17, 10, 12)]
            self.capture("s17_fs_" + arch, fs + [f"FS17 bits={bits} OK"])
            self.capture("s17_media-" + arch, ["QA MEDIA checks=5757 errors=0"])

    def capture(self, program, lines):
        lines += [f"[R182] role=app image={program}.exe event=exit code=00000000",
                  "[R185] first_error=kernel32.GetModuleHandleExW kind=W code=0000007e"]
        self.write_log(program + "-vivo", "\r\r\n".join(lines).encode())

    def write_log(self, key, raw):
        (self.root / (key + ".log")).write_bytes(raw)
        self.results[key] = dict(rc=0, log_sha=hashlib.sha256(raw).hexdigest())
        self.save_manifest()

    def save_manifest(self):
        (self.root / "results.json").write_text(json.dumps(dict(results=self.results)))

    def test_valid(self):
        rows = s17_bench.summarize(self.root)
        self.assertEqual(len(rows), 6)
        self.assertIn("s17_cpu_x64-vivo samples=5 median_us=6", rows)
        self.assertIn("s17_fs_x86-vivo samples=3 median_us=12", rows)
        self.assertIn("s17_media-x86-vivo checks=5757 errors=0", rows)

    def test_legacy_media_requires_explicit_choice_and_matching_architectures(self):
        self.capture("s17_media-x64", ["QA MEDIA checks=2237 errors=0"])
        with self.assertRaisesRegex(ValueError, "checks=5757"):
            s17_bench.summarize(self.root)
        with self.assertRaisesRegex(ValueError, "s17_media-x86-vivo"):
            s17_bench.summarize(self.root, legacy_media=True)
        self.capture("s17_media-x86", ["QA MEDIA checks=2237 errors=0"])
        out = StringIO()
        with redirect_stdout(out):
            self.assertEqual(s17_bench.main(["--legacy-media", str(self.root)]), 0)
        self.assertIn("(legacy media)", out.getvalue())
        self.assertEqual(out.getvalue().count("checks=2237 errors=0"), 2)

    def test_invalid_guest_even_with_matching_digest(self):
        for key, old, new in (
            ("s17_cpu_x64-vivo", b"68c22acf", b"00000000"),
            ("s17_cpu_x64-vivo", b"width=64", b"width=32"),
            ("s17_cpu_x64-vivo", b"sample=2", b"sample=1"),
            ("s17_cpu_x64-vivo", b"DONE errors=0", b"DONE errors=1"),
            ("s17_fs_x86-vivo", b"sum=28672", b"sum=1"),
            ("s17_fs_x86-vivo", b"FS17 exact", b""),
            ("s17_fs_x86-vivo", b"us=17", b"us=0"),
            ("s17_fs_x86-vivo", b"bits=32 OK", b"bits=32 FAIL"),
            ("s17_media-x64-vivo", b"checks=5757", b"checks=5756"),
            ("s17_media-x64-vivo", b"errors=0", b"errors=1"),
            ("s17_media-x64-vivo", b"exit code=00000000", b"exit code=00000001"),
        ):
            with self.subTest(key=key, old=old):
                raw = (self.root / (key + ".log")).read_bytes()
                self.write_log(key, raw.replace(old, new, 1))
                with self.assertRaisesRegex(ValueError, key):
                    s17_bench.summarize(self.root)
                self.write_log(key, raw)

    def test_partial_capture_requires_explicit_choice(self):
        del self.results["s17_media-x64-vivo"]
        self.save_manifest()
        with self.assertRaisesRegex(ValueError, "s17_media-x64-vivo"):
            s17_bench.summarize(self.root)
        self.assertEqual(len(s17_bench.summarize(self.root, timings_only=True)), 4)

    def test_manifest(self):
        key = "s17_media-x86-vivo"
        for item in (dict(rc=9), dict(rc=False), dict(rc=0, log_sha="invalid"), None):
            self.results[key] = item
            self.save_manifest()
            with self.assertRaisesRegex(ValueError, key):
                s17_bench.summarize(self.root)

    def test_cli_keeps_valid_directories_and_returns_failure(self):
        out, err = StringIO(), StringIO()
        with redirect_stdout(out), redirect_stderr(err):
            status = s17_bench.main([str(self.root / "missing"), str(self.root)])
        self.assertEqual(status, 1)
        self.assertIn("FAIL", err.getvalue())
        self.assertIn("PASS", out.getvalue())


if __name__ == "__main__":
    unittest.main()
