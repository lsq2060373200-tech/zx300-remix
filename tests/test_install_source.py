import copy
import hashlib
import json
from pathlib import Path
import subprocess
import tempfile
import unittest
from unittest.mock import patch
import zipfile

from installer.first_install import archive, layout
from scripts import check_install_source as source


COMMIT = "a" * 40


class SourceChecks(unittest.TestCase):
    def test_checks_canonical_main_without_release_lookup(self):
        with patch.object(source, "git", side_effect=[
            str(source.ROOT), "", COMMIT, COMMIT + "\trefs/heads/main"
        ]) as git:
            self.assertEqual(source.current_source(), COMMIT)
            git.assert_called_with("ls-remote", "--exit-code",
                                   "https://github.com/lsq2060373200-tech/zx300-remix.git",
                                   "refs/heads/main")

    def test_stale_wrong_ref_dirty_or_offline_cannot_claim_latest(self):
        for tip in ["b" * 40 + "\trefs/heads/main", COMMIT + "\trefs/tags/v1.3",
                    "", subprocess.TimeoutExpired("git", 60)]:
            with self.subTest(tip=tip), patch.object(source, "git", side_effect=[
                str(source.ROOT), "", COMMIT, tip
            ]), self.assertRaises((ValueError, subprocess.TimeoutExpired)):
                source.current_source()
        with patch.object(source, "git", side_effect=[str(source.ROOT), "M README.md"]), \
                self.assertRaises(ValueError):
            source.current_source()


class SourceArchives(unittest.TestCase):
    def setUp(self):
        tmp = tempfile.TemporaryDirectory()
        self.addCleanup(tmp.cleanup)
        self.core = Path(tmp.name) / "core.zip"
        self.full = Path(tmp.name) / "full.zip"
        self.entry = dict(size=1, mode=0o755, sha256=hashlib.sha256(b"x").hexdigest())
        self.lock = {"files": {name: {"sha256": self.entry["sha256"]}
                               for name in archive.RUNTIME_REQUIRED}, "packages": {}}
        self.base = dict(schema=2, kind="first-install-core", version="0.4.0",
                         source_commit=COMMIT, runtime=self.lock,
                         files=dict.fromkeys(layout.REQUIRED, self.entry))
        self.write(self.core, self.base)
        self.complete = copy.deepcopy(self.base)
        self.complete.update(kind="first-install-complete", source_core_sha256=archive.file_sha(self.core))
        self.complete["files"].update(dict.fromkeys(archive.RUNTIME_REQUIRED, self.entry))
        self.write(self.full, self.complete)

    def write(self, target, manifest, content=b"x"):
        with zipfile.ZipFile(target, "w") as z:
            for name in manifest["files"]:
                z.writestr("payload/" + name, content)
            z.writestr("manifest.json", json.dumps(manifest))

    def check(self, commit=COMMIT):
        with patch.object(Path, "read_text", return_value=json.dumps(self.lock)):
            return source.check_archives(commit, self.core, self.full)

    def test_legacy_version_label_is_not_a_revision(self):
        self.assertEqual(self.check()["full_sha256"], archive.file_sha(self.full))
        with self.assertRaises(ValueError):
            self.check("b" * 40)

    def test_mixed_or_modified_archives_are_rejected(self):
        for change in [dict(source_core_sha256="0" * 64), dict(source_commit="b" * 40),
                       dict(files={**self.complete["files"], layout.REQUIRED[0]: dict(self.entry, mode=420)})]:
            self.write(self.full, dict(self.complete, **change))
            with self.assertRaises(ValueError):
                self.check()
        self.write(self.full, self.complete, b"y")
        with self.assertRaises(ValueError):
            self.check()
        self.lock["packages"]["unrelated"] = {}
        with self.assertRaises(ValueError):
            self.check()
