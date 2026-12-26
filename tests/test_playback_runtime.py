"""Build and run the production playback policy against injected clocks and I/O."""
import hashlib
import json
import os
from pathlib import Path
import re
import shlex
import shutil
import subprocess
import tempfile
import unittest


ROOT = Path(__file__).resolve().parents[1]
SRC = ROOT / "tools/native-cloud"


def launcher_key_test(root):
    """Recreate the production relative includes without an AstraPod checkout."""
    lock = json.loads((ROOT / "upstream.lock.json").read_bytes())["astrapod"]
    patch = (ROOT / lock["patch"]).read_bytes()
    if hashlib.sha256(patch).hexdigest() != lock["patch_sha256"]:
        raise ValueError("AstraPod patch checksum mismatch")
    name = "firmware/export/zx300-hotkey.h"
    marker = f"diff --git a/{name} b/{name}\n".encode()
    if patch.count(marker) != 1:
        raise ValueError("Expected one hotkey header in the locked patch")
    block = patch.split(marker, 1)[1].split(b"\ndiff --git ", 1)[0]
    hunk = re.search(rb"\n--- /dev/null\n\+\+\+ b/firmware/export/zx300-hotkey\.h\n"
                     rb"@@ -0,0 \+1,(\d+) @@\n", block)
    lines = block[hunk.end():].splitlines() if hunk else []
    if not lines or len(lines) != int(hunk[1]) or any(not line.startswith(b"+") for line in lines):
        raise ValueError("Expected a complete new hotkey header")
    header = root / "sources/astrapod" / name
    header.parent.mkdir(parents=True)
    header.write_bytes(b"".join(line[1:] + b"\n" for line in lines))
    tools = root / "tools"
    tools.mkdir()
    for file in ("test_zx300_launcher_keys.c", "zx300_launcher_keys.h", "zx300_hotkey.h"):
        shutil.copyfile(SRC.parent / file, tools / file)
    return tools / "test_zx300_launcher_keys.c"


class PlaybackRuntime(unittest.TestCase):
    def run_native(self, name, *, cjson=False):
        with tempfile.TemporaryDirectory() as td:
            exe = Path(td) / (name + (".exe" if os.name == "nt" else ""))
            source = (launcher_key_test(Path(td)) if name == "zx300_launcher_keys"
                      else SRC / ("test_" + name + ".c"))
            cmd = shlex.split(os.environ.get("CC", "cc"))
            cmd += ["-std=c11", "-D_DEFAULT_SOURCE", "-O1", "-UNDEBUG", "-Wall", "-Wextra",
                    "-Werror", str(source)]
            if cjson:
                deps = Path(os.environ.get("CJSON_DIR", ROOT / "build/audio-test-deps"))
                cmd += ["-I" + str(deps), str(deps / "cJSON.c"), "-lm"]
            if os.environ.get("ZX_TEST_SANITIZE") == "1":
                cmd += ["-fsanitize=address,undefined", "-fno-sanitize-recover=all"]
            subprocess.run(cmd + ["-o", str(exe)], check=True, timeout=120)
            subprocess.run([str(exe)], check=True, timeout=90)

    def test_account_restore(self):
        self.run_native("account_session")

    def test_session(self):
        self.run_native("playback_session")

    def test_playback_companions(self):
        self.run_native("playback_companions")

    def test_engine(self):
        self.run_native("playback_engine", cjson=True)

    def test_launcher_key_ownership(self):
        self.run_native("zx300_launcher_keys")

    def test_pcm_lowpower(self):
        self.run_native("pcm_lowpower")

    def test_pcm_idle_restore(self):
        self.run_native("pcm_idle_restore")

    def test_pcm4_idle_guard(self):
        self.run_native("pcm4_idle_guard")

    def test_pcm4_mode_lease(self):
        self.run_native("pcm4_mode_lease")

    def test_analyzer_transport(self):
        self.run_native("analyzer_service", cjson=True)

    def test_output(self):
        self.run_native("output_policy")


if __name__ == "__main__":
    unittest.main()
