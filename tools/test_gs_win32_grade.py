import hashlib
import json
from pathlib import Path
import tempfile
import unittest
import zipfile

if __package__:
    from . import gs_win32_grade as qa
else:
    import gs_win32_grade as qa


def digest(raw):
    return hashlib.sha256(raw).hexdigest()


class GradeTest(unittest.TestCase):
    def setUp(self):
        tmp = tempfile.TemporaryDirectory()
        self.addCleanup(tmp.cleanup)
        self.root = Path(tmp.name)
        self.run = self.root / "S8second"
        self.run.mkdir()
        apk = self.root / "S8.apk"
        files, results = {}, {}
        with zipfile.ZipFile(apk, "w") as archive:
            for lib in qa.LIBS:
                archive.writestr("lib/arm64-v8a/" + lib, lib.encode())
                files[lib] = digest(lib.encode())
        self.data = {"apk": digest(apk.read_bytes()), "files": files, "results": results}
        self.add_probes({**qa.CORE, **qa.EXTRA})

    def add_probes(self, profiles):
        files, results = self.data["files"], self.data["results"]
        for base, (pattern, n32, n64) in profiles.items():
            for bits, n in ((32, n32), (64, n64)):
                stem = base + str(bits)
                if stem == "client_gsenv64":
                    stem = "client_gsenv"
                exe = stem + ".exe"
                pe = b"MZ" + bytes(58) + b"\x40\0\0\0PE\0\0" + (b"L\x01" if bits == 32 else b"d\x86")
                (self.root / exe).write_bytes(pe)
                files[exe] = digest(pe)
                for target in ("windows", "vivo"):
                    key = stem + "-" + target
                    log = pattern.format(bits=bits, n=n) + "\r\n"
                    if target == "vivo" and base == "gsipc":
                        log += ("[R182] ms=128 pid=34 ppid=32 tid=256 role=app image=worker ipc.exe "
                                "event=exit code=00000000\n"
                                f"[R182] ms=130 pid=32 ppid=31 tid=256 role=app image={exe} "
                                "event=exit code=00000000\n")
                    elif target == "vivo":
                        log += f"[R182] role=app image={exe} event=exit code=00000000\n"
                    (self.run / (key + ".log")).write_bytes(log.encode())
                    results[key] = {"rc": 0, "log_sha": digest(log.encode())}

    def grade(self, **kwargs):
        (self.run / "results.json").write_text(json.dumps(self.data), encoding="utf8")
        return qa.grade(self.run, **kwargs)

    def test_storage_checks_and_legacy_suite(self):
        self.add_probes(qa.STARTUP)
        self.add_probes(qa.STORAGE)
        self.assertEqual(4, sum(bool(x) for x in self.grade(platform="both", suite="storage").values()))
        def prepend(key, text):
            path = self.run / (key + ".log")
            data = text + path.read_bytes()
            path.write_bytes(data)
            self.data["results"][key]["log_sha"] = digest(data)
        for bits in (32, 64):
            for target in ("windows", "vivo"):
                prepend(f"gsclocks{bits}-{target}", f"gsclocks bits={bits}\n".encode())
        prepend("gswait32-windows", b"QA gswait mode=0 checks=240 errors=0\n")
        both = self.grade(platform="both", suite="combined")
        self.assertEqual(len(both), 68)
        self.assertFalse(any(both.values()))
        prepend("gsvolume64-vivo", b"QA GSVOLUME checks=74 errors=0\n")
        prepend("gsclocks32-windows", b"gsclocks bits=64\n")
        broken = self.grade(platform="both", suite="storage")
        self.assertEqual({"gsvolume64-vivo", "gsclocks32-windows"}, {k for k, v in broken.items() if v})
        self.assertFalse(any(self.grade(platform="both", suite="startup").values()))

    def test_clean_pair(self):
        grades = self.grade(platform="both")
        self.assertEqual(36, len(grades))
        self.assertFalse(any(grades.values()))
        self.assertEqual(10, len(self.grade(suite="core")))

    def test_failure_even_after_zero_failures(self):
        self.data["results"]["client_gsenv-vivo"]["rc"] = 5
        self.assertIn("rc=5", self.grade()["client_gsenv-vivo"])
        self.assertFalse(any(self.grade(platform="windows").values()))

    def test_expanded_pair_and_legacy_full(self):
        self.add_probes({"gsnumeric": ("gsnumeric arch={bits} checks=1008 failed=0", 1008, 1008)})
        grades = self.grade(platform="both", suite="expanded")
        self.assertEqual(40, len(grades))
        self.assertFalse(any(grades.values()))
        self.assertEqual(grades, self.grade(platform="both"))
        full = self.grade(platform="both", suite="full")
        self.assertEqual(36, len(full))
        self.assertEqual({f"gsnumeric{bits}-{target}" for bits in (32, 64)
                          for target in ("windows", "vivo")}, grades.keys() - full.keys())

    def test_expanded_requires_both_numeric_exes(self):
        grades = self.grade(suite="expanded")
        self.assertEqual({"gsnumeric32-vivo", "gsnumeric64-vivo"},
                         {k for k, errors in grades.items() if errors})
        for section, key in (("files", "gsnumeric32.exe"), ("results", "gsnumeric64-vivo")):
            with self.subTest(section=section):
                self.data[section][key] = None
                self.assertEqual(grades, self.grade())
                del self.data[section][key]

    def test_expanded_rejects_partial_or_wrong_arch_numeric(self):
        self.add_probes({"gsnumeric": ("gsnumeric arch={bits} checks={n} failed=0", 1007, 1008)})
        key = "gsnumeric64-windows"
        raw = b"gsnumeric arch=32 checks=1008 failed=0\r\n"
        (self.run / (key + ".log")).write_bytes(raw)
        self.data["results"][key]["log_sha"] = digest(raw)
        grades = self.grade(platform="both", suite="expanded")
        self.assertEqual({"gsnumeric32-vivo", "gsnumeric32-windows", key},
                         {k for k, errors in grades.items() if errors})
        self.assertFalse(any(self.grade(platform="both", suite="full").values()))

    def test_more_alone_and_extended(self):
        self.data["results"].clear()
        self.data["files"] = {lib: self.data["files"][lib] for lib in qa.LIBS}
        self.add_probes(qa.MORE)
        more = self.grade(platform="both", suite="more")
        self.assertEqual(12, len(more))
        self.assertFalse(any(more.values()))
        self.assertEqual(more, self.grade(platform="both"))
        self.assertEqual(40, sum(bool(v) for v in self.grade(platform="both", suite="extended").values()))
        self.add_probes(qa.EXPANDED)
        extended = self.grade(platform="both", suite="extended")
        self.assertEqual(52, len(extended))
        self.assertFalse(any(extended.values()))
        self.assertEqual(extended, self.grade(platform="both"))
        self.assertEqual(more, self.grade(platform="both", suite="more"))
        self.assertEqual(40, len(self.grade(platform="both", suite="expanded")))

    def test_startup_opt_in_requires_all_30_probes(self):
        self.add_probes(qa.EXTENDED)
        extended = self.grade(platform="both", suite="extended")
        missing = self.grade(platform="both", suite="startup")
        self.assertEqual(60, len(missing))
        self.assertEqual({f"{name}{bits}-{target}" for name in ("gsenvvar", "gsthreadinfo")
                          for bits in (32, 64) for target in ("windows", "vivo")},
                         {key for key, issues in missing.items() if issues})
        self.add_probes({
            "gsenvvar": ("gsenvvar bits={bits} checks=248 errors=0", 248, 248),
            "gsthreadinfo": ("GSTHREADINFO bits={bits} checks=212 failures=0", 212, 212),
        })
        self.assertFalse(any(self.grade(platform="both", suite="startup").values()))
        self.assertEqual(extended, self.grade(platform="both"))
        self.assertEqual(extended, self.grade(platform="both", suite="extended"))

    def test_startup_rejects_bad_results_on_either_platform(self):
        self.add_probes(qa.STARTUP)
        faults = {
            "gsenvvar32-windows": (b"bits=32", b"bits=64"),
            "gsenvvar64-vivo": (b"checks=248", b"checks=247"),
            "gsthreadinfo32-vivo": (b"failures=0", b"failures=52"),
            "gsthreadinfo64-windows": (b"checks=212", b"checks=211"),
        }
        for key, (before, after) in faults.items():
            path = self.run / (key + ".log")
            raw = path.read_bytes().replace(before, after)
            path.write_bytes(raw)
            self.data["results"][key]["log_sha"] = digest(raw)
        grades = self.grade(platform="both", suite="startup")
        self.assertEqual(set(faults), {key for key, issues in grades.items() if issues})
        self.assertFalse(any(self.grade(platform="both", suite="extended").values()))

    def test_partial_extension_triggers_entire_extended_suite(self):
        for section, key in (("files", "gspath32.exe"), ("results", "gsipc64-windows")):
            with self.subTest(section=section):
                self.data[section][key] = None
                grades = self.grade()
                self.assertEqual(26, len(grades))
                self.assertEqual(8, sum(bool(v) for v in grades.values()))
                del self.data[section][key]

    def test_more_enforces_counts_arch_and_digests(self):
        self.add_probes({
            "gspath": ("gspath arch={bits} checks={n} failed=0", 94, 95),
            "gsnetevents": ("gsnetevents bits=64 checks={n} errors=0", 339, 339),
            "gsipc": ("PASS gsipc bits={bits} rounds=4 checks={n} errors=0", 68, 67),
        })
        self.data["files"]["gspath64.exe"] = "0" * 64
        self.data["results"]["gsipc32-vivo"]["log_sha"] = "0" * 64
        self.data["results"]["gsnetevents64-windows"]["rc"] = 1
        grades = self.grade(platform="both", suite="more")
        self.assertEqual({"gsipc32-windows", "gsnetevents64-vivo"},
                         {k for k, errors in grades.items() if not errors})

    def test_ipc_requires_successful_linked_exits_in_order(self):
        self.add_probes(qa.MORE)
        key = "gsipc64-vivo"
        path = self.run / (key + ".log")
        summary, worker, parent = path.read_bytes().splitlines(keepends=True)
        for invalid in (
            parent, worker, parent + worker, worker + worker + parent,
            worker.replace(b"00000000", b"00000001") + parent,
            worker + parent.replace(b"00000000", b"c0000005"),
            worker.replace(b"ppid=32", b"ppid=30") + parent,
            worker.replace(b"pid=34", b"pid=32") + parent,
            worker.replace(b"pid=34", b"pid=0") + parent,
            worker + parent.replace(b"ppid=31", b"ppid=34"),
            worker + parent.replace(b"ppid=31 ", b""),
            worker.replace(b"worker ipc", b"unexpected") + parent,
            worker + parent.replace(b"gsipc64", b"gsipc32"),
            worker + b"FAIL gsipc worker\n" + parent,
            worker + parent + b"[R182] event=exit\n",
        ):
            with self.subTest(invalid=invalid):
                raw = summary + invalid
                path.write_bytes(raw)
                self.data["results"][key]["log_sha"] = digest(raw)
                self.assertTrue(self.grade(suite="more")[key])

    def test_non_ipc_still_rejects_extra_worker(self):
        self.add_probes(qa.MORE)
        key = "gspath32-vivo"
        path = self.run / (key + ".log")
        worker = (self.run / "gsipc32-vivo.log").read_bytes().splitlines(keepends=True)[1]
        raw = worker + path.read_bytes()
        path.write_bytes(raw)
        self.data["results"][key]["log_sha"] = digest(raw)
        self.assertIn("missing, duplicate or failed guest exit", self.grade(suite="more")[key])

    def test_corrupt_inputs(self):
        (self.run / "gsloader64-vivo.log").unlink()
        (self.root / "gsquery32.exe").unlink()
        self.data["files"]["gsdisplay32.exe"] = "f" * 64
        self.data["results"]["gsloader32-vivo"]["log_sha"] = None
        del self.data["results"]["client_gsenv-vivo"]
        grades = self.grade()
        self.assertEqual(5, sum(bool(errors) for errors in grades.values()))
        self.data["files"]["libvigilrun.so"] = "a" * 64
        self.assertTrue(all(self.grade().values()))
        self.data["apk"] = ""
        self.assertIn("APK SHA-256 mismatch", self.grade()["gsreg32-vivo"])

    def test_wrong_architecture_even_without_bits_in_log(self):
        wrong = (self.root / "gsdisplay64.exe").read_bytes()
        (self.root / "gsdisplay32.exe").write_bytes(wrong)
        self.data["files"]["gsdisplay32.exe"] = digest(wrong)
        self.assertIn("expected 32-bit x86 PE", self.grade()["gsdisplay32-vivo"])

    def test_valid_sha_cannot_hide_faults(self):
        for key, before, after in (
            ("gsloader64-vivo", "checks=83", "checks=72"),
            ("gsquery32-vivo", "bits=32", "bits=64"),
            ("gsloop64-vivo", "checks=111", "checks=25"),
            ("gsnls32-vivo", "failed=0", "failed=73"),
            ("gstime64-vivo", "code=00000000", "code=c0000005"),
            ("gsreg32-vivo", "", "vigil: ngoại lệ c0000005 không ai xử lý\n"),
            ("gsreg64-vivo", "", "[R182] event=unhandled code=c0000005\n"),
            ("gswait64-vivo", "", "PASS gswait bits=64 cycles=24 checks=784 errors=0\n"),
            ("gsdisplay32-vivo", "event=exit", "event=start"),
        ):
            with self.subTest(key=key):
                path = self.run / (key + ".log")
                raw = path.read_bytes()
                raw = raw.replace(before.encode(), after.encode()) if before else raw + after.encode()
                path.write_bytes(raw)
                self.data["results"][key]["log_sha"] = digest(raw)
                self.assertTrue(self.grade()[key])


if __name__ == "__main__":
    unittest.main()
