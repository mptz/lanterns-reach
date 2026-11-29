#!/usr/bin/env python3
"""Import vendored third-party sources into third_party/ (deps/acquisition).

Each library in third_party/vendor.json is fetched from its upstream repository at its
full commit SHA (never a tag), and only the paths listed under "keep" are
copied into third_party/<name>/, replacing what was there. Nothing else in the tree is
touched. The import is then reviewed and committed on its own; local patches,
if any are ever needed, are separate commits on top, so the next import can
reapply them. Needs git and the network; the build needs neither.

usage:
  vendor.py NAME...     import these libraries
  vendor.py --all       import every library
  vendor.py --verify    fetch every library again and report any file in third_party/
                        that differs from upstream (nothing is written)
"""
import filecmp
import json
import os
import shutil
import subprocess
import sys
import tempfile

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
THIRD_PARTY = os.path.join(ROOT, "third_party")
MANIFEST = os.path.join(THIRD_PARTY, "vendor.json")


def git(args, cwd):
    subprocess.run(["git", *args], cwd=cwd, check=True,
                   stdout=subprocess.DEVNULL, stderr=subprocess.PIPE)


def fetch(lib, workdir):
    """A checkout of lib's pinned commit in workdir, verified by SHA."""
    git(["init", "-q"], workdir)
    git(["fetch", "-q", "--depth", "1", lib["repo"], lib["commit"]], workdir)
    git(["checkout", "-q", "FETCH_HEAD"], workdir)
    head = subprocess.run(["git", "rev-parse", "HEAD"], cwd=workdir, check=True,
                          capture_output=True, text=True).stdout.strip()
    if head != lib["commit"]:
        sys.exit(f"vendor: {lib['name']}: fetched {head}, expected {lib['commit']}")


def copy_kept(lib, src, dst):
    for path in lib["keep"]:
        s = os.path.join(src, path)
        d = os.path.join(dst, path)
        if not os.path.exists(s):
            sys.exit(f"vendor: {lib['name']}: '{path}' is not in the upstream tree")
        os.makedirs(os.path.dirname(d), exist_ok=True)
        if os.path.isdir(s):
            shutil.copytree(s, d, ignore=shutil.ignore_patterns(".git"))
        else:
            shutil.copy2(s, d)


def differences(a, b, rel=""):
    """Paths under rel that differ between directory trees a and b."""
    cmp = filecmp.dircmp(a, b)
    out = [os.path.join(rel, n) for n in cmp.left_only + cmp.right_only + cmp.funny_files]
    _, mismatch, errors = filecmp.cmpfiles(a, b, cmp.common_files, shallow=False)
    out += [os.path.join(rel, n) for n in mismatch + errors]
    for sub in cmp.common_dirs:
        out += differences(os.path.join(a, sub), os.path.join(b, sub), os.path.join(rel, sub))
    return out


def main(argv):
    with open(MANIFEST) as f:
        libs = {lib["name"]: lib for lib in json.load(f)["libraries"]}
    if not argv or argv[0] in ("-h", "--help"):
        print(__doc__.strip())
        return 0 if argv else 2
    verify = argv == ["--verify"]
    names = list(libs) if argv in (["--all"], ["--verify"]) else argv
    for name in names:
        if name not in libs:
            sys.exit(f"vendor: no library '{name}' in third_party/vendor.json")
    failed = False
    for name in names:
        lib = libs[name]
        with tempfile.TemporaryDirectory() as tmp:
            checkout = os.path.join(tmp, "checkout")
            os.mkdir(checkout)
            fetch(lib, checkout)
            staged = os.path.join(tmp, "staged")
            os.mkdir(staged)
            copy_kept(lib, checkout, staged)
            dst = os.path.join(THIRD_PARTY, name)
            if verify:
                diff = differences(staged, dst) if os.path.isdir(dst) else ["(missing)"]
                print(f"{name}: {'matches' if not diff else 'DIFFERS'} {lib['tag']} ({lib['commit'][:12]})")
                for path in diff:
                    print(f"  {path}")
                failed |= bool(diff)
            else:
                if os.path.isdir(dst):
                    shutil.rmtree(dst)
                shutil.copytree(staged, dst)
                print(f"{name}: imported {lib['tag']} ({lib['commit'][:12]})")
    return 1 if failed else 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
