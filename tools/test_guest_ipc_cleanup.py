"""Offline ADB command and cleanup contracts. No devices or Windows guests needed."""
import contextlib
import io
import json
import os
from pathlib import Path
import re
import subprocess
import sys
import tempfile
import unittest
from unittest.mock import patch
import zipfile

import compare_r20
import diff_android27
import r20_driver_lab
import reference19


class GuestIPC(unittest.TestCase):
    def setUp(self):
        temp = tempfile.TemporaryDirectory()
        self.addCleanup(temp.cleanup)
        self.out = Path(temp.name)
        self.calls = []
        self.fail = False
        self.ref = "/data/local/tmp/vigil-ref-123456789abc"
        stack = contextlib.ExitStack()
        self.addCleanup(stack.close)
        stack.enter_context(contextlib.redirect_stdout(io.StringIO()))
        stack.enter_context(patch.object(subprocess, "run", self.run_command))
        stack.enter_context(patch.object(subprocess, "check_output", self.output))

    def output(self, args, **kwargs):
        self.calls.append(args)
        if "realpath" in args:
            return args[-1].encode()
        if args[-1].startswith("sha256sum $("):
            return diff_android27.sha(self.apk.read_bytes()).encode()
        if "sha256sum" in args:
            return diff_android27.sha(b"lib").encode()
        if "sha256sum " in args[-1]:
            return b"hash vgwdk.exe\n"
        return b""

    def run_command(self, args, **kwargs):
        self.calls.append(args)
        stdout = b"CASE value 1\n"
        if "-T" in args:
            if self.fail:
                raise subprocess.TimeoutExpired(args, kwargs["timeout"])
            if "vgwdk.exe" in args[-1]:
                kwargs["stdout"].write(b"WDK PASS cycle=100 reads=10000 cancels=1000 failed=0")
            match = re.search(r"ref(\d+)\.exe", args[-1])
            if match:
                stdout = f"QA{match[1]} ok\n".encode()
        return subprocess.CompletedProcess(args, 0, stdout, b"")

    def verify(self, count):
        seen = set()
        for i, args in enumerate(self.calls):
            if "-T" not in args or "timeout " not in args[-1]:
                continue
            cmd = args[-1]
            self.assertEqual(cmd.count("VIGIL_RUN="), 1)
            ipc = re.search(r"VIGIL_RUN=(\S+)", cmd)[1]
            self.assertNotIn(ipc, seen)
            seen.add(ipc)
            d = ipc.removesuffix("/ipc")
            self.assertTrue(d.startswith("/data/local/tmp/"))
            self.assertNotEqual(d, self.ref)
            self.assertIn(f"--root {d}/c ", cmd)
            self.assertIn("VIGIL_CHILD=", cmd)
            self.assertTrue(any(a[-1] == d and "mkdir" in a for a in self.calls[:i]))
            self.assertEqual(self.calls[i+1][-4:], ["rm", "-r", "--", d])
        self.assertEqual(len(seen), count)

    def reference(self):
        argv = ["reference19.py", str(self.out), "--runtime", str(self.out), "--serial",
                "fixture", "--keep-device-root"]
        with patch.object(sys, "argv", argv), patch.object(reference19, "SUITES", {"ref19core": 1}):
            return reference19.main()

    def test_reference_kept_runtime(self):
        self.assertEqual(self.reference(), 0)
        self.verify(2)
        self.assertEqual(sum("rm" in a for a in self.calls), 2)
        self.assertTrue(all(a[:3] == ["adb", "-s", "fixture"] for a in self.calls if a[0] == "adb"))

    def test_reference_timeout(self):
        self.fail = True
        self.assertEqual(self.reference(), 1)
        self.verify(2)

    def compare(self):
        for n in range(649, 655):
            (self.out / f"ref{n}.txt").write_text(f"QA{n} ok\n")
        with patch.object(sys, "argv", ["compare_r20.py", str(self.out), self.ref, "--system"]):
            return compare_r20.main()

    def test_compare_preserves_shared_runtime(self):
        self.assertEqual(self.compare(), 0)
        self.verify(12)
        self.assertFalse(any("rm" in a and self.ref == a[-1] for a in self.calls))

    def test_compare_timeout(self):
        self.fail = True
        with self.assertRaises(subprocess.TimeoutExpired):
            self.compare()
        self.verify(1)

    def test_compare_no_cleanup_on_mkdir_collision(self):
        def collide(args, **kwargs):
            if "mkdir" in args:
                raise subprocess.CalledProcessError(1, args)
            return self.run_command(args, **kwargs)
        with patch.object(subprocess, "run", collide), self.assertRaises(subprocess.CalledProcessError):
            self.compare()
        self.assertFalse(any("rm" in a for a in self.calls))

    def diff(self):
        self.apk = self.out / "app.apk"
        with zipfile.ZipFile(self.apk, "w") as apk:
            for name in ("libvigilrun.so", "libvigilengine.so"):
                apk.writestr("lib/arm64-v8a/" + name, b"lib")
        (self.out / "ref655.exe").write_bytes(b"exe")
        ref = self.out / "ref.json"
        ref.write_text(json.dumps({"655": {"sha256": diff_android27.sha(b"exe"),
                                           "windows": {"status": "PASS", "rows": ["QA655 ok"]}}}))
        with patch.object(diff_android27, "CASES", (655,)):
            return diff_android27.check(self.out, self.apk, ref)["tests"][655]["status"]

    def test_diff_success(self):
        self.assertEqual(self.diff(), "PASS")
        self.verify(1)

    def test_diff_timeout(self):
        self.fail = True
        self.assertEqual(self.diff(), "TIMEOUT")
        self.verify(1)

    def wdk(self):
        with patch.dict(os.environ, TEMP=str(self.out)), patch.multiple(
                r20_driver_lab, out=self.out, kit_prefix="r315-", label_prefix="wdk-", create=True):
            return r20_driver_lab.test(15)

    def test_wdk_smoke_and_stress(self):
        self.assertTrue(self.wdk())
        self.verify(2)

    def test_wdk_timeout(self):
        self.fail = True
        with self.assertRaises(subprocess.TimeoutExpired):
            self.wdk()
        self.verify(1)


if __name__ == "__main__":
    unittest.main()
