#!/usr/bin/env python3
"""The Dispenser's role headers (design/dispenser.md, "access by header";
versions.md v0.2.23 f): who may include each directly.

  dispenser_lifecycle.h  start, destroy: the app's startup and shutdown, tests
  dispenser_source.h     DispenserSource and registration: source implementations
                         (GoalSource; the Surveyor's actor, v0.2.32)
  dispenser_frame.h      a turn handed to the worker, System's turn: the
                         build's driver and the app's frame loop, tests
  dispenser_system.h     System's intentions and state: the app, tests
  dispenser_reclaim.h    retire: the owners that retire (GoalSource's cleanups)
  (dispenser_lifecycle.h's running and reclaim also serve GoalSource and the
  build: whether to retire, and waiting for their cleanups before their
  storage goes; the Surveyor's actor reads running, its thread's offline
  and online, and System's state: whether to wait for a turn)

The Dispenser itself (src/dispenser.cpp) includes them all. Exits non-zero
naming each include outside its role.

usage: check_dispenser_headers.py SOURCE_DIR
"""
import os
import re
import sys

ALLOWED = {
    "dispenser_lifecycle.h": {"src/app.cpp", "src/goal_source.cpp", "src/terrain_build.cpp", "src/surveyor_actor.cpp"},
    "dispenser_source.h": {"src/goal_source.h", "src/dispenser_frame.h", "src/surveyor_actor.h"},
    "dispenser_frame.h": {"src/terrain_build.cpp", "src/app.cpp", "src/surveyor_actor.cpp"},
    "dispenser_system.h": {"src/app.cpp", "src/surveyor_actor.cpp"},
    "dispenser_reclaim.h": {"src/goal_source.cpp"},
}
ALWAYS = {"src/dispenser.cpp"}
INCLUDE = re.compile(r'^\s*#\s*include\s*"([^"]+)"')


def main(argv):
    if len(argv) != 2:
        print(__doc__)
        return 2
    root = argv[1]
    bad = []
    for top in ("src", "tests"):
        for dirpath, _, files in os.walk(os.path.join(root, top)):
            for name in files:
                if not name.endswith((".h", ".cpp")):
                    continue
                path = os.path.join(dirpath, name)
                rel = os.path.relpath(path, root).replace(os.sep, "/")
                with open(path, encoding="utf-8") as f:
                    for n, line in enumerate(f, 1):
                        m = INCLUDE.match(line)
                        if not m:
                            continue
                        header = os.path.basename(m.group(1))
                        if header not in ALLOWED or rel in ALWAYS or rel.startswith("tests/"):
                            continue
                        if rel not in ALLOWED[header]:
                            bad.append("%s:%d includes %s (allowed: %s)" % (rel, n, header, ", ".join(sorted(ALLOWED[header]))))
    for b in bad:
        print(b)
    print("dispenser headers: %s" % ("%d includes outside their role" % len(bad) if bad else "every include within its role"))
    return 1 if bad else 0


if __name__ == "__main__":
    sys.exit(main(sys.argv))
