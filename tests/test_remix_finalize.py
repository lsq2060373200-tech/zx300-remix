import sys
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "installer"))

from first_install.finalize import finalize_script
from first_install.layout import QEGLFS_STOCK_SHA256


class ScriptTests(unittest.TestCase):
    def test_script_keeps_boot_backup_and_removes_only_wampy_payload(self):
        script = finalize_script("/contents/stage", "/contents/backup", "/dev/block/mmcblk0p8",
                                 "a" * 64, "b" * 64, 1234567, "c" * 64)
        self.assertIn("boot-before.img", script)
        self.assertIn("ZXREMIX_FINALIZED", script)
        self.assertIn(QEGLFS_STOCK_SHA256, script)
        self.assertIn("/system/vendor/unknown321/bin", script)
        self.assertIn("finalize-boot", script)


if __name__ == "__main__":
    unittest.main()
