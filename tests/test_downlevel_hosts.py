"""Compare R18 downlevel DLL mappings to the local Windows loader."""
import ctypes
import re
import sys
import unittest
from pathlib import Path


@unittest.skipUnless(sys.platform == "win32", "Windows loader required")
class DownlevelTests(unittest.TestCase):
    def test_hosts(self):
        source = (Path(__file__).resolve().parents[1] / "engine/pe.c").read_text(encoding="utf8")
        entries = re.findall(r'\{ "([a-z0-9]+)", "(downlevel-[a-z0-9 -]+)" \}', source)
        contracts = [(host, key) for host, keys in entries for key in keys.split()]
        self.assertGreaterEqual(len(contracts), 13)
        self.assertEqual(len(contracts), len({key for _, key in contracts}))
        for host, key in contracts:
            with self.subTest(contract=key):
                dll = ctypes.WinDLL("api-ms-win-" + key + "-0.dll", winmode=0x800)
                buf = ctypes.create_unicode_buffer(32768)
                size = ctypes.windll.kernel32.GetModuleFileNameW(
                    ctypes.c_void_p(dll._handle), buf, len(buf))
                self.assertTrue(0 < size < len(buf))
                self.assertEqual(Path(buf.value).stem.lower(), host)


if __name__ == "__main__":
    unittest.main()
