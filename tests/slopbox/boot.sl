# Boot test of slopbox: the SDK's test image runs it as root in a booted Slopinux (D-240). It
# has what the host suite cannot do: mounts, the kernel's log, a refused module, and commands
# that slopsh starts through the links in /bin.
set -eu

fail() {
    echo "boot.sl: $*"
    exit 1
}

contains() {
    case "$2" in
        *"$3"*) ;;
        *) fail "$1 does not say '$3': $2" ;;
    esac
}

lacks() {
    case "$2" in
        *"$3"*) fail "$1 says '$3': $2" ;;
    esac
}

[ "$(readlink /bin/ls)" = slopbox ] || fail "/bin/ls is not a link to slopbox"
contains uname "$(uname -a)" Linux
contains id "$(id)" "uid=0(root)"
[ "$(whoami)" = root ] || fail "whoami does not say root"
contains ls "$(ls /etc/slop/services/available)" test.conf
contains find "$(find /etc/slop -name '*.conf' -type f)" /etc/slop/services/available/test.conf
contains cat "$(cat /etc/slop/services/available/test.conf)" "exec"

mkdir -p /tmp/work/a
cd /tmp/work
printf '10\n2\n1\n' >numbers
[ "$(sort -n numbers | head -n 1)" = 1 ] || fail "sort -n does not begin with 1"
cp numbers a/copy
mv a/copy a/moved
[ "$(grep -c 1 a/moved)" = 2 ] || fail "grep -c does not count 2 lines"
chown 1000:1000 a/moved
contains stat "$(stat a/moved)" 1000
rm -r a
[ ! -e a ] || fail "rm -r left a directory"

# The SDK's image has no link for this yet.
slopbox sync || fail "sync gives a status that is not 0"
slopbox sync numbers /tmp/work || fail "sync of a file gives a status that is not 0"

umask 022
printf 'secret\n' >private
chmod 600 private
cp private private-copy
contains "stat of the copy of a private file" "$(stat private-copy)" "(0600)"
cp /bin/slopbox slopbox
contains "stat of the copy of a program" "$(stat slopbox)" "(0755)"
[ "$(./slopbox echo started)" = started ] || fail "a copied program does not start"

# mv to another filesystem (slopbox-002), as root and then as an ordinary user.
refuses() { # NAME TEXT SOURCE DEST: mv fails with TEXT
    status=0
    said=$(mv "$3" "$4" 2>&1) || status=$?
    [ "$status" -eq 1 ] || fail "$1: status $status, not 1: $said"
    contains "$1" "$said" "$2"
}
mkdir away
mount -t tmpfs -o size=64k,mode=1777 tmpfs /tmp/work/away
printf 'moved\n' >program
chown 1000:1001 program
chmod 6751 program
mv program away
[ ! -e program ] || fail "mv left the source"
[ "$(cat away/program)" = moved ] || fail "mv changed the content"
contains "stat of a moved file" "$(stat away/program)" "(6751)"
contains "stat of a moved file" "$(stat away/program)" 1000
contains "stat of a moved file" "$(stat away/program)" 1001

# The files of the image all have one old date. There and back is twice to another filesystem.
long=$(ls -l /etc/group)
mv /etc/group away
[ ! -e /etc/group ] || fail "mv left /etc/group"
mv away/group /etc/group
[ "$(ls -l /etc/group)" = "$long" ] || fail "mv changed '$long' to '$(ls -l /etc/group)'"

printf 'new\n' >file
printf 'old\n' >away/file
ln away/file away/other
mv file away/file
[ "$(cat away/file)" = new ] || fail "mv did not replace a file"
[ "$(cat away/other)" = old ] || fail "mv wrote into the file that it replaced"

ln -s nowhere/at/all link
mv link away/renamed
[ "$(readlink away/renamed)" = nowhere/at/all ] || fail "mv changed a symbolic link"
[ ! -L link ] || fail "mv left the symbolic link"
printf 'kept\n' >kept
printf 'over a link\n' >file
ln -s /tmp/work/kept away/to-kept
mv file away/to-kept
[ "$(cat kept)" = kept ] || fail "mv followed the symbolic link at the destination"
[ "$(cat away/to-kept)" = "over a link" ] || fail "mv did not replace a symbolic link"

mkdir directory away/file-too
printf 'x\n' >file-too
refuses "mv of a directory" "only files and symbolic links" directory away/new
[ -d directory ] || fail "mv removed a directory"
refuses "mv to a name with a slash" "No such file" file-too away/new/
refuses "mv to a file with a slash" "Not a directory" file-too away/file/
refuses "mv of nothing" "No such file" absent away/new
mkdir away/holder
mkdir away/holder/file-too
refuses "mv over a directory" "is a directory" file-too away/holder
[ "$(cat file-too)" = x ] || fail "a refused mv changed the source"

seq 1 40000 >big
size=$(wc -c <big)
refuses "mv to a full filesystem" "No space left" big away/big
[ "$(wc -c <big)" = "$size" ] || fail "a failed mv changed the source"
printf 'before\n' >away/victim
refuses "mv over a file on a full filesystem" "No space left" big away/victim
[ "$(cat away/victim)" = before ] || fail "a failed mv changed the destination"
[ -z "$(find away -name '.mv-*')" ] || fail "a failed mv left its unfinished copy"

# The destination can be the name that mv would take first for its unfinished copy. Then it must take
# another one, or everybody sees the half file under the final name.
cat >own-name.sl <<'OWN'
# own-name.sl SOURCE N: exec keeps the PID that is in the names. The next N of them are taken already.
taken=0
while [ "$taken" -lt "$2" ]; do
    taken=$((taken + 1))
    : >away/.mv-$$-$taken
done
echo "away/.mv-$$-0" >own-name
exec /bin/mv "$1" "away/.mv-$$-0"
OWN
no_copies() {
    find away -name '.mv-*' | while read -r copy; do rm "$copy"; done
}
own_name() { # NAME TEXT SOURCE N: the move fails with TEXT, and nothing has the final name
    status=0
    said=$(slopsh own-name.sl "$3" "$4" 2>&1) || status=$?
    [ "$status" -eq 1 ] || fail "$1: status $status, not 1: $said"
    contains "$1" "$said" "$2"
    name=$(cat own-name)
    [ ! -e "$name" ] && [ ! -L "$name" ] || fail "$1: there is $name"
    [ "$(find away -name '.mv-*' | wc -l)" -eq "$4" ] || fail "$1: other files: $(find away -name '.mv-*')"
    no_copies
}
own_name "mv to its own first name, disk full" "No space left" big 0
[ "$(wc -c <big)" = "$size" ] || fail "a failed mv changed the source"
printf 'whole\n' >file
ln -s nowhere link
own_name "mv to the only free name" "File exists" file 99
own_name "mv of a symbolic link to the only free name" "File exists" link 99
[ "$(cat file) $(readlink link)" = "whole nowhere" ] || fail "a refused mv changed the source"
slopsh own-name.sl file 98
[ "$(cat "$(cat own-name)")" = whole ] || fail "mv to its own first name lost the file"
[ ! -e file ] || fail "mv to its own first name left the source"
[ "$(find away -name '.mv-*' | wc -l)" -eq 99 ] || fail "mv to its own first name left another file"
no_copies
slopsh own-name.sl link 0
[ "$(readlink "$(cat own-name)")" = nowhere ] || fail "mv to its own first name lost the link"
rm "$(cat own-name)"

# Both names are one file when a filesystem is mounted twice.
mkdir again
mount -t none -o bind /tmp/work/away /tmp/work/again
refuses "mv of a file onto itself" "are the same file" away/file again/file
[ "$(cat away/file)" = new ] || fail "mv of a file onto itself lost it"
mv away/file again/moved
[ "$(cat away/moved)" = new ] || fail "mv between two mounts lost the file"
[ ! -e away/file ] || fail "mv between two mounts left the source"
umount /tmp/work/again

# An ordinary user cannot give a file away, so a program of root loses its set-ID bits.
echo 'plain:x:1000:1000::/tmp:/bin/slopsh' >>/etc/passwd
echo 'plain:x:1000:' >>/etc/group
mkdir plain
mkdir away/drop
chmod 1733 away/drop
for name in rootly owned dropped; do
    printf '%s\n' "$name" >plain/$name
    chmod 6755 plain/$name
done
chown 1000:1000 plain plain/owned plain/dropped
chmod 6755 plain/owned
cat >plain.sl <<'PLAIN'
cd /tmp/work
mv plain/rootly away/rootly >said 2>&1
echo "rootly $?" >>said
mv plain/owned away/owned >>said 2>&1
echo "owned $?" >>said
mv plain/dropped away/drop/dropped >>said 2>&1
echo "dropped $?" >>said
mv /etc/passwd away/passwd >>said 2>&1
echo "passwd $?" >>said
date -s "2030-01-01 00:00:00" >>said 2>&1
echo "date $?" >>said
touch /tmp/work/writable >>said 2>&1
echo "touch $?" >>said
echo end >>said
PLAIN
cp -p /etc/slop/services/available/test.conf writable
chmod 666 writable
old=$(ls -l writable)
: >said
chown 1000:1000 said
cat >/etc/slop/services/available/plain.conf <<'CONF'
description = mv as an ordinary user
exec = /bin/slopsh
arg = /tmp/work/plain.sl
type = oneshot
restart = no
user = plain
CONF
slopctl reload
slopctl start plain
tries=0
until [ "$(tail -n 1 said)" = end ]; do
    tries=$((tries + 1))
    [ "$tries" -le 30 ] || fail "the ordinary user's mv did not end: $(cat said)"
    sleep 1
done
said=$(cat said)
contains "mv of root's file" "$said" "away/rootly: the owner or group cannot be kept"
contains "mv of root's file" "$said" "rootly 0"
contains "stat of root's file" "$(stat away/rootly)" "(0755)"
contains "stat of root's file" "$(stat away/rootly)" "Uid: 1000"
contains "mv of a user's file" "$said" "owned 0"
contains "stat of a user's file" "$(stat away/owned)" "(6755)"
contains "mv into a directory without read permission" "$said" "dropped 0"
[ "$(cat away/drop/dropped)" = dropped ] || fail "mv lost a file"
contains "mv of a file that stays" "$said" "/etc/passwd: Permission denied"
contains "mv of a file that stays" "$said" "passwd 1"
contains "date -s as an ordinary user" "$said" "cannot set the clock: Operation not permitted"
contains "date -s as an ordinary user" "$said" "date 1"
contains "touch of a file of root that everybody may write" "$said" "touch 0"
[ "$(ls -l writable)" != "$old" ] || fail "touch did not change the time"
contains "the accounts after the refused mv" "$(cat /etc/passwd)" "root:"
umount /tmp/work/away

# Something is mounted in the middle of a tree: only that stays (issue #10).
mkdir -p tree/a tree/b/mounted tree/c/d
touch tree/a/1 tree/b/2 tree/c/d/3 tree/4
mount -t tmpfs tmpfs /tmp/work/tree/b/mounted
status=0
said=$(rm -rf tree 2>&1) || status=$?
[ "$status $said" = "1 rm: tree/b/mounted: Device or resource busy" ] || fail "rm -r: $status $said"
[ "$(find tree)" = "$(printf 'tree\ntree/b\ntree/b/mounted')" ] || fail "rm -r left $(find tree)"
umount /tmp/work/tree/b/mounted
rm -r tree
[ ! -e tree ] || fail "rm -r left the tree"

contains ps "$(ps)" sloplogd
kill -0 $$ || fail "kill -0 does not find this shell"
sleep 1000 &
kill -TERM $!
wait $! && fail "a killed sleep ended with status 0"

# Without a limit of their own the kernel would end these, or something else, for the memory.
for command in grep sort tail; do
    status=0
    case "$command" in
        grep) said=$(grep x /dev/zero 2>&1) || status=$? ;;
        *) said=$(slopbox "$command" /dev/zero 2>&1) || status=$? ;;
    esac
    [ "$status" -ne 0 ] || fail "$command of an endless line has status 0"
    contains "$command of an endless line" "$said" "too large for the memory"
done
# Many empty lines: a small input, but sort needs 32 bytes for each of them, here 128 MiB. Less than that is
# free, but it is not more than the whole memory: the kernel promises it and ends sort later.
echo >lines
i=0
while [ "$i" -lt 22 ]; do
    cat lines lines >twice
    mv twice lines
    i=$((i + 1))
    [ "$i" -ne 18 ] || cp lines fewer
done
available() {
    grep MemAvailable: /proc/meminfo | { read -r name kib unit; echo "$kib"; }
}
while [ "$(available)" -gt 120000 ]; do cat lines >>filler; done
status=0
said=$(slopbox sort lines 2>&1 >/dev/null) || status=$?
[ "$status" -eq 1 ] || fail "sort of many empty lines has status $status"
contains "sort of many empty lines" "$said" "the input is too large for the memory"
[ "$(slopbox sort fewer | wc -l)" -eq 262144 ] || fail "sort of 262144 empty lines"
rm -f lines fewer filler

mkdir mnt
for options in exec,relatime,mode=755 strictatime,mode=755; do
    mount -t tmpfs -o "$options" tmpfs /tmp/work/mnt
    mounted=$(grep " /tmp/work/mnt " /proc/mounts)
    contains mounts "$mounted" "tmpfs /tmp/work/mnt tmpfs"
    contains mounts "$mounted" mode=755
    # The kernel's own choice is relatime.
    case "$options" in
        strictatime*) lacks mounts "$mounted" relatime ;;
        *) contains mounts "$mounted" relatime ;;
    esac
    contains df "$(df /tmp/work/mnt)" /tmp/work/mnt
    touch mnt/inside
    umount /tmp/work/mnt
    [ ! -e mnt/inside ] || fail "umount left the mount"
done
rmdir mnt

# clear, after what a binary file can do to the console: line-drawing letters in both sets, insert
# mode, a scroll region at the bottom, a new origin, no wrapping and an unfinished string.
exec 5>/dev/tty1
printf 'rubbish\n\033)0\033(0\016\033%%@\033[4h\033[20;24r\033[?6h\033[?7lrubbish\033]0;abc' >&5
slopbox clear >&5
printf 'lqk' >&5
[ "$(head -n 1 /dev/vcs1 | cut -b 1-10)" = "lqk       " ] ||
    fail "the console after clear: $(head -n 1 /dev/vcs1 | xxd | head -n 4)"
[ "$(grep -c rubbish /dev/vcs1)" = 0 ] || fail "clear left something on the screen"
exec 5>&-

# mount says what is wrong (issue #15).
mount_fails() { # TEXT ARGUMENT...
    expected=$1
    shift
    status=0
    said=$(mount "$@" 2>&1) || status=$?
    [ "$status" -eq 1 ] || fail "mount $*: status $status, not 1"
    [ "$said" = "mount: $expected" ] || fail "mount $* says: $said"
}
mount_fails "/dev/nope: No such file or directory" -t ext4 /dev/nope /tmp
mount_fails "/dev/nope: No such file or directory" /dev/nope /tmp
mount_fails "/nowhere: No such file or directory" -t ext4 /dev/nope /nowhere
mount_fails "/dev/null: name the type of the filesystem with -t, such as ext4 or vfat" /dev/null /tmp
mount_fails "/tmp/work: Invalid argument" -o remount none /tmp/work

log=$(dmesg)
contains dmesg "$log" "Linux version"
case "$log" in *"<6>"*) fail "dmesg prints priorities" ;; esac

status=0
insmod numbers || status=$?
[ "$status" -eq 1 ] || fail "insmod of a file that is no module gives status $status, not 1"

# Last, because it changes the time of the whole system: date sets both clocks.
hardware() { cat /sys/class/rtc/rtc0/date /sys/class/rtc/rtc0/time; }
said=$(date -u -s "2031-05-06 07:08:09") || fail "date -s gives a status that is not 0"
contains "date -s" "$said" "2031-05-06 07:08:"
contains "date after date -s" "$(date -u)" "2031-05-06 07:08:"
contains "the hardware clock" "$(hardware)" "2031-05-06"
contains "the hardware clock" "$(hardware)" "07:08:"
export TZ=CET-1CEST,M3.5.0,M10.5.0/3
date -s "2032-07-01 01:30:00" >said
contains "the local time" "$(cat said)" "2032-07-01 01:30:0"
unset TZ
contains "the hardware clock" "$(hardware)" "2032-06-30"
contains "the hardware clock" "$(hardware)" "23:30:"
mv /dev/rtc0 /dev/not-rtc0
said=$(date -u -s "2033-01-02 03:04:05" 2>&1) || fail "date -s needs a hardware clock"
contains "date -s without a hardware clock" "$said" "there is no hardware clock"
contains "date -s without a hardware clock" "$said" "2033-01-02 03:04:"
printf 'x' >/dev/rtc0
status=0
said=$(date -u -s "2034-01-02 03:04:05" 2>&1) || status=$?
[ "$status" -eq 1 ] || fail "date -s with a broken hardware clock gives status $status"
contains "date -s with a broken hardware clock" "$said" "the hardware clock cannot be set"
mv /dev/not-rtc0 /dev/rtc0
