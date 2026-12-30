#!/usr/bin/env python3
"""Run a command for which the kernel refuses one system call, as some filesystems do.

Usage: slopbox-syscall-test.py CALL ERRNO COMMAND...

CALL is a name of CALLS below and ERRNO a name such as EOPNOTSUPP, or KILL to end the command
with SIGSYS, which shows that it made the call. The filter (seccomp(2)) needs no privilege.
The exit status is that of the command, or 128 and the signal.
"""
import ctypes
import errno
import os
import struct
import subprocess
import sys

O_TMPFILE = 0o20000000
# The number on x86_64, and which bits of which argument must be set for the call to be refused.
CALLS = {"tmpfile": (257, 2, O_TMPFILE), "fsync": (74, 0, 0), "sync": (162, 0, 0)}
PR_SET_SECCOMP, PR_SET_NO_NEW_PRIVS, SECCOMP_MODE_FILTER = 22, 38, 2
LOAD, EQUAL, AND, RETURN = 0x20, 0x15, 0x54, 0x06  # bpf(4): word, ==, &, the result
ALLOW, ERRNO, KILL = 0x7fff0000, 0x00050000, 0x80000000


def refuse(call, result):
    number, argument, bits = CALLS[call]
    program = b"".join(struct.pack("HBBI", *step) for step in (
        (LOAD, 0, 0, 0),                      # the number of the call
        (EQUAL, 0, 4, number),
        (LOAD, 0, 0, 16 + 8 * argument),      # the low half of the argument
        (AND, 0, 0, bits),
        (EQUAL, 0, 1, bits),
        (RETURN, 0, 0, result),
        (RETURN, 0, 0, ALLOW)))
    code = ctypes.create_string_buffer(program, len(program))
    filter_ = ctypes.create_string_buffer(struct.pack("HxxxxxxP", len(program) // 8, ctypes.addressof(code)))
    libc = ctypes.CDLL(None, use_errno=True)
    if (libc.prctl(PR_SET_NO_NEW_PRIVS, 1, 0, 0, 0) != 0 or
            libc.prctl(PR_SET_SECCOMP, SECCOMP_MODE_FILTER, filter_, 0, 0) != 0):
        raise OSError(ctypes.get_errno(), "prctl")


def main():
    call, name, *command = sys.argv[1:]
    result = KILL if name == "KILL" else ERRNO | getattr(errno, name)
    # Signals that the caller ignores stay ignored.
    status = subprocess.run(command, restore_signals=False,
                            preexec_fn=lambda: refuse(call, result)).returncode
    sys.exit(status if status >= 0 else 128 - status)


main()
