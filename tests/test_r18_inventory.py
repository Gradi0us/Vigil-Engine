"""R18.1 inventory classification tests."""
import sys
import unittest
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "tools"))
from r18_inventory import classify


class InventoryTest(unittest.TestCase):
    def test_exact_case_and_ordinals(self):
        rows = classify([(1, "Get", "KERNELBASE.Get"), (2, "get", None), (3, None, None)], {"Get"})
        self.assertEqual(rows[0], [1, "Get", "KERNELBASE.Get", "registered"])
        self.assertEqual(rows[1][-1], "unmatched")
        self.assertEqual(rows[2][-1], "ordinal_only")

    def test_forwarder_is_not_a_registration(self):
        self.assertEqual(classify([(9, "Start", "OTHER.#1")], {"StartEx"})[0][-1], "unmatched")


if __name__ == "__main__":
    unittest.main()
