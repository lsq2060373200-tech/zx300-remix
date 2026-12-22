import hashlib
import sys
import unittest
from pathlib import Path


ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "installer"))

from installer import remix
from installer.first_install import layout


class RemixProbeTests(unittest.TestCase):
    def test_boot_script_does_not_preempt_native_stop(self):
        text = (ROOT / "tools" / "remix_boot.sh").read_text(encoding="utf-8")
        self.assertNotIn("ctl.stop bootanimation", text)
        self.assertNotIn("ui-ready", text)

    def test_probe_clears_inherited_preload(self):
        text = (ROOT / "tools" / "remix_qml_probe.cpp").read_text(encoding="utf-8")
        self.assertIn("__attribute__((constructor))", text)
        self.assertIn('unsetenv("LD_PRELOAD")', text)

    def test_shipped_probe_matches_installer_hash(self):
        asset = ROOT / "resources" / "remix-qml-probe" / "libremix_qml_probe.so"
        digest = hashlib.sha256(asset.read_bytes()).hexdigest()
        self.assertIn(digest, remix.PROBE_SHA256)
        self.assertEqual(digest, remix.REQUIRED[remix.PROBE])

    def test_retired_qeglfs_helpers_are_not_shipped(self):
        for binary, source in (
            ("sony-qt-probe-patch", "sony_qt_probe_patch.c"),
            ("sony-probe-send", "sony_probe_send.c"),
        ):
            self.assertFalse((ROOT / "tools" / source).exists())
            self.assertNotIn(
                "system/vendor/rockbox-zx300/" + binary, layout.REQUIRED
            )
        self.assertFalse(
            (ROOT / "tools" / "zx300_sony_cloud_entry_remix_probe.sh").exists()
        )


if __name__ == "__main__":
    unittest.main()
