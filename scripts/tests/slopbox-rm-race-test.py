#!/usr/bin/env python3
"""rm -r must not follow a directory that somebody moves out of the tree while it works.

Usage: slopbox-rm-race-test.py PATH-TO-SLOPBOX

rm keeps only the last levels of a deep tree open and goes back through "..". Here a directory in
the middle is moved to outside/ while rm removes many files far below it. So ".." leads to
outside/ then, where rm must stop. Its own files, with the names of those in the tree, must stay.
"""
import os
from pathlib import Path
import shutil
import signal
import subprocess
import sys
import time

DEPTH, MOVED, FILES = 80, 20, 20000


def attempt(box, work):
    """One try. Returns whether the directory was moved while rm was below it."""
    shutil.rmtree(work, ignore_errors=True)
    outside = work / "outside"
    outside.mkdir(parents=True)
    (outside / "0").touch()
    levels = [work / "tree"]
    for _ in range(DEPTH):
        levels.append(levels[-1] / "d")
    levels[-1].mkdir(parents=True)
    for level in levels[:-1]:
        (level / "0").touch()
    for i in range(FILES):
        (levels[-1] / f"{i}").touch()
    deepest = os.open(levels[-1], os.O_RDONLY | os.O_DIRECTORY)
    size = len(os.listdir(deepest))
    rm = subprocess.Popen([box, "rm", "-r", work / "tree"], stderr=subprocess.PIPE)
    while rm.poll() is None and len(os.listdir(deepest)) == size:
        time.sleep(0.0001)
    if rm.poll() is not None:
        sys.exit("slopbox-rm-race-test: FAIL: rm ended before it reached the files")
    rm.send_signal(signal.SIGSTOP)
    os.waitid(os.P_PID, rm.pid, os.WSTOPPED | os.WEXITED | os.WNOWAIT)
    in_time = len(os.listdir(deepest)) > 0
    if in_time:
        levels[MOVED].rename(outside / "d")
    os.close(deepest)
    rm.send_signal(signal.SIGCONT)
    message = rm.communicate(timeout=60)[1].decode()
    if not in_time:
        return False
    if not (outside / "0").exists():
        sys.exit("slopbox-rm-race-test: FAIL: rm removed a file outside the tree")
    if rm.returncode != 1 or "was moved meanwhile" not in message:
        sys.exit(f"slopbox-rm-race-test: FAIL: status {rm.returncode}: {message}")
    if not (outside / "d").is_dir():
        sys.exit("slopbox-rm-race-test: FAIL: rm removed a directory outside the tree")
    return True


def main():
    for _ in range(10):
        if attempt(sys.argv[1], Path("rm-race").resolve()):
            print("slopbox-rm-race-test: PASS")
            return
    sys.exit("slopbox-rm-race-test: FAIL: the directory was never moved in time")


main()
