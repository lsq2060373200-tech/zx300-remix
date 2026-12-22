import gzip
import importlib.util
from pathlib import Path
import struct
import unittest

spec = importlib.util.spec_from_file_location(
    "remix_boot_image", Path(__file__).resolve().parents[1] / "tools/remix_boot_image.py")
rb = importlib.util.module_from_spec(spec)
spec.loader.exec_module(rb)


def entry(name, data, mode=0o100644, ino=1):
    nameb = name + b"\0"
    fields = [ino, mode, 0, 0, 1, 0, len(data), 0, 0, 0, 0, len(nameb), 0]
    out = b"070701" + b"".join(f"{v:08X}".encode() for v in fields)
    out += nameb
    out += b"\0" * (-len(out) % 4)
    out += data
    out += b"\0" * (-len(out) % 4)
    return out


def cpio(files):
    body = b"".join(entry(name, data, ino=i + 1) for i, (name, data) in enumerate(files))
    return body + entry(b"TRAILER!!!", b"", mode=0, ino=0)


def boot(files, mtk=True):
    payload = gzip.compress(cpio(files))
    if mtk:
        header = bytearray(512)
        header[:4] = b"\x88\x16\x88\x58"
        struct.pack_into("<I", header, 4, len(payload))
        payload = bytes(header) + payload
    header = bytearray(2048)
    header[:8] = b"ANDROID!"
    struct.pack_into("<8I", header, 8, 4, 0x10008000, len(payload),
                     0x11000000, 0, 0, 0, 2048)
    return bytes(header) + b"KERN" + bytes(2044) + payload


def files_of(data):
    parsed = rb.parse_boot(data)
    out = {}
    for item in rb.iter_cpio(parsed["cpio"]):
        out[item["name"]] = parsed["cpio"][item["data_start"]:item["data_end"]]
    return parsed, out


class PatchTests(unittest.TestCase):
    def _files(self):
        return [
            (b"init.rc", b"import init.wampy.rc\n\nservice adbd /sbin/adbd\n\non boot\n    start adbd\n"),
            (b"init.hagoromo.rc",
             b"on init\n"
             b" setenv LD_PRELOAD /system/vendor/unknown321/lib/libdmp_feature.so\n"
             b" keep this line\n"
             b" setenv LD_PRELOAD /system/vendor/unknown321/lib/libsound_service_fw.so\n"),
            (b"init.wampy.rc", b"service wampy /bin/logwrapper /system/vendor/unknown321/bin/wampy\n" * 8),
            (b"keep", b"payload"),
        ]

    def test_renames_init_and_removes_wampy(self):
        init_remix = b"on boot\n  start remix\nservice remix /system/xbin/busybox sh /x\n"
        original = boot(self._files())
        patched = rb.patch_boot_image(original, init_remix)
        parsed = rb.parse_boot(patched)
        _, files = files_of(patched)
        self.assertNotIn(b"init.wampy.rc", files)
        self.assertIn(b"init.remix.rc", files)
        self.assertTrue(files[b"init.remix.rc"].startswith(init_remix))
        self.assertIn(b"import init.remix.rc", files[b"init.rc"])
        self.assertNotIn(b"wampy", files[b"init.rc"])
        self.assertNotIn(b"libdmp_feature.so", files[b"init.hagoromo.rc"])
        self.assertNotIn(b"libsound_service_fw.so", files[b"init.hagoromo.rc"])
        self.assertIn(b"keep this line", files[b"init.hagoromo.rc"])
        self.assertEqual(files[b"keep"], b"payload")
        self.assertEqual(parsed["kernel"], b"KERN")
        self.assertEqual(len(files[b"init.hagoromo.rc"]), len(self._files()[1][1]))
        self.assertEqual(rb.patch_boot_image(patched, init_remix), patched)

    def test_remix_init_must_fit_original_entry(self):
        with self.assertRaises(ValueError):
            rb.patch_boot_image(boot(self._files()), b"x" * 1000)


if __name__ == "__main__":
    unittest.main()
