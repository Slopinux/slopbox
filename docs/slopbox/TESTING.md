# slopbox tests

Shared rules, deadlines and quality gates: [TESTING.md](https://github.com/Slopinux/slopinux/blob/main/docs/TESTING.md). Statements that cite
STATUS.md for a result from before 2026-12-22 mean [STATUS-ARCHIVE.md](https://github.com/Slopinux/slopinux/blob/main/docs/STATUS-ARCHIVE.md).

- `make slopbox-test-ubsan` (part of `make check`) — the slopbox host suite
  against `slopbox-ubsan`, invoked through a symlink named `slopbox` because the
  dispatcher uses `argv[0]`. Since D-198 it also covers the formats, options, binary
  data and write failures of `strings`, `xxd`, `hexdump`, `base64`, `tee`, `cut`,
  `seq` and `uniq`. Check that `xxd` preserves stdin through a hard link,
  offset-only records emit no padding, and `tee` copies all 32 KiB to both
  files after stdout loses its reader. Both builds copy 8 KiB under a 1 KiB file-size limit
  with SIGXFSZ ignored, checking that `cp -p` reports the write error, leaves
  no new destination and keeps an existing destination's inode (#435).
  The `cp` checks also cover the mode of a new file with umask 022, 077 and 000, and that an
  existing file keeps its mode (slopbox-001).
  `make run-test-slopbox-find-race` (part of `make run-tests`)
  boots `scripts/tests/slopbox-find-race-test.sh`'s initramfs with
  `slopbox-find-race-test` as PID 1 and `slopbox` at `/bin/slopbox`; it also runs the
  issue #134 swapped-directory race in the guest.
  `scripts/tests/slopbox-syscall-test.py` runs a command while the kernel refuses one system call. With it the
  suite tests `cp` as on a filesystem without `O_TMPFILE` (slopbox-004).
  Commands that read lines also get 22 MB of input and lines of 6 MB with a limit of 4 MiB for their memory
  (slopbox-006); `boot.sl` gives them an endless line without a limit.
  `slopbox-rm-race-test.py` moves a directory out of a deep tree while `rm -r` is below it. Without the check of
  slopbox-007, `rm` then removes a file outside the tree.
- `tests/slopbox/fat.sl`, in a booted Slopinux in QEMU — `cp`, `mv` and `ln -f` on a real FAT filesystem, also
  when it is full. `slopbox-fat-image.py` writes the empty filesystem, which QEMU gives to the machine as a disk. A
  kernel with modules needs `virtio_pci`, `virtio_blk` and `vfat`. `make boot-test-slopbox-fat`, part of `make run-tests`.
- `tests/slopbox/boot.sl`, in a booted Slopinux in QEMU (D-240) — what needs root or the links
  in `/bin`: `mount`, `df` and `umount` of a tmpfs with two sets of options, `dmesg`, `insmod`
  of a file that is no module, `chown`, `ps` and `kill`, a copied program that starts, the copy of
  a private file that stays private, and simple uses of other commands. `make run-tests` runs it.
  It also moves files to a tmpfs (slopbox-002): owner, group, set-ID bits and date, a replaced file and symbolic
  link, refused directories, a full filesystem, a destination with the name that `mv` would take for its
  unfinished copy, one filesystem mounted twice, and `mv` as an ordinary user, whom
  a service of its own runs.
  In `Slopinux/slopinux`, `make run-test-sdk` writes this repository from the copy there and does the same, and `make split-test-slopbox`
  runs host suites and `make release` there (D-249).

## What runs here

`make check` runs `slopbox-test`, `slopbox-test-ubsan`, GCC's analyzer for every
C source, a second build of `slopbox` and `slopbox-ubsan`, and the check that `slopbox-ubsan` has
traps and links the UBSan library. `make run-tests` boots `run-test-slopbox-find-race`,
`boot.sl` and `fat.sl`.

## Suites that stay in Slopinux/slopinux

They need other components or whole images. Until the images there take the published `slopbox` package,
they build the copy of these files in that repository, which nobody edits any more. **So no test there sees
a change that is made here.** Before the release of a changed program, run `run-test-slopinit` in a checkout of
Slopinux/slopinux with `slopbox/` and `tests/slopbox/` from here copied over its own.
The package has no UBSan build, so the images of `run-test-slopinit-ubsan`,
`run-test-login-ubsan` and `run-test-stage6-system-ubsan` then have the ordinary `slopbox` beside
the UBSan builds of the components that are still there (D-249).

| Suite | Needs |
|---|---|
| `hostcaps-test` | nothing; it tests a program of the SDK |
| the slopbox checks of `run-test-slopinit` and its variants | `slopinit` and its selftest |
| `slopsh-test`, `slopsh-test-ubsan`, `run-test-slopsh` | `slopsh` |
| the `spam` sandbox and build suites | `spam`, `slopsh` |
| the login, network, graphics, Stage 6 and Stage 10 suites | the images |
| `base-commands-test` (commands, links and packages) | the images |
| `slopbox-test-slopcc`, `slopbox-test-ubsan-slopcc`, the `slopcc` builds and comparisons | `slopcc`; phase 3C of [DECENTRALIZATION.md](https://github.com/Slopinux/slopinux/blob/main/docs/DECENTRALIZATION.md) decides where they run |
