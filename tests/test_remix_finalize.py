import sys
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "installer"))

from first_install.finalize import FINALIZE_BACKUP_PATHS, FINALIZE_CLEAN_PATHS, FINALIZE_VENDOR, finalize_script
from first_install.layout import QEGLFS_STOCK_SHA256


class ScriptTests(unittest.TestCase):
    def test_script_keeps_boot_backup_and_removes_only_wampy_payload(self):
        script = finalize_script("/contents/stage", "/contents/backup", "/dev/block/mmcblk0p8",
                                 "a" * 64, "b" * 64, 1234567, "c" * 64)
        self.assertIn("boot-before.img", script)
        self.assertIn("ZXREMIX_FINALIZED", script)
        self.assertIn(QEGLFS_STOCK_SHA256, script)
        self.assertIn("/system/vendor/unknown321/bin", script)
        self.assertNotIn("dsee-r20", script)
        self.assertIn("finalize-boot", script)

    def test_dsee_worker_is_not_removed_or_backed_up(self):
        self.assertNotIn("dsee-r20", " ".join(FINALIZE_CLEAN_PATHS))
        self.assertNotIn("dsee-r20", " ".join(FINALIZE_BACKUP_PATHS))
        self.assertNotIn("dsee-r20", " ".join(a + " " + b for a, b in FINALIZE_VENDOR))


if __name__ == "__main__":
    unittest.main()
