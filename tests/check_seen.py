"""ctest seen_check (versions.md v0.2.13 acceptance 7): runs
`beacon --scenario scenarios/terrain/seen.json --check-seen` under Xvfb on
Mesa's lavapipe. Exits 77 (ctest: skipped) without Xvfb or lavapipe.

Usage: check_seen.py BEACON SCENARIO
"""
import os
import shutil
import subprocess
import sys
import tempfile
import time

SKIP = 77
LAVAPIPE = os.environ.get("VK_DRIVER_FILES", "/usr/share/vulkan/icd.d/lvp_icd.json")


def main():
    beacon, scenario = sys.argv[1], sys.argv[2]
    if not shutil.which("Xvfb") or not os.path.exists(LAVAPIPE):
        print("seen_check: skipped (needs Xvfb and lavapipe at %s)" % LAVAPIPE)
        return SKIP
    # A display no one else uses: Xvfb picks one and writes its number.
    read_fd, write_fd = os.pipe()
    xvfb = subprocess.Popen(["Xvfb", "-displayfd", str(write_fd), "-screen", "0", "1024x768x24"],
                            pass_fds=(write_fd,), stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
    os.close(write_fd)
    try:
        number = os.read(read_fd, 16).decode().strip()
        os.close(read_fd)
        if not number:
            print("seen_check: Xvfb didn't start")
            return 1
        env = dict(os.environ, DISPLAY=":" + number, BEACON_GLFW_PLATFORM="x11", VK_DRIVER_FILES=LAVAPIPE)
        with tempfile.TemporaryDirectory() as tmp:
            log = os.path.join(tmp, "seen.log")
            start = time.monotonic()
            run = subprocess.run([beacon, "--no-mouse", "--scenario", scenario, "--check-seen", "--log", log], env=env,
                                 stdout=subprocess.PIPE, stderr=subprocess.STDOUT)
            rc = run.returncode
            lines = open(log).read().splitlines() if os.path.exists(log) else []
            for line in lines:
                if "seen check" in line:
                    print(line.rstrip())
            if rc != 0:  # what went wrong, for the ctest log
                print("\n".join(lines[-20:]))
                print(run.stdout.decode(errors="replace")[-2000:])
            print("seen_check: exit %d after %.1f s" % (rc, time.monotonic() - start))
            return rc
    finally:
        xvfb.terminate()
        xvfb.wait()


if __name__ == "__main__":
    sys.exit(main())
