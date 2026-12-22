import hashlib
import sys
import unittest
from pathlib import Path


ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "installer"))

from installer import remix


class RemixProbeTests(unittest.TestCase):
    def test_boot_script_does_not_preempt_native_stop(self):
        text = (ROOT / "tools" / "remix_boot.sh").read_text(encoding="utf-8")
        self.assertNotIn("ctl.stop bootanimation", text)

    def test_probe_clears_inherited_preload(self):
        text = (ROOT / "tools" / "remix_qml_probe.cpp").read_text(encoding="utf-8")
        self.assertIn("__attribute__((constructor))", text)
        self.assertIn('unsetenv("LD_PRELOAD")', text)

    def test_shipped_probe_matches_installer_hash(self):
        asset = ROOT / "resources" / "remix-qml-probe" / "libremix_qml_probe.so"
        digest = hashlib.sha256(asset.read_bytes()).hexdigest()
        self.assertIn(digest, remix.PROBE_SHA256)
        self.assertEqual(digest, remix.REQUIRED[remix.PROBE])


if __name__ == "__main__":
    unittest.main()
