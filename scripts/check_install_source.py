"""Check the source revision and optional locally built first-install archives.

Read-only. Does not fetch a release, connect to a player or authorize deployment.
"""
import argparse
import json
from pathlib import Path
import re
import subprocess
import sys
import zipfile

ROOT = Path(__file__).resolve().parents[1]
REMOTE = "https://github.com/lsq2060373200-tech/zx300-remix.git"
REF = "refs/heads/main"


def git(*args):
    return subprocess.run(
        ["git", *args], cwd=ROOT, check=True, capture_output=True, text=True,
        encoding="utf-8", errors="replace", timeout=60,
    ).stdout.strip()


def current_source():
    if Path(git("rev-parse", "--show-toplevel")).resolve() != ROOT:
        raise ValueError("Run from a separate checkout of zx300-remix")
    if git("status", "--porcelain=v1", "--untracked-files=normal", "--ignore-submodules=none"):
        raise ValueError("Preserve local changes and use a clean checkout of main")
    head = git("rev-parse", "--verify", "HEAD")
    tip = git("ls-remote", "--exit-code", REMOTE, REF)
    if not re.fullmatch("[0-9a-f]{40}", head) or tip != f"{head}\t{REF}":
        raise ValueError("HEAD does not match the current fork main commit")
    return head


def check_archives(commit, core, full):
    # Use the installer's checks for payload bounds, allowed paths and hashes.
    sys.path.insert(0, str(ROOT / "installer"))
    try:
        from first_install.archive import file_sha, inspect
    finally:
        sys.path.pop(0)
    lock = json.loads((ROOT / "installer/first_install/runtime.lock.json").read_text("utf-8"))
    base = inspect(core, complete=False)
    if (base["kind"] != "first-install-core" or base.get("source_commit") != commit
            or base["runtime"] != lock):
        raise ValueError("Core must be built from this commit with its runtime lock")
    digest = file_sha(core)
    manifest = inspect(full)
    expected = dict(base, kind="first-install-complete", source_core_sha256=digest)
    expected["files"] = dict(base["files"])
    for name, spec in lock["files"].items():
        if name in expected["files"]:
            raise ValueError("Runtime overlaps core payload")
        # The lock pins the digest. inspect() already checked the real ZIP size.
        expected["files"][name] = dict(
            mode=0o755, size=manifest["files"][name]["size"], sha256=spec["sha256"]
        )
    if manifest != expected:
        raise ValueError("Full archive does not match this core and locked runtime")
    return {"core_sha256": digest, "full_sha256": file_sha(full)}


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--core", type=Path)
    parser.add_argument("--full", type=Path)
    args = parser.parse_args()
    if bool(args.core) != bool(args.full):
        parser.error("provide both --core and --full, or neither")
    try:
        commit = current_source()
        result = {"remote": REMOTE, "ref": REF, "source_commit": commit}
        if args.core:
            result.update(check_archives(commit, args.core, args.full))
        print(json.dumps(result, indent=2))
        return 0
    except (OSError, ValueError, KeyError, TypeError, zipfile.BadZipFile,
            subprocess.SubprocessError) as error:
        print("Source not verified. Stop before deployment.", error, file=sys.stderr)
        return 1


if __name__ == "__main__":
    sys.exit(main())
