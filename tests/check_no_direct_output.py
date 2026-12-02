"""CTest check (versions.md v0.2.7, acceptance 7): nothing in the engine's
sources prints except through the logger. Fails on any direct write to
stderr or stdout in src/ (and its subdirectories) outside src/log.cpp.

usage: check_no_direct_output.py SRC_DIR
"""
import os
import re
import sys

DIRECT = re.compile(
    r"\b(std::)?(fprintf|fputs|fputc|fwrite)\s*\(\s*(stderr|stdout)\b"
    r"|\b(std::)?(printf|puts|perror|putchar)\s*\("
    r"|\bstd::(cout|cerr|clog)\b")
ALLOWED = {"log.cpp"}  # the logger's own sinks


def main(src):
    found = []
    names = sorted(os.path.relpath(os.path.join(root, f), src)
                   for root, _, files in os.walk(src) for f in files)  # src/ and its subdirectories
    for name in names:
        if name in ALLOWED or not name.endswith((".cpp", ".h")):
            continue
        with open(os.path.join(src, name), encoding="utf-8") as f:
            for n, line in enumerate(f, 1):
                code = line.split("//", 1)[0]
                if DIRECT.search(code):
                    found.append(f"{name}:{n}: {line.strip()}")
    for f in found:
        print(f"direct output (use LOG_*, log.h): {f}")
    print(f"{'FAIL' if found else 'OK'}: {len(found)} direct write(s) in {src}")
    return 1 if found else 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1]))
