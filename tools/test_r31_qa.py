"""Offline tests for tools/r31_qa.py. No adb, device, compiler or APK needed."""
import unittest
import subprocess
from pathlib import Path
from tempfile import TemporaryDirectory
from types import SimpleNamespace
from unittest.mock import patch
from zipfile import ZipFile
import r31_qa as qa


class TestAndroidIPC(unittest.TestCase):
    def setUp(self):
        temp = TemporaryDirectory()
        self.addCleanup(temp.cleanup)
        self.out = Path(temp.name)
        self.args = SimpleNamespace(apk=self.out/"probe.apk", exe_dir=self.out, serial="stub",
                                    cases=["ref716"], windows=True, rounds=2, timeout=10,
                                    manifest=None, diagnostic_raster16=False)
        self.report = dict(cases={}, runs={})
        with ZipFile(self.args.apk, "w") as apk:
            for lib in qa.LIBS:
                apk.writestr("lib/arm64-v8a/"+lib, lib.encode())
        (self.out/"ref716.exe").write_bytes(b"ref716.exe")
        self.ipc = []
        self.live = set()
        self.roots = []
        self.remote = None
        self.log = ("[R31CAP] vendor=1 driver=2 device=3 api=4 required=511 native=509 partial=2 "
                    "missing=2 selected=45056 threads=1024\n"
                    "QA716 level=b000 checks=1872 failures=0 blocked=0\n")

    def control(self, command, **kwargs):
        self.assertEqual(command[:3], ["adb", "-s", "stub"])
        cmd = command[3:]
        if cmd[:2] == ["shell", "mkdir"]:
            if self.remote is None:
                self.remote = cmd[-1]
                self.assertRegex(self.remote, r"^/data/local/tmp/vigil-r31-[a-f0-9]{32}$")
            elif cmd[2:4] == ["-m", "700"]:
                self.assertFalse(self.live)
                self.assertTrue(cmd[-1].startswith(self.remote+"/ipc-"))
                self.assertNotIn(cmd[-1], self.ipc)
                self.ipc.append(cmd[-1])
                self.live.add(cmd[-1])
        elif cmd[:3] == ["shell", "rm", "-rf"]:
            if cmd[-1] == self.remote:
                self.assertFalse(self.live)
                self.remote = None
            else:
                self.live.remove(cmd[-1])
        elif "sha256sum" in cmd[-1]:
            return "".join(f"{qa.sha(n.encode())}  {n}\n" for n in (*qa.LIBS,"ref716.exe")).encode()
        return b""

    def probe(self, rc=0):
        def execute(command, host, timeout):
            if command[0] != "adb":
                self.assertFalse(self.live)
                return 0, self.log
            self.assertEqual(self.live, {self.ipc[-1]})
            words = command[-1].split()
            self.assertIn("VIGIL_RUN="+self.ipc[-1], words)
            self.assertIn("VIGIL_SHARED_EVENTS=1", words)
            self.roots.append(words[words.index("--root")+1])
            if isinstance(rc, Exception):
                raise rc
            return rc, self.log
        with patch.object(qa.subprocess, "check_output", side_effect=self.control), \
             patch.object(qa, "execute", side_effect=execute), patch("builtins.print"):
            qa.run(self.args, self.report, self.out)

    def test_isolated_ipc_preserves_warm_guest(self):
        self.probe()
        self.assertIsNone(self.remote)
        self.assertEqual(len(self.ipc), 4)
        self.assertEqual(self.roots[::2], self.roots[1::2])
        self.assertNotEqual(self.roots[0], self.roots[2])
        self.assertEqual(len(self.report["runs"]), 8)
        self.assertTrue(all(r["ok"] for r in self.report["runs"].values()))

    def test_ipc_removed_after_timeout_without_promoting_result(self):
        self.probe(124)
        self.assertIsNone(self.remote)
        self.assertEqual(len(self.ipc), 4)
        for result in self.report["runs"].values():
            self.assertEqual(result["ok"], result["target"]=="windows")

    def test_ipc_removed_after_launch_error(self):
        with self.assertRaisesRegex(OSError, "launch interrupted"):
            self.probe(OSError("launch interrupted"))
        self.assertEqual(len(self.ipc), 1)
        self.assertFalse(self.live)
        self.assertIsNone(self.remote)


    def test_exclusive_requires_windows_before_device_access(self):
        self.args.windows = False
        for name in ("ref722","ref723","ref724","ref725"):
            self.args.cases = [name]
            with self.subTest(name=name), self.assertRaisesRegex(ValueError,"--windows"):
                self.probe()
            self.assertIsNone(self.remote)


class TestExclusive(unittest.TestCase):
    caps = ("[R31CAP] vendor=1 driver=2 device=3 api=4 required=511 native=511 partial=0 "
            "missing=0 selected=45312 threads=1024 top=45312\n")
    logs = {
        "ref722":"QA722 level=b100 checks=180 failures=0 blocked=0 probe=0\n",
        "ref723":("QA723 request=b100 control=0 hr=00000000 selected=b100\n"
                  "QA723 counter=20 data=72300011,72300112,72300213\n"
                  "QA723 level=b100 checks=25 failures=0 blocked=0\n"),
        "ref724":("QA724 requested=b100\n"
                  "QA724 pass=0 slots=64 reversed=0 raster=depth failed=0\n"
                  "QA724 pass=1 slots=63 reversed=0 raster=color failed=0\n"
                  "QA724 pass=2 slots=64 reversed=1 raster=depth failed=0\n"
                  "QA724 pass=3 slots=63 reversed=1 raster=color failed=0\n"
                  "QA724 level=b100 checks=1346 failures=0 blocked=0\n"),
        "ref725":("QA725 requested=b100 probe=0\n"
                  "QA725 pass=0 srv=128 reversed=0 failed=0\n"
                  "QA725 pass=1 srv=128 reversed=1 failed=0\n"
                  "QA725 level=b100 checks=1062 failures=0 blocked=0 probe=0\n"),
    }

    def test_paired_strict_runs(self):
        for name, log in self.logs.items():
            case = qa.CASES[name]
            win = qa.grade(case,log,0,False)
            self.assertTrue(win["ok"],win["errors"])
            self.assertTrue(win["buffer_sha256"])
            android = self.caps + log + f"[R182] role=app image={name}.exe event=exit code=00000000\n"
            self.assertTrue(qa.grade(case,android,0,True,win["readback"])["ok"])
            for oracle in (None,[],[dict(other=True)]):
                self.assertFalse(qa.grade(case,android,0,True,oracle)["ok"])
            for bad in (self.caps+android,android.replace("code=00000000","code=00000100"),
                        android.replace("event=exit","event=image"),android.replace("role=app","role=helper")):
                self.assertFalse(qa.grade(case,bad,0,True,win["readback"])["ok"])
            for rc in (1,4,124,137,-1):
                self.assertFalse(qa.grade(case,log,rc,False)["ok"])
                self.assertFalse(qa.grade(case,android,rc,True,win["readback"])["ok"])
            for bad in (log.replace("b100","b000"),log.replace("failures=0","failures=1"),
                        log.replace("blocked=0","blocked=1"),log.replace("blocked=0",""),
                        log+log,log+"--fl110",log+"--probe",log+"VIGIL_R31_RASTER16=1",
                        log+"[R31_RASTER16]",log+"diagnostic=1",log+"  FAIL"):
                with self.subTest(name=name,bad=bad):
                    self.assertFalse(qa.grade(case,bad,0,False)["ok"])

    def test_bad_readback_and_controls(self):
        for name, changes in {
            "ref722":[("probe=0","probe=1"),("probe=0",""),("checks=180","checks=18")],
            "ref723":[("control=0","control=1"),("request=b100","request=b000"),
                      ("hr=00000000","hr=80070057"),("selected=b100","selected=b000"),
                      ("counter=20","counter=19"),("72300011","72300012"),
                      ("72300112","72300212"),("72300213","72300213,00000000")],
            "ref724":[("requested=b100","requested=b000"),("pass=1","pass=0"),
                      ("slots=64","slots=63"),("reversed=1","reversed=0"),
                      ("raster=depth","raster=color"),("failed=0","failed=1"),
                      ("checks=1346","checks=1345")],
            "ref725":[("requested=b100","requested=b000"),("pass=1","pass=0"),
                      ("srv=128","srv=127"),("reversed=1","reversed=0"),
                      ("failed=0","failed=1"),("checks=1062","checks=1061"),
                      ("probe=0","probe=1"),("probe=0","")],
        }.items():
            for old,new in changes:
                with self.subTest(name=name,old=old,new=new):
                    bad = self.logs[name].replace(old,new)
                    self.assertFalse(qa.grade(qa.CASES[name],bad,0,False)["ok"])

    def test_ref725_requires_guest_exit_and_rejects_probe(self):
        spec = qa.CASES["ref725"]
        log = self.logs["ref725"]
        oracle = qa.grade(spec,log,0,False)
        self.assertIsNone(oracle["raster_words_sha256"])
        self.assertEqual(len(oracle["readback"]),2)
        end = "[R182] role=app image=ref725.exe event=exit code=00000000\n"
        probe = log.replace("b100","b000").replace("probe=0","probe=1")
        for bad in (log, log+end*2, log+end.replace("ref725","ref724"), probe+end,
                    log.replace("probe=0","probe=1",1)+end,
                    log.replace("blocked=0 probe=0","blocked=0 probe=1")+end):
            with self.subTest(bad=bad):
                self.assertFalse(qa.grade(spec,self.caps+bad,0,True,oracle["readback"])["ok"])

    def test_ticket_order_is_not_vertex_order(self):
        case = qa.CASES["ref723"]
        log = self.logs["ref723"]
        oracle = qa.grade(case,log,0,False)["readback"]
        phone = self.caps + log.replace("72300011,72300112,72300213","72300013,72300111,72300212")
        self.assertTrue(qa.grade(case,phone,0,True,oracle)["ok"])


class TestEvidence(unittest.TestCase):
    def setUp(self):
        self.spec = dict(tag="QA700", checks=14, passes=1, stages=qa.STAGES)
        self.log = (
            "[R31CAP] vendor=1 driver=2 device=3 api=4 required=511 native=509 partial=2 "
            "missing=2 selected=45056 threads=1024\n" +
            "".join(f"QA700 stage={s} hr=00000000\n" for s in qa.STAGES) +
            "QA700 pass=0 vs=1 hs=1 ds=1 gs=1 mask=15 color=ff count=1 tickets=1\n"
            "QA700 level=b000 checks=14 failures=0 blocked=0\n"
        )

    def test_preserve_targets(self):
        case = qa.CASES["ref716"]
        log = "QA716 level=b000 checks=1872 failures=0 blocked=0"
        for level in ("b000", "b100"):
            self.assertTrue(qa.grade(case, log.replace("b000", level), 0, False)["ok"])
        for old, new in (("1872", "72"), ("failures=0", "failures=29"),
                         ("blocked=0", ""), ("b000", "a100")):
            self.assertFalse(qa.grade(case, log.replace(old, new), 0, False)["ok"])

    def test_extended_stages(self):
        draws = [f"draw={i} counters=1,1,1 pixel=1afed0b9" for i in range(4)]
        patches = [
            "15 34 00000000 ffff", "15 10 c00003ff ffff",
            "23 4294967294 00000000 0000", "23 4294967294 00000000 0000",
            "23 10 00000000 ffff", "23 2 c0000003 ffff",
            "71 94 00000000 ffff", "71 30 ffffffff ffff",
            "527 85 00000000 ffff", "527 27 c7ffffff ffff",
            "55 214 00000000 ffff", "55 70 ffffffff ffff"]
        passes = [f"pass={i} hs={h} ds={d} tickets={t} pixels={p}"
                  for i, (h,d,t,p) in enumerate(s.split() for s in patches)]
        shaders = [f"gs={s} hr=00000000" for s in "add3 ids4 prim5 xor2 xor3 ticket2 line2 adj3".split()]
        for n, checks, details, field in [(717,144,draws,"1,1,1"), (718,72,passes,"c00003ff"),
                                           (719,384,shaders,"00000000")]:
            case = qa.CASES[f"ref{n}"]
            log = "".join(f"QA{n} {s}\n" for s in details) + f"QA{n} level=b000 checks={checks} failures=0 blocked=0"
            baseline = qa.grade(case,log.replace("b000","b100"),0,False)
            self.assertTrue(baseline["ok"])
            self.assertTrue(qa.grade(case, self.log.splitlines()[0]+"\n"+log,0,True,baseline["readback"])["ok"])
            for bad in (log.split("\n",1)[1], log.replace(field,"bad"), log.replace("blocked=0",""),
                        log.replace("b000","a100"), log.replace(f"checks={checks}", "checks=1")):
                self.assertFalse(qa.grade(case,bad,0,False)["ok"])

    def test_raster_levels(self):
        case = qa.CASES["ref720"]
        def samples(n, values):
            rows = []
            for k, value in enumerate(values):
                words = ["0",value,value,"0"] if k == 4 else [value]*4
                rows.append(f"QA720 n={n} case={k} diagonal={','.join(words)}\n")
            return "".join(rows)
        common = (samples(0,"111110") + samples(4,"0a5ffc") + samples(1,"111110") +
                  samples(8,["0","aa","55","ff","ff","72"]))
        low = common + "QA720 level=b000 checks=767 failures=0 diagnostic=0"
        high = (common.replace("72,72,72,72","f,2,1,b") +
                samples(16,["0","aaaa","5555","ffff","ffff","fc"]) +
                "QA720 level=b100 checks=863 failures=0 diagnostic=0")
        host = qa.grade(case,high,0,False)
        self.assertTrue(host["ok"])
        self.assertTrue(qa.grade(case,self.log.splitlines()[0]+"\n"+low,0,True,host["readback"])["ok"])
        for bad in (low.replace("767","863"),high.replace("863","767"),low.replace("diagnostic=0",""),
                    high.replace("b100","b000").replace("diagnostic=0","diagnostic=1"),
                    low.replace("72,72","0,72"),low.replace("72,72","ff,72"),low.replace("72,72","100,72"),
                    low.replace("a,a,a,a","a,b,a,a"),high.replace("n=16","n=4"),low+"\n[R31_RASTER16]"):
            self.assertFalse(qa.grade(case,bad,0,False)["ok"])

    def test_format_matrix(self):
        case = qa.CASES["ref721"]
        formats = [19,20,21,22,26,27,28,29,39,40,41,42,43,44,45,46,47,53,55,56,67,70,71,72,85,86,88,91,93,115]
        rows = []
        for fmt in formats:
            typed = fmt in (26,28,41,42,43,56)
            bits = "2000020 support2=ff hr=00000000" if typed else "20 support2=0 hr=80004005"
            rows.append(f"FMT721 fmt={fmt} support={bits}\n")
        log = "".join(rows) + "QA721 level=b100 checks=150 failures=0 blocked=0"
        host = qa.grade(case,log,0,False)
        self.assertTrue(host["ok"])
        self.assertTrue(qa.grade(case,log.replace("80004005","00000000"),0,False,host["readback"])["ok"])
        for bad in (log.replace("fmt=19","fmt=20"), log.replace("support2=ff","support2=80"),
                    log.replace("support2=0","support2=1"),log.replace("80004005","80070057")):
            self.assertFalse(qa.grade(case,bad,0,False)["ok"])

    def test_cross_process_evidence(self):
        log = "QA714 level=b000 rounds=64 pixels=991616 checks=128 failures=0 blocked=0"
        case = qa.CASES["ref714"]
        self.assertTrue(qa.grade(case, log, 0, False)["ok"])
        for altered in [log.replace("64 ", "1 "), log.replace("991616", "0")]:
            self.assertFalse(qa.grade(case, altered, 0, False)["ok"])

    def test_valid_android_and_windows(self):
        phone = qa.grade(self.spec,self.log,0)
        host = qa.grade(self.spec,self.log.split("\n",1)[1],0,False)
        self.assertTrue(phone["ok"] and host["ok"])
        self.assertEqual(phone["buffer_sha256"],host["buffer_sha256"])
        self.assertNotEqual(phone["route"],host["route"])

    def test_reject_incomplete_or_failed(self):
        variants = [
            "", self.log+self.log, self.log.split("\n",1)[1],
            self.log.replace("QA700 stage=GS hr=00000000\n",""),
            self.log.replace("stage=HS","stage=VS"),
            self.log.replace("hr=00000000","hr=80004001"),
            self.log.replace("checks=14","checks=12"),
            self.log.replace("blocked=0","blocked=1"),
            self.log.replace("blocked=0","skipped=1"),
            self.log.replace("failures=0","failures=1"),
            self.log.replace("color=ff","color=0").replace("mask=15","mask=0"),
            self.log.replace("count=1 ",""),
            self.log.replace("native=509","native=511"),
            self.log+"VK_ERROR_DEVICE_LOST\n",
            self.log+"FAIL700\n",
        ]
        for bad in variants:
            with self.subTest(log=bad):
                self.assertFalse(qa.grade(self.spec,bad,0)["ok"])

    def test_replay_needs_a_successful_readback(self):
        higher = self.log.replace("b000", "b100").replace("45056", "45312")
        record = "native=509 emulated=2 selftest=1 partial=0 missing=0"
        replay = higher.replace("native=509 partial=2 missing=2", record)
        checked = qa.grade(self.spec, replay, 0)
        self.assertTrue(checked["ok"], checked["errors"])
        self.assertEqual(checked["route"], "android-replay-verified")
        for old, new in (("selftest=1", ""), ("selftest=1", "selftest=0"),
                         ("native=509", "native=511"), ("emulated=2", "emulated=4"),
                         ("missing=0", "missing=2"), ("partial=0", "partial=2"),
                         ("native=509 emulated=2", "native=510 emulated=1")):
            with self.subTest(replacement=new):
                self.assertFalse(qa.grade(self.spec, replay.replace(old, new), 0)["ok"])

    def test_no_false_positives(self):
        for extra in ("vigil: [R31_REPLAY] preflight: raster pipeline",
                      "vigil: unsupported VS fetch input 9", "[R31_RASTER16]"):
            self.assertFalse(qa.grade(self.spec, self.log + extra, 0)["ok"])
        for old, new in (("partial=2", "partial=4"), ("required=511 native=509", "required=3 native=1"),
                         ("threads=1024", "threads=1024 top=40960")):
            self.assertFalse(qa.grade(self.spec, self.log.replace(old,new), 0)["ok"])
        higher = self.log.replace("b000","b100").replace("45056","45312")
        self.assertFalse(qa.grade(self.spec,higher,0)["ok"])
        native = higher.replace("native=509 partial=2 missing=2","native=511 partial=0 missing=0")
        self.assertTrue(qa.grade(self.spec,native,0)["ok"])

    def test_nonzero_exit(self):
        for rc in (4,124,137,-1):
            self.assertFalse(qa.grade(self.spec,self.log,rc)["ok"])

    def test_windows_mismatch(self):
        oracle = qa.grade(self.spec,self.log,0,False)["readback"]
        self.assertFalse(qa.grade(self.spec,self.log.replace("vs=1","vs=2"),0,True,oracle)["ok"])

    def test_coverage_words_and_mip_values(self):
        for name,old,new in [("ref711","value=237","value=17"),("ref712","ffff,ffff,ffff,ffff","ffff,ffff,ffff,0")]:
            if name=="ref711":
                log="QA711 slotpass=5 slots=64 failed=0\nQA711 slotpass=6 slots=64 failed=0\nQA711 mip=0 value=237\nQA711 mip=1 value=220\nQA711 level=b100 checks=978 failures=0 blocked=0"
            else:
                log="".join(f"QA712 fmt={i} support=1 support2=0\n" for i in (28,29,30,31,32,41,42,43,85,86,115))
                for n,m in [(0,"1"),(1,"1"),(4,"f"),(8,"ff"),(16,"ffff")]:
                    log+=f"QA712 samples={n} clip=0 coverage={m},{m},{m},{m}\nQA712 samples={n} clip=1 coverage=0,{m},{m},0\n"
                log+="QA712 level=b100 checks=118 failures=0 skipped=0"
            self.assertTrue(qa.grade(qa.CASES[name],log,0,False)["ok"])
            self.assertFalse(qa.grade(qa.CASES[name],log.replace(old,new),0,False)["ok"])

    def test_hashes(self):
        digest = "a"*64
        expected = {"probe.exe":digest}
        line = digest+"  probe.exe\n"
        qa.verify(line,expected)
        for output in ("", line+line, line.replace("a","b"), line.replace("probe","unexpected")):
            with self.assertRaises(ValueError):
                qa.verify(output,expected)

    def test_timeout_never_passes(self):
        with patch.object(qa.subprocess,"run",side_effect=subprocess.TimeoutExpired("test",1,output=self.log.encode())):
            rc, log = qa.execute(["test"],None,1)
        self.assertFalse(qa.grade(self.spec,log,rc)["ok"])


if __name__ == "__main__":
    unittest.main()

