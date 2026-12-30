# Boot test of slopbox on FAT, the filesystem of USB sticks and of the EFI partition: it has no
# files without a name, no links and no owners.
set -eu

fail() {
    echo "fat.sl: $*"
    exit 1
}

while read -r module; do insmod "/modules/$module"; done </modules/load-order
cat /fat.img >/dev/ram0
mkdir /tmp/f
mount -t vfat /dev/ram0 /tmp/f
cd /tmp
printf 'on a stick\n' >notes.txt
seq 1 1000000 >big

cp notes.txt f || fail "cp cannot make a file"
[ "$(cat f/notes.txt)" = "on a stick" ] || fail "cp wrote something else"
cp -p notes.txt f/kept || fail "cp -p cannot make a file"
printf 'new\n' >notes.txt
cp notes.txt f || fail "cp cannot write over a file"
[ "$(cat f/notes.txt)" = new ] || fail "cp did not write over a file"
cp f/kept back
[ "$(cat back)" = "on a stick" ] || fail "cp from FAT wrote something else"

status=0
said=$(cp big f 2>&1) || status=$?
[ "$status" -eq 1 ] || fail "cp to a full filesystem: status $status"
case "$said" in *"No space left"*) ;; *) fail "cp to a full filesystem says: $said" ;; esac
[ ! -e f/big ] || fail "cp left half a file"

status=0
ln -f notes.txt f/kept 2>/dev/null || status=$?
[ "$status" -eq 1 ] || fail "ln made a link on FAT"
[ "$(cat f/kept)" = "on a stick" ] || fail "ln -f lost the file"
mv notes.txt f/moved
[ "$(cat f/moved)" = new ] || fail "mv wrote something else"
# For FAT these are one name, which must not be removed as if there were another.
mv f/moved f/Moved || fail "mv of a file to its name in other letters fails"
[ "$(cat f/moved)" = new ] || fail "mv lost a file when only the letters were others"

umount /tmp/f
mount -t vfat /dev/ram0 /tmp/f
[ "$(ls -a f)" = "$(printf '.\n..\nkept\nmoved\nnotes.txt')" ] || fail "the files are: $(ls -a f)"
umount /tmp/f
