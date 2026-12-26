"""Kiểm ngoại tuyến, chỉ chạy Python làm thế thân cho Vigil."""
from contextlib import redirect_stdout, redirect_stderr
import hashlib
from http.server import BaseHTTPRequestHandler, HTTPServer
import io
import json
import os
from pathlib import Path
import shlex
import sys
import tempfile
import threading
import time
import unittest
from unittest.mock import patch
import zipfile

import kho_thu as k


class Server(BaseHTTPRequestHandler):
    def do_GET(self):
        self.send_response(200)
        self.end_headers()
        self.wfile.write(self.server.body)

    def log_message(self, *args):
        pass


def archive(name="app.exe"):
    buf = io.BytesIO()
    with zipfile.ZipFile(buf, "w") as z:
        z.writestr(name, b"fake")
    return buf.getvalue()


FAKE = r"""
from pathlib import Path
import os, subprocess, sys, time
mode = sys.argv[2]
assert Path(sys.argv[1]).read_bytes() == b'fake'
assert os.environ['VIGIL_OPT'] == 'so.thieu=1'
book = Path(os.environ['VIGIL_THIEU'])
book.write_text('import\tA.dll!Foo\ta\tb\t10\nGetProcAddress\ta.dll!Foo\ta\tb\t2\n')
if mode == 'fail':
    print('Unhandled exception 0xC0000005')
    sys.exit(7)
if mode == 'hang':
    child = "import time;time.sleep(3.5);open('escaped','w').close()"
    subprocess.Popen([sys.executable, '-c', child])
    Path('started').touch()
    time.sleep(60)
if mode in ('image', 'flat'):
    path = os.environ['VIGIL_SHOT'].split('.ppm:')[0] % 5
    Path(path+'.ppm').write_bytes(b'P6\n2 1\n255\n'+(b'123456' if mode=='image' else b'123123'))
print('ready')
"""


class Suite(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.server = HTTPServer(("127.0.0.1", 0), Server)
        threading.Thread(target=cls.server.serve_forever, daemon=True).start()

    @classmethod
    def tearDownClass(cls):
        cls.server.shutdown()
        cls.server.server_close()

    def setUp(self):
        tmp = tempfile.TemporaryDirectory()
        self.addCleanup(tmp.cleanup)
        self.root = Path(tmp.name)
        self.server.body = archive()
        self.item = dict(name="case", version="1", type="CLI", exe="app.exe",
                         url=f"http://127.0.0.1:{self.server.server_port}/app.zip",
                         format="zip", sha256=None, size=len(self.server.body),
                         success={"exit": 0, "text": "ready"}, timeout=15, args=["ok"])

    def test_hash(self):
        self.item["sha256"] = "0" * 64
        with self.assertRaisesRegex(ValueError, "SHA256"):
            k.prepare(self.item, self.root, True)
        self.assertFalse((self.root / "goi").exists())
        self.item["sha256"] = None
        k.prepare(self.item, self.root, True)
        digest = hashlib.sha256(self.server.body).hexdigest()
        self.assertEqual((self.root / "sha256").read_text().strip(), digest)
        (self.root / "goi").write_bytes(b"!" * self.item["size"])
        with self.assertRaisesRegex(ValueError, "SHA256"):
            k.prepare(self.item, self.root, False)

    def test_zip(self):
        for path in ("../x", r"..\x", "/bad", "C:/bad", "a/../bad", "a:b", "NUL"):
            with self.subTest(path=path):
                self.server.body = archive(path)
                self.item["size"] = len(self.server.body)
                with self.assertRaisesRegex(ValueError, "ZIP"):
                    k.prepare(self.item, self.root, True)
                self.assertFalse((self.root / "goi").exists())
        with self.assertRaises(ValueError):
            k.outside(k.TOOLS / "cache")

    def run_cases(self, items):
        tools = self.root / "project" / "tools"
        tools.mkdir(parents=True)
        (tools / "kho-thu.json").write_text(json.dumps(items))
        script = self.root / "fake runner.py"
        script.write_text(FAKE)
        args = ["--kho", str(self.root / "cache"), "-j", "2"]
        cmd = shlex.join([sys.executable, str(script), "{exe}", "{args}"])
        with patch.object(k, "TOOLS", tools), redirect_stderr(io.StringIO()), \
                redirect_stdout(io.StringIO()) as out:
            self.assertEqual(k.main(["tai", *args]), 0)
            self.assertEqual(k.main(["chay", "--lenh", cmd, *args]), 1)
            first = out.getvalue()
            self.assertEqual(k.main(["bang", *args]), 0)
            self.assertEqual(out.getvalue(), first * 2)
        return first

    def test_report(self):
        goal = {"frames": 5, "image": True}
        cases = [dict(self.item, name=m, args=[m],
                      success=goal if m in ("image", "flat") else self.item["success"])
                 for m in ("ok", "fail", "image", "flat")]
        report = self.run_cases(cases)
        self.assertEqual(report.count("| Đạt |"), 2)
        self.assertIn("Unhandled exception 0xC0000005", report)
        self.assertIn("ảnh đơn sắc", report)
        self.assertIn("| a.dll!Foo | 4 |", report)

    def test_exit_and_text(self):
        (self.root / "log").write_text("no")
        self.assertIn("thiếu chữ", k.evaluate(self.item, self.root, 0)["reason"])
        (self.root / "log").write_text("ready")
        self.assertIn("mã thoát 9", k.evaluate(self.item, self.root, 9)["reason"])

    def test_timeout(self):
        report = self.run_cases([dict(self.item, args=["hang"], timeout=3)])
        self.assertIn("hết giờ", report)
        self.assertTrue(list(self.root.rglob("started")))
        time.sleep(1.1)
        self.assertFalse(list(self.root.rglob("escaped")))

    def test_phone(self):
        dest = self.root / "out"
        dest.mkdir()
        (dest / "status").write_text("0")
        runner = self.root / "libvigilrun.so"
        runner.touch()
        runner.with_name("libvigilengine.so").touch()
        with patch.dict(os.environ, VG_DEV="test"), patch.object(k.sp, "run") as run:
            self.assertEqual(k.phone(self.item, self.root, dest), 0)
            with patch.object(k, "process", return_value=dict(self.item, ok=True,
                                                              missing=[], reason="ok")), \
                    redirect_stdout(io.StringIO()):
                k.main(["dien-thoai", "love", "--runner", str(runner), "--kho", str(self.root)])
        calls = [c.args[0] for c in run.call_args_list]
        for cmd in calls:
            self.assertEqual(cmd[:3], ["adb", "-s", "test"])
        self.assertEqual([c[-1] for c in calls if "rm -rf" in c[-1]],
                         [f"rm -rf {k.REMOTE} && mkdir -p {k.REMOTE}"])
        self.assertTrue(any(c[3] == "pull" for c in calls))
        self.assertTrue(any("setsid sh" in c[-1] for c in calls))

    def test_catalog(self):
        items = json.loads((k.TOOLS / "kho-thu.json").read_text("utf8"))
        self.assertTrue(20 <= len(items) <= 30)
        self.assertLess(sum(x["size"] for x in items), 2_000_000_000)
        self.assertEqual(len({x["name"] for x in items}), len(items))
        for item in items:
            self.assertTrue(item["url"].startswith("https://"))
            self.assertIn(item["version"], item["url"])
            if item["homepage"].startswith("https://github.com/"):
                self.assertTrue(item["url"].startswith(item["homepage"] + "/releases/download/"))
            if item["sha256"]:
                self.assertRegex(item["sha256"], "^[a-f0-9]{64}$")


if __name__ == "__main__":
    unittest.main()
