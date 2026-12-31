"""Regression checks for multi-process client diagnostics."""
import json
import unittest

try:
    from .client_launch_report import collect, direct_exit_summary, launch_events, parse_report, recovered_exits, scheduler_waits, startup_jit
except ImportError:
    from client_launch_report import collect, direct_exit_summary, launch_events, parse_report, recovered_exits, scheduler_waits, startup_jit


class StartupJit(unittest.TestCase):
    def test_scoped_elapsed_and_flags(self):
        data = (b'[R315CPU] cache=0 strict=1 tso=1\n'
                b'[R315JIT] phase=image build_us=14 restore_us=12 clear_us=3 link_us=2\n'
                b'[R315JIT] phase=exit build_us=24 restore_us=13 clear_us=7 link_us=6\n')
        self.assertEqual(startup_jit(data),
                         dict(cache=False, strict=True, tso_at_init=True, main_total_us=19,
                              main_us=dict(build=10, restore=1, clear=4, link=4)))
        for bad in (data+data, data.replace(b'=24 ', b'=9 '), data.replace(b'cache=0', b'cache=2'),
                    data.replace(b'phase=exit', b'phase=image'), b''):
            self.assertIsNone(startup_jit(bad))

    def test_pe_loaded_before_jit(self):
        image = b'[R182] ms=1 pid=1 ppid=2 tid=0 role=app image=app.exe event=image code=00000000\n'
        init = b'[R315CPU] cache=1 strict=0 tso=0\n'
        end = b'[R315JIT] phase=exit build_us=67 restore_us=12 clear_us=3 link_us=2\n'
        self.assertEqual(startup_jit(image+init+end)['main_total_us'], 84)
        self.assertIsNone(startup_jit(init+image+end))
        self.assertIsNone(startup_jit(image+image+init+end))

FOLDER = "cache/qa-api-03f94e8e-789d-45d3-b092-41652c7d3187"
ENV = ("VIGIL_LOI_DIR=/data/user/0/com.vigil.engine/" + FOLDER + "\n").encode()
FILES = {
    "api-10240-00000000.tsv": b"custom.dll!private_arg\t127\t1\n",
    "api-10241-000008fd.tsv":
        b"ws2_32.dll!recv\t10035\t4\nkernel32.dll!GetEnvironmentVariableA\t203\t3\n"
        b"WS2_32.dll!recv\t10035\t1\nkernel32.dll!CreateFileW\t3\t1\n",
}


def read(cmd):
    if cmd == "ls -1 " + FOLDER:
        return ("\n".join(FILES) + "\n").encode()
    if cmd == "cat files/run.env":
        return ENV
    prefix = "cat " + FOLDER + "/"
    if cmd.startswith(prefix):
        return FILES[cmd[len(prefix):]]
    raise AssertionError("unexpected command")


class LaunchReport(unittest.TestCase):
    def test_environment_v7_matches_58_windows_calls(self):
        # 20 missing, 12 empty written, 6 one-char writes, 20 size/short calls.
        values = [0] * 53 + [58, 38, 20, 12, 6, 20, 0]
        rows = [b"@stage-v7\t%d\t%d\n" % p for p in enumerate(values)]
        def parse(lines):
            return parse_report("api-17-00000000.tsv", b"".join(lines))
        stages = parse(rows)["stages"]
        self.assertEqual(stages["environment_query"], 58)
        self.assertEqual(stages["environment_found"], 38)
        self.assertEqual(stages["environment_empty"], 12)
        self.assertEqual(stages["environment_missing"], 20)
        self.assertEqual(stages["environment_value"], 6)
        self.assertEqual(stages["environment_resize"], 20)
        self.assertEqual(stages["environment_other"], 0)
        for invalid in (rows[:-1], rows + [rows[-1]], rows + [b"@stage-v7\t60\t0\n"],
                        [rows[0].replace(b"v7", b"v6")] + rows[1:]):
            with self.assertRaises(ValueError):
                parse(invalid)
        for i in range(53, 60):
            bad = rows.copy()
            bad[i] = b"@stage-v7\t%d\t%d\n" % (i, values[i]+1)
            with self.assertRaises(ValueError):
                parse(bad)

    def test_v6_startup_results(self):
        rows = [b"@stage-v6\t%d\t%d\n" % (i, i+20) for i in range(55)]
        def parse(data):
            return parse_report("api-17-000008fd.tsv", data)
        stages = parse(b"".join(rows))["stages"]
        self.assertEqual(stages["wait_registration"], 64)
        self.assertEqual(stages["wait_registration_ok"], 65)
        self.assertEqual(stages["winmm_clock"], 66)
        self.assertEqual(stages["disk_space_ok"], 69)
        self.assertEqual(stages["thread_query_ok"], 72)
        self.assertEqual(stages["environment_found"], 74)
        for invalid in (rows[:-1], rows+[rows[1]], rows+[b"@stage-v6\t55\t1\n"],
                        [rows[0].replace(b"v6", b"v5")]+rows[1:]):
            with self.assertRaises(ValueError):
                parse(b"".join(invalid))

    def test_service_and_device_counter_order(self):
        raw = b"".join(b"@stage-v5\t%d\t%d\n" % (i, i+3) for i in range(45))
        filename = "api-9-000008fd.tsv"
        stages = parse_report(filename, raw)["stages"]
        self.assertEqual(stages["scm_open"], 33)
        self.assertEqual(stages["service_start"], 36)
        self.assertEqual(stages["nt_load_driver"], 38)
        self.assertEqual(stages["device_io_control"], 39)
        self.assertEqual(stages["nt_device_io_control"], 40)
        self.assertEqual(stages["wait_registration"], 47)
        for broken in (raw + raw, raw.replace(b"v5", b"v4", 1), raw.splitlines(keepends=True)[0],
                       raw + b"@stage-v5\t45\t1\n"):
            with self.assertRaises(ValueError):
                parse_report(filename, broken)

    def test_image_load_separates_client_and_dll(self):
        fmt = b"[R182] ms=%d pid=40 ppid=30 tid=7 role=app image=private.exe event=%s code=00000000\r\n"
        a, b, c = (fmt % (ms, evt) for ms, evt in ((99,b"start"),(199,b"image"),(550,b"exit")))
        x = b"[VPE] bytes=35000111 lanes=4 elapsed_us=90001 ok=1\r\n"
        y = b"[VPE] bytes=17344111 lanes=1 elapsed_us=10010 ok=1\n"
        row = direct_exit_summary(a+x+b+y+c)
        self.assertEqual(row['image_load'], {'start_to_image_ms':100,
                         'transfer':dict(bytes=35000111, lanes=4, elapsed_us=90001)})
        self.assertEqual(row['elapsed_ms'],351)
        self.assertNotIn('private',json.dumps(row))
        for bad in (a+a, a.replace(b'pid=40', b'pid=41'), a.replace(b'ms=99', b'ms=200'), b''):
            self.assertNotIn('image_load', direct_exit_summary(bad+x+b+c))
        for bad in (x+x, x.replace(b'ok=1', b'ok=0'), x.replace(b'lanes=4', b'lanes=8'),
                    x.replace(b'90001', b'120000'), b''):
            self.assertEqual(direct_exit_summary(a+bad+b+y+c)['image_load'], {'start_to_image_ms':100})

    def test_exit_is_matched_per_process_and_thread(self):
        fmt = b"[R182] ms=%d pid=40 ppid=30 tid=7 role=app image=private title.exe event=%s code=%08x\r\n"
        start = fmt % (100, b"image", 0)
        end = fmt % (2200, b"exit", 0x8fd)
        wait = fmt % (200, b"wait_register", 1)
        sock = b"[R194] pid=40 ms=670 socket=2 stage=close code=0 value=0\n"
        final = b"[R182] pid=40 tid=7 first=2 kernel32.ExitProcess?0@2200002+0:-\n"
        sample = start + wait + sock + end
        row = direct_exit_summary(sample + final)
        self.assertEqual(row, {"elapsed_ms": 2100, "exit": "0x000008fd", "last_call": "ExitProcess",
                               "wait_registration_ms": [100], "last_observed_close_ms": 570})
        self.assertIsNone(direct_exit_summary(sample + start))
        self.assertIsNone(direct_exit_summary(start + end.replace(b"pid=40", b"pid=41")))
        self.assertIsNone(direct_exit_summary(final + b"host status 253"))
        self.assertNotIn("last_call", direct_exit_summary(sample.replace(b"event=exit", b"event=terminate") + final))
        for bad in (final.replace(b"pid=40", b"pid=41"), final.replace(b"tid=7", b"tid=8"),
                    final.replace(b"2200002", b"2201002"), final.replace(b"+0:-", b"+0:V"),
                    final.rstrip() + b" other.more", final + final):
            self.assertNotIn("last_call", direct_exit_summary(sample + bad))

    def test_wait_counters_are_not_elapsed_time(self):
        row = (b"[R315TIME] api=WaitForSingleObject entered=8 returned=7 timed=6 "
               b"timeouts=2 longest_us=40 total_us=116\r\n")
        rows = scheduler_waits(row + row)
        self.assertEqual(len(rows), 2)
        self.assertEqual(rows[0]["timeouts"], 2)
        self.assertEqual(rows[1]["longest_us"], 40)
        self.assertEqual(rows[1]["entered"], 8)
        self.assertEqual(scheduler_waits(b"old build\n"), [])
        for before, after in ((b"WaitForSingleObject", b"private_symbol"),
                              (b"timed=6", b"timed=8"), (b"timeouts=2", b"timeouts=7"),
                              (b"entered=8", b"entered=4294967296"),
                              (b"total_us=116", b"total_us=241"),
                              (b"total_us=116", b"total_us=15"),
                              (b"116\r", b"116 secret\r")):
            self.assertFalse(scheduler_waits(row.replace(before, after)))

    def test_device_entry_is_independent_of_return(self):
        filename = "api-7-000008fd.tsv"
        data = b"".join(b"@stage-v4\t%d\t%d\n" % row
                        for row in enumerate([0]*25 + [1, 2, 3, 4, 5]))
        row = parse_report(filename, data + b"d3d11.dll!D3D11On12CreateDevice\t2147942487\t1\n")
        self.assertEqual(row["outcomes"][0]["api"], "D3D11On12CreateDevice")
        s = row["stages"]
        self.assertEqual(s["graphics_device_entered"], 1)
        self.assertEqual(s["graphics_device_calls"], 0)
        self.assertEqual(s["dxgi_factory_entered"], 2)
        self.assertEqual(s["waitable_timer_set"], 3)
        self.assertEqual(s["waitable_timer_cancel"], 4)
        self.assertEqual(s["create_directory_ex"], 5)
        for bad in (data + data, data.replace(b"@stage-v4", b"@stage-v3", 1),
                    b"\n".join(data.splitlines()[:-1]), data + b"@stage-v4\t30\t0\n"):
            with self.assertRaises(ValueError):
                parse_report(filename, bad)

    def test_no_window_is_different_from_no_data(self):
        f = "api-1-000008fd.tsv"
        self.assertNotIn("stages", parse_report(f, b""))
        data = b"".join(b"@stage-v1\t%d\t%d\n" % (i, n)
                        for i, n in enumerate([0, 0, 1, 0, 0, 0, 2, 3, 4]))
        stage = parse_report(f, data)["stages"]
        self.assertEqual(stage["top_level_shown"], 0)
        self.assertEqual(stage["message_only_created"], 1)
        self.assertEqual(stage["recv_positive"], 4)
        for bad in (data + data, data.splitlines()[0], b"@stage-v1\t30\t0\n",
                    b"@stage-v1\t0\t18446744073709551616\n"):
            with self.assertRaises(ValueError):
                parse_report(f, bad)

    def test_activation_counters_require_one_complete_version(self):
        f = "api-1-000008fd.tsv"
        data = b"".join(b"@stage-v2\t%d\t%d\n" % (i, n)
                        for i, n in enumerate([0]*9 + [3, 2, 4, 3, 2, 1, 1, 0]))
        stage = parse_report(f, data)["stages"]
        self.assertEqual(stage["sxs_create_ok"], 2)
        self.assertEqual(stage["sxs_query"], 4)
        self.assertEqual(stage["sxs_activate"], 2)
        self.assertEqual(stage["sxs_lookup_ok"], 0)
        for bad in (data.replace(b"@stage-v2", b"@stage-v1", 1), data + data,
                    data.replace(b"@stage-v2", b"@stage-v3"), data.splitlines()[0]):
            with self.assertRaises(ValueError):
                parse_report(f, bad)

    def test_startup_log_counters_are_versioned(self):
        f = "api-1-000008fd.tsv"
        numbers = [0]*17 + [2, 1, 8, 3, 1, 1, 2, 1]
        data = b"".join(b"@stage-v3\t%d\t%d\n" % row for row in enumerate(numbers))
        stage = parse_report(f, data)["stages"]
        self.assertEqual(stage["local_low_requested"], 2)
        self.assertEqual(stage["local_low_ok"], 1)
        self.assertEqual(stage["output_log_open"], 8)
        self.assertEqual(stage["output_log_ok"], 3)
        self.assertEqual(stage["output_log_sharing"], 2)
        for bad in (data.rsplit(b"\n", 2)[0], data + data,
                    data.replace(b"@stage-v3", b"@stage-v2", 1),
                    data.replace(b"@stage-v3", b"@stage-v4")):
            with self.assertRaises(ValueError):
                parse_report(f, bad)

    def test_desktop_and_standalone_are_independent(self):
        def from_desktop(cmd):
            if cmd == "cat files/desk.env":
                return ENV
            if cmd == "cat files/run.env":
                return b""
            return read(cmd)
        self.assertEqual(collect(ENV, from_desktop, desktop=True)["exit_counts"]["0x000008fd"], 1)
        with self.assertRaises(RuntimeError):
            collect(ENV, from_desktop)

    def test_pending_ioctl_is_distinct_from_unsupported(self):
        r = parse_report("api-22-00000000.tsv", b"ws2_32.dll!WSAIoctl\t997\t3\nws2_32.dll!WSAIoctl\t10045\t2\n")
        self.assertEqual({(x["api"], x["kind"], x["count"]) for x in r["outcomes"]},
                         {("WSAIoctl", "pending", 3), ("WSAIoctl", "other", 2)})

    def test_separate_processes(self):
        r = collect(ENV, read)
        self.assertEqual(r["exit_counts"], {"0x00000000": 1, "0x000008fd": 1})
        self.assertEqual({x["kind"]: x["count"] for x in r["reports"][1]["outcomes"]},
                         {"path_lookup": 1, "pending": 5, "unset_env": 3})
        for raw in ("custom", "private_arg", "10241", "qa-api-", "com.vigil"):
            self.assertNotIn(raw, json.dumps(r))

    def test_changed_session_or_untrusted_directory(self):
        for env in (ENV + ENV, ENV.replace(b"cache/", b"../"), b"", ENV.replace(b"engine", b"pc")):
            with self.assertRaises(RuntimeError):
                collect(env, lambda _: self.fail("must reject before reading"))
        with self.assertRaises(RuntimeError):
            collect(ENV, lambda s: b"" if s == "cat files/run.env" else read(s))
        with self.assertRaises(RuntimeError):
            collect(ENV, lambda s: b"api-2-00000000.tsv; touch bad")

    def test_invalid_and_partial_data(self):
        with self.assertRaises(ValueError):
            parse_report("../../api-1-00000000.tsv", b"")
        for raw in (b"no row", b"missing\t1\t3", b"x!y\t4294967296\t3", b"x!y\t1\t0"):
            with self.assertRaises(ValueError):
                parse_report("api-5-ffffffff.tsv", raw)

    def test_lifecycle_records_do_not_imply_success(self):
        s = (b"[R315CHILD] foreground launch child_exit=0x475601ab elapsed_ms=294\r\r\n"
             b"[R315RETURN] restore requested child_exit=0x475601ab elapsed_ms=2112\n"
             b"[R315CHILD] dropped=3\nVigil Windows process_exit 0\n")
        self.assertEqual(recovered_exits(s), ["0x475601ab"])
        rows = launch_events(s)
        self.assertEqual(rows["dropped"], 3)
        self.assertEqual([x["event"] for x in rows["events"]], ["child_exit", "restore_request"])
        self.assertEqual(rows["events"][1]["elapsed_ms"], 2112)
        self.assertFalse(launch_events(b"Vigil Windows process_exit 0")["events"])


if __name__ == "__main__":
    unittest.main()
