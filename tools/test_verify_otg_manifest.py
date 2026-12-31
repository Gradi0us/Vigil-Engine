"""Offline coverage for the OTG integrity checker. No Android device required."""
import hashlib
import json
import shlex
import struct
import unittest
from copy import deepcopy

try:
    from . import verify_otg_manifest as otg
except ImportError:
    import verify_otg_manifest as otg


def entry(name, data=b"ok"):
    return json.dumps(dict(remoteName=name, fileSize=len(data),
                           md5=hashlib.md5(data).hexdigest().upper())).encode()


class OtgTests(unittest.TestCase):
    def setUp(self):
        self.folder = "/storage/ABCD-1234/Foo bar's Game"
        self.data = {"Việt/game.exe": b"ok", "bin/lib's $abc.dll": b"ok", "data/1.blk": b"ok"}
        self.manifest = b"\n".join(map(entry, self.data))
        self.calls = []
        self.copies = []

    def tool(self, command, timeout):
        args = shlex.split(command)
        self.assertEqual(args[:5], ["cd", self.folder, "||", "exit", "3;"])
        program = args[5]
        self.calls.append(program)
        if program.endswith("/sha256sum"):
            self.assertEqual(args[6:], ["pkg_version"])
            sha = hashlib.sha256(self.manifest).hexdigest()
            return f"{sha}  pkg_version\n".encode()
        self.assertEqual(args[-1], "2>/dev/null")
        if program.endswith("/stat"):
            self.assertEqual(args[6:8], ["-c", "%s %n"])
            return "".join(f"{len(self.data[k])} {k}\n" for k in args[8:-1] if k in self.data).encode()
        self.assertEqual(program, "/system/bin/md5sum")
        return "".join(f"{hashlib.md5(self.data[k]).hexdigest()}  {k}\n"
                       for k in args[6:-1] if k in self.data).encode()

    def run_check(self, policy="all", execute=None):
        return otg.compare(self.folder, self.manifest, policy, execute or self.tool,
                           lambda r: self.copies.append(deepcopy(r)))

    def test_policies_quotes_and_summary(self):
        for policy, n in (("all", 3), ("startup", 2), ("none", 0)):
            self.calls.clear()
            r = self.run_check(policy)
            self.assertEqual((r["size_ok"], r["digest_ok"], r["issues"]), (3, n, []))
            self.assertTrue(r["complete"])
            self.assertEqual(self.calls.count("/system/bin/sha256sum"), 2)
            self.assertNotIn(self.folder, json.dumps(r))

    def test_changed_and_missing(self):
        del self.data["Việt/game.exe"]
        self.data["data/1.blk"] = b"xx"
        r = self.run_check()
        self.assertEqual((r["size_ok"], r["digest_ok"]), (2, 1))
        self.assertEqual(sorted(x["reason"] for x in r["issues"]), ["mismatch", "unreadable", "unreadable"])

    def test_remount_or_update(self):
        def changed(command, timeout):
            b = self.tool(command, timeout)
            if "md5sum" in command:
                self.manifest += b"\n"
            return b
        with self.assertRaises(RuntimeError):
            self.run_check(execute=changed)
        self.assertTrue(self.copies)
        self.assertFalse(any(r["complete"] for r in self.copies))

    def test_optional_content_uses_own_snapshot(self):
        for name in ("Audio_English(US)_pkg_version", "beyond_pkg_version"):
            reads = []
            def run(command, timeout):
                if "sha256sum" in command:
                    reads.append(shlex.split(command)[6:])
                    return f"{hashlib.sha256(self.manifest).hexdigest()}  {name}\n".encode()
                return self.tool(command, timeout)
            result = otg.compare(self.folder, self.manifest, "all", run, lambda _: None,
                                 manifest_name=name)
            self.assertEqual(reads, [[name], [name]])
            self.assertTrue(result["complete"])
            self.assertEqual(result["digest_ok"], 3)
        for bad in ("../pkg_version", "-o_pkg_version", "a;id_pkg_version", "foo", ""):
            with self.assertRaises(ValueError):
                otg.compare(self.folder, self.manifest, "none", self.tool, lambda _: None,
                            manifest_name=bad)

    def test_invalid_inputs_never_run(self):
        for bad in ["a/../b", "/a", "-foo", "a//b", "a\nb", "a\\b", "./a", ""]:
            with self.assertRaises(ValueError):
                otg.entries(entry(bad))
        for data in (b"", b"{}", b"[]", entry("x") + b"\n" + entry("x"),
                     entry("ok").replace(b'"fileSize": 2', b'"fileSize": true')):
            self.manifest = data
            with self.assertRaises(ValueError):
                self.run_check()
        self.assertFalse(self.calls)

    def test_parse_rejects_duplicate_results(self):
        with self.assertRaises(RuntimeError):
            otg.parse_result(b"10 a\n10 a\n", ["a"], False)

    def test_bounded_batches(self):
        self.assertEqual(list(otg.batches(["a", "b"], sizes={"a": (1 << 30,), "b": (1,)})),
                         [["a"], ["b"]])

    def test_win32_read_only_index(self):
        name = "Việt/🌠.bin"
        data = otg.guest_index([entry(name), entry("nested/test.txt", b"")])
        converted = name.replace("/", "\\").encode("utf-16-le")
        self.assertEqual(data[:18], struct.pack("<4sIQH", b"VGM1", 2, 2, len(converted)//2))
        self.assertEqual(data[18:18+len(converted)], converted)
        for bad in ("con", "D:/bad", "x:stream", "CONOUT$.txt", "abc/nul.bin", "a/lpt1.",
                    "com1/file", "x. /y", "*", "a?/b", "x/.. "):
            with self.assertRaises(ValueError):
                otg.guest_index([entry(bad)])
        with self.assertRaises(ValueError):
            otg.guest_index([entry("abc"), entry("ABC")])
        with self.assertRaises(ValueError):
            otg.guest_index([])


if __name__ == "__main__":
    unittest.main()
