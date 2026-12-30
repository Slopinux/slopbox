#!/usr/bin/env python3
"""ls shows control characters in names as "?" on a terminal, and as they are elsewhere.

Usage: slopbox-ls-pty-test.py PATH-TO-SLOPBOX
"""
import os
import pty
import shutil
import subprocess
import sys

# Each name and what a terminal gets: ESC and newline, CSI as one byte and as UTF-8, a broken
# letter at the end, and letters of two, three and four bytes, which stay.
NAMES = {
    b"a\x1b[2J\n\x7f": b"a?[2J??",
    b"b\x9b2J": b"b?2J",
    b"c\xc2\x9b2J": b"c?2J",
    b"d\xe2\x82": b"d??",
    "e\u00f3\u20ac\U0001f600".encode(): "e\u00f3\u20ac\U0001f600".encode(),
}


def on_terminal(command):
    master, slave = pty.openpty()
    with subprocess.Popen(command, stdout=slave) as process:
        os.close(slave)
        output = b""
        while True:
            try:
                data = os.read(master, 4096)
            except OSError:  # Linux: nobody has the other end any more
                break
            if not data:
                break
            output += data
    os.close(master)
    if process.returncode != 0:
        sys.exit(f"{command} has status {process.returncode}")
    return output.replace(b"\r\n", b"\n")


def expect(what, output, expected):
    if output != expected:
        sys.exit(f"slopbox-ls-pty-test: FAIL: {what}: {output!r}, not {expected!r}")


def main():
    box = sys.argv[1]
    shutil.rmtree("ls-names", ignore_errors=True)
    os.mkdir("ls-names")
    for name in NAMES:
        os.symlink(name, b"ls-names/" + name)
    names = b"".join(name + b"\n" for name in NAMES)
    shown = b"".join(name + b"\n" for name in NAMES.values())
    expect("ls in a pipe", subprocess.check_output([box, "ls", "ls-names"]), names)
    expect("ls on a terminal", on_terminal([box, "ls", "ls-names"]), shown)
    for name, visible in NAMES.items():
        path = b"ls-names/" + name
        expect("ls FILE", on_terminal([box, "ls", path]), b"ls-names/" + visible + b"\n")
        long = on_terminal([box, "ls", "-l", path])
        if not long.endswith(b" ls-names/" + visible + b" -> " + visible + b"\n"):
            sys.exit(f"slopbox-ls-pty-test: FAIL: ls -l: {long!r}")
    print("slopbox-ls-pty-test: PASS")


main()
