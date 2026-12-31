import json
from pathlib import Path
import tempfile
import unittest

from compare_otg_runs import ENTRY_STAGES, STAGES, SYSTEM_STAGES, compare, overrides


class OtgRuns(unittest.TestCase):
    def setUp(self):
        temp = tempfile.TemporaryDirectory()
        self.addCleanup(temp.cleanup)
        self.root = Path(temp.name)
        self.meta = dict(source="OTG", qa_close_requested=False, build=675,
                         apk_sha256="1"*64, profile="configured", since="1230/175415",
                         external_selected=True, hud_requested=None, temp_requested=None,
                         restored_after_child_exit=[], launch_notices=dict(events=[], dropped=0))
        self.record("normal", "off")
        self.direct = dict(exit="0x000008fd", elapsed_ms=2847, last_observed_close_ms=1213,
                           image_load=dict(start_to_image_ms=341), wait_registration_ms=[768, 2843])
        self.record("hist", "on", direct_exit=self.direct)
        self.record("std", "apis")
        self.record("fresh", "apis-fresh", fresh_prefix_verified=True)
        self.api = dict(reports=[dict(exit="0x000008fd", stages=dict.fromkeys(STAGES, 0))],
                        exit_counts={"0x000008fd": 1})
        self.write("std.apis.json", self.api)
        self.api["reports"][0]["stages"]["recv_positive"] = 7
        self.write("fresh.apis.json", self.api)

    def write(self, name, data):
        (self.root / name).write_text(json.dumps(data), encoding="utf-8")

    def record(self, tag, mode, **updates):
        self.write(tag+".evidence.json", dict(self.meta, history_requested=mode, **updates))

    def test_service_counts_must_be_complete(self):
        stages = self.api["reports"][0]["stages"]
        stages.update(dict.fromkeys(ENTRY_STAGES + SYSTEM_STAGES, 0))
        stages["device_io_control"] = 2
        self.write("std.apis.json", self.api)
        row = compare(self.root, ["std"])["runs"][0]
        self.assertEqual(row["stages"]["device_io_control"], 2)
        self.assertEqual(row["stages"]["service_start"], 0)
        for missing in ("service_start", "dxgi_factory_entered"):
            value = stages.pop(missing)
            self.write("std.apis.json", self.api)
            with self.assertRaises(ValueError):
                compare(self.root, ["std"])
            stages[missing] = value

    def test_four_modes(self):
        data = compare(self.root, ["normal", "hist", "std", "fresh"],
                       overrides(["normal=2301"]), overrides(["normal=0"]))
        self.assertTrue(data["all_guest_exits_equal"])
        normal, hist, std, fresh = data["runs"]
        self.assertEqual((normal["guest_exit"], normal["collector_exit"]), ("0x000008fd", 0))
        self.assertIsNone(normal["stages"])
        self.assertIsNone(std["timing"])
        self.assertEqual(hist["timing"]["close_to_exit_ms"], 1634)
        self.assertEqual(data["fresh_comparisons"][0]["fresh_minus_standard"]["recv_positive"], 7)

    def test_no_guest_inference_from_host_or_other_run(self):
        out = compare(self.root, ["normal", "hist"], host={"normal": 0})
        self.assertIsNone(out["runs"][0]["guest_exit"])
        self.assertIsNone(out["all_guest_exits_equal"])
        self.assertEqual(out["fresh_comparisons"], [])

    def test_dword_not_low_byte(self):
        self.assertFalse(compare(self.root, ["hist", "normal"], {"normal": 253})["all_guest_exits_equal"])
        with self.assertRaises(ValueError):
            compare(self.root, ["hist"], {"hist": 253})
        self.assertEqual(overrides(["hist=0xc0000005"]), {"hist": 0xc0000005})

    def test_build_and_launch_identity(self):
        for change in (dict(build=676), dict(apk_sha256="2"*64), dict(external_selected=False),
                       dict(source="internal"), dict(qa_close_requested=True),
                       dict(launch_notices=dict(events=[], dropped=1))):
            self.record("other", "off", **change)
            with self.subTest(change=change), self.assertRaises(ValueError):
                compare(self.root, ["hist", "other"])

    def test_unverified_fresh(self):
        self.record("fresh", "apis-fresh")
        with self.assertRaises(ValueError):
            compare(self.root, ["std", "fresh"])

    def test_inconsistent_counters(self):
        stages = self.api["reports"][0]["stages"]
        for n in (-1, False, None, 2**64):
            stages["dns_ok"] = n
            self.write("fresh.apis.json", self.api)
            with self.assertRaises(ValueError):
                compare(self.root, ["std", "fresh"])
        del stages["dns_ok"]
        self.write("fresh.apis.json", self.api)
        with self.assertRaisesRegex(ValueError, "missing audit counters"):
            compare(self.root, ["std", "fresh"])

    def test_v4_keeps_zero_and_nonreturning_entries(self):
        self.assertNotIn("graphics_device_entered", compare(self.root, ["std"])["runs"][0]["stages"])
        stages = self.api["reports"][0]["stages"]
        stages.update(dict.fromkeys(ENTRY_STAGES, 0))
        self.write("std.apis.json", self.api)
        stages["graphics_device_entered"] = 1
        self.write("fresh.apis.json", self.api)
        data = compare(self.root, ["std", "fresh"])
        delta = data["fresh_comparisons"][0]["fresh_minus_standard"]
        self.assertEqual(delta["graphics_device_entered"], 1)
        self.assertEqual(delta["graphics_device_calls"], 0)
        self.assertEqual(delta["dxgi_factory_entered"], 0)

    def test_incomplete_and_incompatible_v4(self):
        stages = self.api["reports"][0]["stages"]
        stages["graphics_device_entered"] = 1
        self.write("fresh.apis.json", self.api)
        with self.assertRaisesRegex(ValueError, "incomplete v4"):
            compare(self.root, ["fresh"])
        stages.update(dict.fromkeys(ENTRY_STAGES, 0))
        self.write("fresh.apis.json", self.api)
        with self.assertRaisesRegex(ValueError, "incompatible audit"):
            compare(self.root, ["std", "fresh"])
        stages["dxgi_factory_entered"] = False
        self.write("fresh.apis.json", self.api)
        with self.assertRaises(ValueError):
            compare(self.root, ["fresh"])

    def test_ambiguous_report(self):
        self.api["exit_counts"] = {"0x00000000": 1}
        self.write("fresh.apis.json", self.api)
        with self.assertRaises(ValueError):
            compare(self.root, ["fresh"])
        self.api["reports"] *= 2
        self.write("fresh.apis.json", self.api)
        with self.assertRaises(ValueError):
            compare(self.root, ["fresh"])

    def test_clock_boundaries(self):
        for key, value in (("last_observed_close_ms", 2848), ("wait_registration_ms", [2, 1]),
                           ("wait_registration_ms", [2848]), ("elapsed_ms", -1)):
            self.record("hist", "on", direct_exit=dict(self.direct, **{key: value}))
            with self.assertRaises(ValueError):
                compare(self.root, ["hist"])

    def test_bad_labels(self):
        for tags in ([], ["normal", "normal"], ["../hist"]):
            with self.assertRaises(ValueError):
                compare(self.root, tags)
        with self.assertRaises(ValueError):
            overrides(["normal=1", "normal=2"])
        with self.assertRaises(ValueError):
            compare(self.root, ["normal"], {"std": 2301})

    def test_cpu_policy(self):
        self.record("strict", "cpu-strict", direct_exit=dict(
            self.direct, startup_jit=dict(cache=True, strict=False, main_total_us=13)))
        with self.assertRaises(ValueError):
            compare(self.root, ["strict"])


if __name__ == "__main__":
    unittest.main()
