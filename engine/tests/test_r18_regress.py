import os
from pathlib import Path
import subprocess
import sys
import tempfile
import unittest


class Regression(unittest.TestCase):
    def test_suite(self):
        with tempfile.TemporaryDirectory() as tmp:
            base = Path(tmp)
            guest = base / "guest"
            guest.mkdir()
            runner = base / "fake.py"
            runner.write_text("""import os, sys, time
from pathlib import Path
p = Path(sys.argv[1])
assert Path(os.environ['VIGIL_RUN']).parent == Path.cwd()
Path('unique').touch(exist_ok=False)
if p.stem == 'maywin81':
    assert sys.argv[2:] == ['81']
code, data = p.read_bytes().split(b':', 1)
if data == b'sleep':
    time.sleep(10)
sys.stdout.buffer.write(data)
sys.exit(int(code))
""", encoding="utf8")
            app = guest / "maywin81.exe"
            nested = guest / "a b"
            nested.mkdir()
            other = nested / "two.EXE"
            golden = base / "gold.json"
            cmd = f'"{Path(sys.executable).as_posix()}" "{runner.as_posix()}"'

            def run(rc, *args):
                p = subprocess.run([sys.executable, Path(__file__).with_name("r18_regress.py"),
                                    "--guest", guest, "--runner", cmd, "-j", "2", *args],
                                   env=dict(os.environ, PYTHONUTF8="1"), capture_output=True,
                                   encoding="utf8", timeout=15)
                self.assertEqual(p.returncode, rc, p.stdout + p.stderr)
                return p.stdout

            run(2, "--record", golden)
            app.write_bytes(b"0:abc\r\n")
            other.write_bytes(b"0:\xff")
            run(0, "--record", golden)
            run(2, "--record", golden)
            app.write_bytes(b"0:abc\n")
            self.assertIn("Đạt 2", run(0, "--golden", golden))
            run(0, "--reference", cmd)
            app.write_bytes(b"7:abc\n")
            other.write_bytes(b"0:diff")
            report = run(1, "--golden", golden)
            self.assertIn("cần mã 0", report)
            self.assertIn("khác stdout", report)
            bad = base / "bad.json"
            run(1, "--record", bad)
            self.assertFalse(bad.exists())
            other.rename(nested / "new.exe")
            report = run(1, "--golden", golden)
            self.assertIn("thiếu EXE", report)
            self.assertIn("thiếu chuẩn", report)
            app.write_bytes(b"0:sleep")
            self.assertIn("quá hạn", run(1, "--golden", golden, "--timeout", "1"))


if __name__ == "__main__":
    unittest.main()
