import sys
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "tools"))

import wlkmn_fastboot as fb


class FastBootPatchTests(unittest.TestCase):
    def test_patch_layout_is_unchanged(self):
        offsets = fb.KNOWN_BUILDS["d3268ccc423d8369043a378ba26ebe0b"]
        stub = fb._build_stub(offsets["cave"], offsets["unlink_plt"], offsets["crawl"])
        self.assertEqual(
            stub.hex(),
            "0fb505a038f61aef0028bde80f4001d0002070474df6dab9"
            "2f646174612f776c6b6d6e5f72657363616e00",
        )
        self.assertEqual(fb._enc_bl(offsets["callsite"], offsets["cave"]).hex(), "c0f15efe")
        self.assertEqual(fb._enc_blx(0x1d416c, 0xcfa4).hex(), "38f61aef")
        self.assertEqual(fb._enc_bw(0x1d417c, 0x21534).hex(), "4df6dab9")
        self.assertEqual(stub[fb._OFF_STR:], fb.MARKER_PATH.encode() + b"\x00")

    def test_unknown_build_is_rejected(self):
        self.assertIsNone(fb.is_gated(b"not a real media service"))
        with self.assertRaises(ValueError):
            fb.build_gated_service(b"not a real media service")


if __name__ == "__main__":
    unittest.main()
