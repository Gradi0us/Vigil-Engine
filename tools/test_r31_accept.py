import hashlib
import json
import tempfile
import unittest
import zipfile
from pathlib import Path
from unittest.mock import patch
import r31_accept as gate


CAP = ("[R31CAP] vendor=1 driver=2 device=3 api=4 uuid=699fa480eab7ea092d2070d95de8b1a9 "
       "top=45312 selected=45312 required=511 native=511 partial=0 missing=0 "
       "formats_missing=0 samples=31 threads=1024\n")
HIGH = "QA level=b100 checks=1 failures=0 blocked=0\n"


class Acceptance(unittest.TestCase):
    def test_traffic(self):
        t = dict(quiet_after_rx=[dict(socket="12/4")],
                 sockets={"12/4":dict(timeline=[[0,"connect",0,443],[1,"send",0,517],
                          [2,"recv",0,2840],[3,"recv",0,1183],[30001,"close",0,0]])},
                 phases=[dict(stage="dns",code=0)])
        self.assertEqual(gate.traffic(t)["quiet_byte_pairs"], [dict(sent=517,received=4023,count=1)])

    def test_wdk_requires_exact_runtime_and_full_stress(self):
        with tempfile.TemporaryDirectory() as tmp:
            root=Path(tmp)
            apk=root/"a.apk"
            with zipfile.ZipFile(apk,"w") as z:
                for name in gate.LIBS:
                    z.writestr("lib/arm64-v8a/"+name,b"x")
            f=root/"wdk1-15-stress.json"
            record=dict(minor=15,rc=0,ok=True,sha256={n:gate.sha(b"x") for n in gate.LIBS})
            f.write_text(json.dumps(record))
            log=f.with_suffix(".log")
            log.write_bytes(b"WDK PASS")
            result=gate.driver_checks(root,1,apk)
            self.assertEqual(result["15-stress"],"fail")
            self.assertEqual(result["33-smoke"],"missing")
            log.write_bytes(b"WDK PASS cycle=100 reads=10000 cancels=1000 failed=0")
            self.assertEqual(gate.driver_checks(root,1,apk)["15-stress"],"pass")
            record["sha256"].clear()
            f.write_text(json.dumps(record))
            with self.assertRaises(ValueError):gate.driver_checks(root,1,apk)

    def test_regrade(self):
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            apk = root/"test.apk"
            with zipfile.ZipFile(apk,"w") as z:
                for lib in gate.LIBS:
                    z.writestr("lib/arm64-v8a/"+lib,b"fixture")
            spec = dict(tag="QA",checks=1)
            (root/"test.exe").write_bytes(b"fixture")
            h = hashlib.sha256(b"fixture").hexdigest()
            doc = dict(apk_sha256=gate.sha(apk.read_bytes()), windows=True, rounds=3,
                       diagnostic_raster16=False,libraries={lib:h for lib in gate.LIBS},
                       cases={"test":dict(sha256=h,dxbc=[],spec=spec)},runs={})
            for n in range(3):
                for phase in ("cold","warm"):
                    for target in ("windows","android"):
                        key=f"test-{n}-{phase}-{target}"
                        doc["runs"][key]=dict(case="test",phase=phase,round=n,target=target,
                                              exit=0,ok=True,buffer_sha256=None)
                        (root/(key+".log")).write_text((CAP if target=="android" else "")+HIGH)
            def run():
                (root/"report.json").write_text(json.dumps(doc))
                with patch.object(gate,"CASES",{"test":spec}):
                    return gate.graphics(root,root,apk)
            self.assertEqual(run()["test"]["passed"],12)
            path = root/(key+".log")
            path.write_text(CAP.replace("45312","45056")+HIGH.replace("b100","b000"))
            result = run()["test"]
            self.assertEqual(result["probe_passed"],12)
            self.assertEqual(result["passed"],11)
            self.assertEqual(result["android_levels"],{"b000":1,"b100":5})
            self.assertEqual(result["errors"]["FL11_1 required"],1)
            for log in (CAP.replace("top=45312 ","")+HIGH, CAP.replace("samples=31","samples=15")+HIGH,
                        CAP+HIGH.replace("blocked=0",""), CAP+HIGH+"VIGIL_R31_RASTER16=1\n",
                        CAP+HIGH.replace("blocked=0","blocked=1 blocked=0")):
                with self.subTest(log=log):
                    path.write_text(log)
                    self.assertEqual(run()["test"]["passed"],11)
            path.write_text(CAP+HIGH)
            win = root/"test-2-warm-windows.log"
            win.write_text(HIGH.replace("b100","b000"))
            self.assertEqual(run()["test"]["passed"],10)
            win.unlink()
            result = run()["test"]
            self.assertEqual(result["passed"],10)
            self.assertEqual(result["missing_runs"],[win.stem])
            win.write_text(HIGH)
            doc["diagnostic_raster16"]=True
            with self.assertRaises(ValueError):run()
            doc["diagnostic_raster16"]=False
            (root/(key+".log")).write_text("[R31_RASTER16] test")
            with self.assertRaises(ValueError):run()
            (root/(key+".log")).write_text("missing")
            with self.assertRaises(ValueError):run()
            doc["runs"].pop(key)
            self.assertEqual(run()["test"]["missing_runs"],[key])
            doc["cases"].clear()
            self.assertEqual(len(run()["test"]["missing_runs"]),12)

    def test_exclusive_missing_or_failed_windows_never_promotes_android(self):
        for name,log in {
            "ref724":("QA724 requested=b100\n"
                      "QA724 pass=0 slots=64 reversed=0 raster=depth failed=0\n"
                      "QA724 pass=1 slots=63 reversed=0 raster=color failed=0\n"
                      "QA724 pass=2 slots=64 reversed=1 raster=depth failed=0\n"
                      "QA724 pass=3 slots=63 reversed=1 raster=color failed=0\n"
                      "QA724 level=b100 checks=1346 failures=0 blocked=0\n"),
            "ref725":("QA725 requested=b100 probe=0\n"
                      "QA725 pass=0 srv=128 reversed=0 failed=0\n"
                      "QA725 pass=1 srv=128 reversed=1 failed=0\n"
                      "QA725 level=b100 checks=1062 failures=0 blocked=0 probe=0\n")
        }.items():
            with self.subTest(name=name):
                self.check_exclusive(name,log)

    def check_exclusive(self,name,log):
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            apk = root/"test.apk"
            with zipfile.ZipFile(apk,"w") as z:
                for lib in gate.LIBS:
                    z.writestr("lib/arm64-v8a/"+lib,b"fixture")
            spec = gate.CASES[name]
            blob = b"DXBC" + bytes(16) + (1).to_bytes(4,"little") + (33).to_bytes(4,"little") + bytes(5)
            data = blob*spec["containers"]
            (root/(name+".exe")).write_bytes(data)
            doc = dict(apk_sha256=gate.sha(apk.read_bytes()),windows=True,rounds=3,diagnostic_raster16=False,
                       libraries={lib:gate.sha(b"fixture") for lib in gate.LIBS},runs={},
                       cases={name:dict(sha256=gate.sha(data),dxbc=gate.dxbc(data),spec=spec)})
            phone = CAP + log + f"[R182] role=app image={name}.exe event=exit code=00000000\n"
            oracle = gate.grade(spec,log,0,False)
            for n in range(3):
                for phase in ("cold","warm"):
                    for target in ("windows","android"):
                        key=f"{name}-{n}-{phase}-{target}"
                        doc["runs"][key]=dict(case=name,phase=phase,round=n,target=target,
                            exit=0,ok=True,buffer_sha256=oracle["buffer_sha256"])
                        (root/(key+".log")).write_text(phone if target=="android" else log)
            def run():
                (root/"report.json").write_text(json.dumps(doc))
                with patch.object(gate,"CASES",{name:spec}):
                    return gate.graphics(root,root,apk)[name]
            self.assertEqual(run()["passed"],12)
            win = name+"-1-cold-windows"
            doc["runs"][win].update(exit=1,ok=False)
            self.assertEqual(run()["passed"],10)
            (root/(win+".log")).unlink()
            result = run()
            self.assertEqual(result["passed"],10)
            self.assertEqual(result["errors"]["missing valid Windows FL11_1 reference"],1)
            self.assertEqual(result["missing_runs"],[win])
            doc["cases"][name]["dxbc"].pop()
            with self.assertRaisesRegex(ValueError,"Probe mismatch"):
                run()

    def test_explicit_disposition(self):
        for tag,marker in [("QA693","blocked"),("QA712","skipped"),("QA720","diagnostic")]:
            with self.subTest(tag=tag):
                for value in ("1",None,"0"):
                    log = HIGH.replace("QA",tag).replace("blocked=0",f"{marker}={value}" if value else "")
                    spec = dict(tag=tag,checks=1)
                    r = gate.grade(spec,log,0,False)
                    # Exercise the production checks independently of the readback checks.
                    self.assertEqual(bool(gate.fl111_errors(spec,log,r,False)),value!="0")

    def test_exclusive_device_and_negotiation(self):
        low = CAP.replace("selected=45312","selected=45056")
        for tag,records,valid in [("QA693",CAP,False),("QA693",low+CAP,False),
                                  ("QA693",CAP*2,True),("QA713",CAP+low+CAP,True),
                                  ("QA713",low+CAP,False),("QA713",CAP+low,False)]:
            with self.subTest(tag=tag,records=records):
                log = records+HIGH.replace("QA",tag)
                spec = dict(tag=tag,checks=1)
                r = gate.grade(spec,log,0)
                self.assertEqual(not gate.fl111_errors(spec,log,r,True),valid)


if __name__=="__main__":
    unittest.main()
