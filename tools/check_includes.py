"""The Cartographer's include boundary (worldgen/cartographer's build
boundary, deps/tooling; versions.md v0.2.11 step a, acceptance 2).

Every source under SOURCE_DIR may reach, through #include, only:
  - the standard library and glm, BLAKE3, utf8proc and Tracy (angle
    includes);
  - the Cartographer's own headers (src/cartographer/);
  - the project headers in ALLOWED below, and whatever they include, which
    must itself be allowed (the check follows quoted includes transitively).
Anything else (the world, chunks, the Surveyor, the state table, ...) fails,
naming the header and the chain of includes that reached it.

usage: check_includes.py SRC_DIR SOURCE_DIR
"""
import os
import re
import sys

# The one list of project headers the Cartographer may see (relative to src/).
ALLOWED = {
    "coords.h", "chunk_coord.h",                     # coordinates
    "brick.h", "digest.h", "hash.h", "fatal.h",      # the Brick and what it needs
    "log.h", "telemetry.h", "profiling.h",           # side effects outside the API
    "uid.h",                                         # BLAKE3 key derivation (owner, 2026-11-29)
    "noise/lattice.h",                               # the worldwide noise field (v0.2.16 step d)
    "worker_marker.h",                               # the worker marker the entry checks read (v0.2.23 d)
}
OWN_DIR = "cartographer"
ANGLE_PREFIXES = ("glm/", "tracy/")
ANGLE_FILES = {"blake3.h", "utf8proc.h"}

INCLUDE = re.compile(r'^\s*#\s*include\s*([<"])([^>"]+)[>"]')


def angle_allowed(name):
    if name in ANGLE_FILES or name.startswith(ANGLE_PREFIXES):
        return True
    return "." not in name  # the standard library's headers have no extension


def includes(path):
    with open(path, encoding="utf-8") as f:
        for n, line in enumerate(f, 1):
            m = INCLUDE.match(line)
            if m:
                yield n, m.group(1), m.group(2)


def resolve(src, including, name):
    for base in (os.path.dirname(including), src):
        p = os.path.normpath(os.path.join(base, name))
        if os.path.isfile(p):
            return p
    return None


def project_name(src, path):
    return os.path.relpath(path, src).replace(os.sep, "/")


def allowed_project(name):
    return name in ALLOWED or name.startswith(OWN_DIR + "/")


def main(src, sources):
    src = os.path.abspath(src)
    errors = []
    seen = set()
    stack = []
    for root, _, files in os.walk(sources):
        for f in sorted(files):
            if f.endswith((".cpp", ".h")):
                stack.append((os.path.join(root, f), [os.path.relpath(os.path.join(root, f))]))
    while stack:
        path, chain = stack.pop()
        if path in seen:
            continue
        seen.add(path)
        for n, kind, name in includes(path):
            where = " -> ".join(chain) + f":{n}"
            if kind == "<":
                if not angle_allowed(name):
                    errors.append(f"{where}: <{name}> is not an allowed library header")
                continue
            p = resolve(src, path, name)
            if p is None:
                errors.append(f"{where}: \"{name}\" not found")
                continue
            rel = project_name(src, p)
            if rel.startswith(".."):
                errors.append(f"{where}: \"{name}\" is outside src/")
            elif not allowed_project(rel):
                errors.append(f"{where}: \"{rel}\" is outside the Cartographer's allowed headers")
            else:
                stack.append((p, chain + [rel]))
    for e in errors:
        print(e)
    print(f"{'FAIL' if errors else 'OK'}: {len(errors)} disallowed include(s) from {sources}")
    return 1 if errors else 0


if __name__ == "__main__":
    if len(sys.argv) != 3:
        print(__doc__)
        sys.exit(2)
    sys.exit(main(sys.argv[1], sys.argv[2]))
