"""Host-only OTG QA tests. All Android calls are simulated."""
import contextlib
import hashlib
import io
import json
from pathlib import Path
import runpy
import sys
import tempfile
import unittest
from unittest.mock import patch

import vivo_r21 as qa


class OtgTest(unittest.TestCase):
    def test_profile_whitelist(self):
        env = (b'VIGIL_OPT=cao;he.driver=1;he.dichvu=0;ban.chung=1;device=private\r\n'
               b'VIGIL_HID_REPORTS=1\nVIGIL_LAUNCH_RETURN=1\nSECRET=private')
        self.assertEqual(qa.effective_flags(env), {
            'he.driver': 1, 'he.dichvu': 0, 'ban.chung': 1, 'VIGIL_HID_REPORTS': 1,
            'VIGIL_SHARED_EVENTS': 0, 'VIGIL_LAUNCH_RETURN': 1})

    def test_profile_unknown(self):
        flags = qa.effective_flags(b'VIGIL_OPT=ban.chung=private\nVIGIL_SHARED_EVENTS=private\n'
                                   b'VIGIL_LAUNCH_RETURN=desktop')
        self.assertIsNone(flags['he.driver'])
        self.assertIsNone(flags['ban.chung'])
        self.assertIsNone(flags['VIGIL_SHARED_EVENTS'])
        self.assertEqual(flags['VIGIL_LAUNCH_RETURN'], 'desktop')
        self.assertNotIn('private', json.dumps(flags))

    def run_cli(self, *extra):
        path = '/storage/1234-ABCD/Test.exe'
        digest = hashlib.sha256(b'fixture').hexdigest().encode()
        requests = []
        clock = 100.
        def advance(seconds):
            nonlocal clock
            clock += seconds
        def fake_adb(argv, input, timeout):
            self.assertEqual(argv[0], 'adb')
            if argv[1:] == ['exec-out', 'screencap', '-p']:
                # Simulate a slow first transfer and an early game exit.
                advance(1.25 if clock < 102 else .2)
                return b'png'
            self.assertEqual(argv[1:3], ['shell', '-T'])
            cmd = argv[3].removeprefix('run-as com.vigil.engine ')
            if cmd.startswith('dumpsys window'):
                active = 'PlayActivity' if requests and clock < 104 else 'MainActivity'
                return ('com.vigil.engine/com.vigil.engine.'+active).encode()
            if cmd.startswith('sha256sum '):
                return digest
            if cmd.startswith('test -r '):
                return b'OK'
            if cmd.startswith('am '):
                return b''
            if cmd == 'tee files/qa189.request':
                requests.append(input.decode().splitlines())
                return input
            return {'head -n 1 cache/last-guest.log': b'old',
                    'date +%m%d/%H%M%S': b'1230/120000',
                    'cat files/chay-gan-nhat.txt': path.encode(),
                    'cat cache/last-guest.log': b'new\nprocess_exit 0\n',
                    'cat files/run.env': b'VIGIL_OPT=he.driver=1\nVIGIL_SHARED_EVENTS=1'}[cmd]
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            apk = root/'test.apk'
            apk.write_bytes(b'fixture')
            args = [qa.__file__, tmp, str(apk), '675', 'otg', '--exe', path, '--tag', 'demo', *extra]
            with patch.object(sys, 'argv', args), patch('subprocess.check_output', fake_adb), \
                    patch('time.monotonic', lambda: clock), patch('time.sleep', advance), \
                    contextlib.redirect_stdout(io.StringIO()), self.assertRaises(SystemExit) as exit_:
                runpy.run_path(qa.__file__, run_name='__main__')
            self.assertIsNone(exit_.exception.code)
            self.assertEqual(len(requests), 1)
            return (requests[0], json.loads((root/'demo.evidence.json').read_bytes()),
                    sorted(p.name for p in root.glob('*.png')))

    def test_default_schedule_and_request(self):
        request, meta, pictures = self.run_cli()
        self.assertEqual(request[2:], ['on'])
        self.assertEqual(meta['marks_s'], [5, 15, 45, 90])
        self.assertEqual(meta['captures_since_am_start_return'], [])
        self.assertEqual(pictures, [])
        self.assertIsNone(meta['hud_requested'])
        self.assertIsNone(meta['temp_requested'])

    def test_early_shots_measure_delays_without_temp_override(self):
        request, meta, pictures = self.run_cli('--early-shots', '--observe-until', '140')
        self.assertEqual(request[2:], ['on'])
        self.assertEqual(meta['marks_s'], [1, 2, 5, 15, 45, 90, 140])
        self.assertEqual(meta['captures_since_am_start_return'], [
            {'mark_s': 1, 'request_ms': 1000, 'received_ms': 2250},
            {'mark_s': 2, 'request_ms': 2250, 'received_ms': 2450}])
        self.assertEqual(pictures, ['demo-2.png', 'demo.png'])
        self.assertEqual(meta['effective_flags']['VIGIL_SHARED_EVENTS'], 1)
        self.assertFalse(meta['qa_close_requested'])

    def test_temp_override(self):
        for temp in ('internal', 'external'):
            with self.subTest(temp=temp):
                request, meta, _ = self.run_cli('--otg-temp', temp, '--normal-run')
                self.assertEqual(request[2:], ['off', '0', temp])
                self.assertEqual(meta['temp_requested'], temp)
                self.assertEqual(meta['hud_requested'], 0)
                self.assertFalse(meta['external_selected'])

    def test_invalid_arguments_before_any_device_io(self):
        for options in (['675', 'game', '--early-shots'], ['675', 'hyp', '--otg-temp', 'internal'],
                        ['637', 'otg', '--otg-temp', 'external'], ['675', 'otg', '--otg-temp', 'bad']):
            with self.subTest(options=options), patch.object(sys, 'argv', [qa.__file__, '.', 'missing.apk', *options]), \
                    patch('subprocess.check_output') as adb, contextlib.redirect_stderr(io.StringIO()), \
                    self.assertRaises(SystemExit) as exit_:
                runpy.run_path(qa.__file__, run_name='__main__')
            self.assertEqual(exit_.exception.code, 2)
            adb.assert_not_called()
