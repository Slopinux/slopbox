# slopbox decisions

Decisions that apply only to slopbox. New ones are numbered `slopbox-NNN`,
starting at 001. The older `D-NNN` entries keep their numbers; the rules and the
index of those numbers are in
[docs/DECISIONS.md](https://github.com/Slopinux/slopinux/blob/main/docs/DECISIONS.md).

---

## D-224 — Symlink-safe cp targets and descriptor-anchored rm recursion

**Date:** 2026-12-20 (#131, #132).

- **cp (review #435, 2026-12-21):** open existing destinations in place.
  For a new name, pin the directory and write an anonymous `O_TMPFILE`.
  `linkat(AT_EMPTY_PATH)` publishes it only after successful copying and
  mode changes. This replaces the original `O_CREAT | O_EXCL` approach:
  no partial file on write failure and no check-then-unlink race. A name
  created concurrently, including a dangling symlink, blocks publication.
  Creating a new file requires filesystem support for anonymous files and
  permission to link the open inode; otherwise fail without publishing it.
  (slopbox-004 changes this for filesystems without anonymous files.)
  Existing files retain their inode and can be partially overwritten on error.
  Reject non-regular destinations, clear set-ID bits before
  transferring data, and preserve `-p` permissions with mode 01777 (ownership
  is not copied, so set-ID bits are never granted).
- **rm -r:** open the parent and each directory with `O_DIRECTORY | O_NOFOLLOW`
  and verify dev/ino before reading; remove children relative to the open
  directory descriptor (`unlinkat`/`fstatat`) and reject a trailing slash on a
  non-directory rather than following a symlink. A swap during traversal then
  unlinks the link itself and never descends into its target. Ancestors named
  by the caller are resolved by the kernel before the first open (path name
  semantics), but no descendant lookup or removal uses the mutable pathname.
  (slopbox-007 keeps these rules for deep trees too.)
- **Tests:** host `slopbox-test` covers live and dangling destination symlinks,
  set-ID clearing with `cp -p`, trailing-slash directory symlinks and nested
  symlinks; run in regular and UBSan builds.

## D-021 — slopbox is a multi-call binary with a narrow first command set

- **Date:** 2026-12-03 · **Status:** accepted (owner started Stage 4 while Stage 3
  follow-ups remain open).
- **Problem:** Stage 4 needs the utility set from docs/VISION.md, but one binary per
  command would duplicate argument parsing, error formatting and dispatch, and the
  project has no shell yet.
- **Choice:** one `slopbox` binary. `slopbox CMD ARGS...` dispatches; a symlink named
  `CMD` pointing at `slopbox` invokes the same command. Each command is a separate
  source file returning an SSI exit code; shared helpers live in `slopbox/common.c`.
  **2026-12-17 (#288):** finish stdout at dispatch, including help paths. Check
  both the final flush and sticky stream errors, since an earlier line flush
  can already have discarded the buffer. Report one write error per invocation
  and preserve command-specific failures such as grep's status 2.
  The first increment implemented:
  - filesystem: `ls mkdir rmdir rm cp mv ln readlink stat touch chmod chown`
  - text: `echo cat head tail wc printf`
  - system information: `uname env date id whoami`
  Stage 4 #5 added the remaining VISION commands (`find grep sort ps kill df mount
  umount dmesg`) with the narrower semantics recorded in D-022. `cp` copies regular
  files only; `rm -r` implements recursion; `chown` accepts numeric IDs; `id`/`whoami`
  do not read a user database until Stage 6.
- **Why:** a multi-call binary keeps the image small, gives every command identical
  diagnostics and exit-code handling, and is what slopsh invokes. The
  command split lets each command be tested and reviewed independently.
- **Consequences:** symlinks are part of the image contract and must be reproducible;
  dispatch by `argv[0]` has no PATH search. Unsupported options fail with status 2
  rather than being silently ignored. Numeric `chown` and `id` are deliberately
  narrower than POSIX until users exist.

## D-022 — Stage 4 #5 commands use narrow, documented subsets

- **Date:** 2026-12-03 · **Status:** accepted. Owner asked for the remaining Stage 4
  commands; the subsets below avoid a regex engine, a passwd database and a mount table
  parser that the project does not have yet.
- **Choice:**
  - `find` supports paths, `-name` (with `*` and `?` only), `-type f|d|l` and `-print`;
    it uses `lstat()` and never follows symlinks.
  - `grep` matches fixed strings only, with `-c -i -l -n -q -v` (ASCII case folding).
    A pattern containing the BRE metacharacters `^ $ . * [ \` is rejected with a
    diagnostic unless `-F` is given, so a regex-looking pattern cannot silently search
    for its literal text; `-E` is rejected. It returns 0 on a match, 1 on no match and
    2 on usage or I/O errors.
  - `sort` is stable, compares bytes by default, and supports `-n` (decimal numeric
    prefix, no exponent), `-r` and `-u`.
  - `ps` reads `/proc/PID/stat` and prints `PID PPID STAT COMMAND` using the kernel
    `comm`; `-e`, `-A` and `-a` are accepted as "all processes".
  - `kill` accepts numeric signals 0–64 and the usual uppercase names, including a
    `SIG` prefix; it does not accept negative process-group ids yet.
  - `df` uses `statfs(2)` for each path, reports 1K blocks (or `-h`), and uses the path
    as the filesystem name.
  - `mount` supports `-r`, `-w`, `-t`, `-o` and the common `ms_*` flags, including
    both the negative and positive forms (`noexec`/`exec`, `nosuid`/`suid`,
    `nodev`/`dev`, `sync`/`async`, `noatime`/`atime`, `nodiratime`/`diratime`) and
    `relatime`/`strictatime`; unrecognised `-o` tokens are passed as filesystem data.
    `umount` supports `-f` and `-l`. Neither reads `/etc/fstab` or lists mounts.
  - `dmesg` uses `klogctl()` (`syslog(2)`), strips the leading `<N>` priority marker
    from each line and supports `-c` to clear the ring after reading.
- **sloplibc additions:** `statfs`, `fstatfs`, `klogctl` and the `sys/statfs.h` /
  `sys/klog.h` headers, with the x86_64 layouts checked by static assertions.
- **Why:** these are the smallest useful implementations for the booted system and
  slopsh's first scripts; the omitted features need components that arrive later
  (a regex engine, users, fstab/disk management).
- **Evidence:** `make check` (191 `slopbox-test` checks plus the guard unit test,
  `libc-test` host and UBSan runs), `make analyze` (86 sources) and the QEMU
  `run-test-slopinit` suite, which mounts and unmounts tmpfs and exercises every new
  command.
- **Consequences:** `grep` is not POSIX BRE/ERE; `sort -n` does not parse exponents;
  `ps` shows only the short command name; `kill` cannot signal a process group by a
  negative id; `df` does not resolve mount sources; `mount`/`umount` are privileged
  commands with host tests limited to usage errors.

## D-190 — slopbox applet help is declared per command

- **Date:** 2026-12-17 · **Status:** accepted.
- **Problem:** the dispatcher answered both `--help` and `-h` for every applet before
  running it, so `df -h` printed usage instead of human-readable sizes and `echo -h` /
  `echo --help` printed usage instead of their text (issue #313).
- **Choice:** each command table entry declares which lone second argument the
  dispatcher answers as help. Most applets keep both `--help` and `-h`; `df` declares
  only `--help` and handles `-h` itself; `echo` declares neither because its non-option
  arguments are text. The dispatcher still answers top-level `slopbox --help` and `-h`.
- **Why:** the shared help path avoids duplicating usage handling in every applet while
  letting applets whose options or operands use `-h` or `--help` own those arguments.
- **Consequences:** an applet that adds its own `-h` option or treats `--help` as data
  must clear the matching flag in its command table entry. Other applets keep printing
  `usage: NAME ...` on stdout with status 0 for `-h` and `--help`.

## D-198 — slopbox adds data and pipeline applets

- **Date:** 2026-12-19 · **Status:** accepted (owner request: more slopbox functions,
  for example `strings`, `xxd`/`hexdump`).
- **Problem:** Stage 4 covered the core filesystem, text and system commands, but
  inspecting binary data, encoding/decoding, splitting input and the usual small
  pipeline filters required missing programs or a shell script.
- **Choice:** eight new applets, each with a narrow documented subset:
  - `strings [-n LEN] [-t d|o|x] [FILE...]`: printable ASCII is 0x20–0x7e plus tab;
    default minimum 4; offsets start at zero for each file and are printed
    7-wide in decimal, octal or hex; no operands or `-` reads standard input.
  - `xxd [-l LEN] [-s OFFSET] [-c COLS] [-g GROUP] [-p] [-r] [-u] [FILE [OUTFILE]]`:
    columns default 16 (30 with `-p`), groups default 2, columns/group 1–256;
    `-p` is continuous hex, `-u` uppercases hex digits (the offset stays lowercase),
    and `-r` reverses the normal dump or plain hex with `-p`. `-s` and `-l` apply
    only forward. Reverse refuses backwards/overlapping offsets, malformed lines,
    odd or invalid plain hex, and zero-fills gaps up to 16 MiB only after
    decoding the record's first byte. Compare the open descriptors with
    `fstat` (including stdin) before truncating a regular output file, so
    aliases and path changes cannot bypass the device/inode check.
  - `hexdump [-C] [-b] [-x] [-n LEN] [-s OFFSET] [-v] [FILE]`: `-C` is the canonical
    byte/ASCII form, `-x` two-byte little-endian words with wide columns, `-b`
    octal bytes, and the default two-byte little-endian hex form; 16 bytes per line,
    duplicate full rows squeeze to `*`, `-v` disables that, and the final offset line
    appears after any shown data. Only one format flag may be selected.
  - `base64 [-d] [FILE...]`: encodes with 76-column wrapping and a final newline only
    for non-empty input; `-d` ignores ASCII whitespace, accepts an unpadded final
    group of two or three characters, and rejects invalid characters, misplaced
    padding and a one-character remainder. Files are concatenated; `-` is stdin.
  - `tee [-a] [FILE...]`: copies raw bytes from stdin to stdout and each file; `-a`
    appends; a failed open or write is named, the other outputs keep receiving data
    and the status is 1. The applet ignores SIGPIPE so a closed pipe takes
    the same write-error path. With stderr closed, the dispatcher reserves descriptor 2
    so that no output file collects messages.
  - `cut [-s] [-d DELIM] (-b LIST | -c LIST | -f LIST) [FILE...]`: lists accept
    `N`, `N-M`, `N-`, `-M` separated by commas or blanks, 1-based and ascending;
    `-b`/`-c` select bytes, `-f` fields with a one-byte delimiter (tab default),
    `-s` drops delimiter-less lines in field mode. Attached forms `-d:`, `-f1,3`,
    `-b1-3` are accepted. Lines without a delimiter pass unchanged unless `-s`;
    an unterminated last line stays unterminated; overlapping positions print once.
  - `seq [FIRST [INCREMENT]] LAST`: signed 64-bit integers only, defaults
    `FIRST=1` and `INCREMENT=1`, zero increment is an error, and the loop checks
    bounds so `INT64_MIN`/`INT64_MAX` endpoints terminate.
  - `uniq [-c] [-d] [-u] [FILE]`: filters adjacent equal lines; `-c` prefixes a
    7-wide count and space, `-d` keeps duplicate groups, `-u` keeps single lines
    (`-d` with `-u` is refused); emitted lines end in a newline, as in the common
    tool.
  All applets share the dispatcher, validate their input, report write failures once
  and need no new sloplibc functions. The symlink lists of the slopinit initramfs,
  login initramfs and Stage 6 root image include every new name.
- **Why:** these are everyday inspection, encoding and pipeline tools. Their narrow
  subsets fit the project's small-command model without new libraries, regexes or
  locale tables, and they are available both as `slopbox CMD` and through symlinks.
- **Consequences:** unsupported options and forms fail with status 2 (usage) or 1
  (data/I/O) rather than being ignored. Specific limits: `strings` has no encoding
  or `-a`/`-f` modes; `xxd` has no `-i`, bit order or diff mode, needs the normal
  dump syntax (ASCII is not checked), and caps reverse offset gaps at 16 MiB;
  `hexdump` has no custom format strings or multiple files; `base64` has no wrap
  width option; `cut` has one-byte delimiters and no output delimiter option;
  `seq` has no floating point; `uniq` has one input file and no `-i`/`-s`/`-w`;
  `tee` has no `-p` flag. Negative `xxd -s` offsets are not supported (offsets
  are non-negative).
- **Evidence:** `make slopbox-test` and `make slopbox-test-ubsan` PASS 402 checks
  each; `make analyze`, `make decisions-check`, `make object-deps-test`,
  `make slopinit-initramfs-test` and `make login-initramfs-test` PASS (see
  STATUS.md for the run output).

## slopbox-001 — `cp` gives a new file the mode of the source

**Date:** 2026-12-28, proposed for review (Slopinux/slopinux#601).

- **Problem:** without `-p`, `cp` created every new file with mode 0666 less the
  umask. With umask 022, the copy of a 0600 file was readable by everybody, and the
  copy of a 0755 program could not be started.
- **Choice:** as POSIX says, a new file gets the permission bits of the source
  less the umask. The mode comes from `fstat` on the open source and is given to
  the `openat` that creates the anonymous file, where the kernel applies the
  umask. So the new file never has more permissions than the source, not even
  while it is written. A source without write permission, such as 0444, can be
  copied: the mode does not limit the descriptor that creates the file.
- **What stays the same:** an existing destination keeps its own mode and loses its
  set-ID bits. `cp -p` is unchanged (since 2026-12-30 it keeps the times too, as POSIX says). Without `-p`, a new file never gets set-ID bits
  or the sticky bit.

## slopbox-002 — `mv` moves files to another filesystem

**Date:** 2026-12-29, proposed for review (Slopinux/slopbox#5).

- **Problem:** `mv` only called `rename`, which the kernel refuses with `EXDEV` between two filesystems, and also
  between two mounts of one filesystem. So a file could not be moved from `/tmp` to a disk.
- **Choice:** only after `EXDEV`, `mv` copies the file and then removes the source, as POSIX says. The copy is made
  in the directory of the destination under a name of its own, `.mv-PID-N`, readable only by its owner. N counts up
  to 99 while the name is taken or is that of the destination. The copy gets the
  owner, group, mode and times, goes to the disk (`fsync`), and then replaces the destination with `rename`. The
  source is removed last. So a destination never holds half a file, a symbolic link there is replaced and not
  followed, and a failure at any point leaves at least one whole file.
- **What cannot be kept** is reported, but `mv` still succeeds (POSIX). Without the owner or group, the copy has no
  set-ID bits.
- **When the source changes** during the copy (another inode, size or modification time), `mv` fails and
  leaves the source. It looks before the copy gets its final name and again before the source is removed. A program that writes
  between this last look and the removal can still lose what it wrote.
- **The same file under two names**, through a second mount, is refused: replacing one name and then removing the
  other would lose it.
- **Limits:** directories and special files are refused with a message, because `slopbox` has no recursive copy yet.
  The owner of a symbolic link is not kept: the library has no call for it. Extended attributes are not
  kept, and holes in a file are written out. A `mv` that is killed can leave its `.mv-PID-N` file. If the source cannot be
  removed, both files stay and `mv` fails.
- **`EXDEV`** is defined in `slopbox/fs.c` while the library of the pinned SDK does not name it.

## slopbox-003 — `ln -f` replaces a file without removing it first

**Date:** 2026-12-30, proposed for review (Slopinux/slopbox#7).

- **Problem:** `ln -f` removed LINK and then tried to make the link. If that failed, the file was lost.
- **Choice:** the link is made in the same directory under a temporary name, `.ln-PID-N`, and then replaces LINK with
  `rename`. So LINK always exists, and stays what it was after an error. This is the code that `mv` has for its
  unfinished copy (slopbox-002).
- **LINK is TARGET itself:** an error, as POSIX says, and nothing changes. With `-s`, TARGET is looked up from the
  directory of LINK and also from the current directory: `ln -sf b dir/b` would make a link to itself, and with
  `ln -sf dir/b dir/b` people mean the file that they see. Two different names of one file are no error for `ln -f`.
- **Limit:** a killed `ln` can leave its `.ln-PID-N` link.

## slopbox-004 — `cp` makes new files on FAT too

**Date:** 2026-12-30, proposed for review (Slopinux/slopbox#8). It changes D-224.

- **Problem:** FAT has no files without a name, so `cp` could not make a new file on a USB stick or the EFI
  partition. D-224 accepted that.
- **Choice:** only where the filesystem refuses `O_TMPFILE`, `cp` writes to a file with a name of its own in the same
  directory, `.cp-PID-N`, and renames it when it is complete. This is the code of `mv` (slopbox-002). After an error
  it removes that file, so the final name never has half a file.
- **Limits, only there:** a killed `cp` can leave its `.cp-PID-N` file. `cp` looks for the final name just before the
  rename; a file that another program makes in the moment between the two is replaced.

## slopbox-005 — `date -s` sets the system's clock and the hardware clock

**Date:** 2026-12-30, proposed for review (Slopinux/slopbox#12).

- **Problem:** nothing could set the clock. With a wrong hardware clock, SPAM refuses its repositories as expired.
- **Choice:** `date -s "YYYY-MM-DD HH:MM:SS"`, only in this form, in local time or with `-u` in UTC. A time that does
  not exist, such as 30 February, is refused. `date` sets the system's clock (`clock_settime`), then the hardware
  clock (`/dev/rtc0`, always in UTC), and prints the new time. Only `root` may do it, and the kernel checks that.
- **Without a hardware clock** there is a message and status 0. If there is one that cannot be set, the status is 1.
  The system has the new time in both cases.
- **`clock_settime`** is not in the library yet, so `slopbox/system.c` calls its general entry to the kernel,
  `slop_syscall6`, which no public header names. When the library has the function, use that.

## slopbox-006 — Files that are larger than the memory

**Date:** 2026-12-30, proposed for review (Slopinux/slopbox#9).

- **Problem:** `tail`, `grep`, `sort`, `uniq`, `cut` and `xxd -r` read the whole input into memory. With a large file
  the kernel ended them, and in a pipe one saw only that nothing came out.
- **Choice:** `tail` reads a file from its end, and from a pipe it keeps only what can belong to the last lines. It
  begins at the present position of standard input, as before. `grep`, `uniq`, `cut` and `xxd -r` keep one line, `uniq`
  two. `sort` needs everything, but no longer keeps a second copy of each line.
- **When the memory is too small** for a line, or for the input of `sort`, there is a message and an error status. For
  that, a command that needs more than 16 MiB limits itself (`RLIMIT_DATA`) to three quarters of the memory that
  `/proc/meminfo` calls available. The kernel would otherwise promise more than it has and then end some process.
- **Changed:** after an error in the middle of the input, `grep`, `uniq` and `cut` have already printed what came before.

## slopbox-007 — `rm -r` and `find` in trees of any depth

**Date:** 2026-12-30, proposed for review (Slopinux/slopbox#10). It changes the `rm -r` part of D-224.

- **Problem:** both kept one descriptor open for each level, so about 1,000 levels were too many. `rm -r` stopped at
  the first error and named only the last part of the path.
- **Choice:** both use `slopbox/walk.c`. It reads the names in a directory, and keeps the last 32 levels open. A level
  above those is opened again through `..` of its child. Nothing is recursive, so the depth is limited only by the memory.
- **It cannot be led out of the tree.** Names are looked up only in the open directory, never through a symbolic link,
  and an opened directory must be the one that was looked at (device and inode), as before. This holds for `..` too: if
  somebody moved the child elsewhere meanwhile, the inode is another one, and the command stops there with an error.
- **`rm -r` goes on after an error**, prints whole paths and ends with status 1. A directory in which something stayed
  is not tried, so there is one message for each real problem.
