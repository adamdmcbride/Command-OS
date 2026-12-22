#!/bin/bash
# Offline checks for check-home on fake Command OS roots. Prints one line: PASS or FAIL.
set -u
here=$(cd "$(dirname "$0")" && pwd)
t=$(mktemp -d); trap 'chmod -R u+w "$t"; rm -rf "$t"' EXIT
c=$here/check-home fail=() n=0 G=1073741824
check() { n=$((n + 1)); [[ $2 == "$3" ]] || fail+=("$1: got '$2' want '$3'"); }
has() { n=$((n + 1)); grep -qF -- "$2" "$t/out" || fail+=("$1: no '$2' in: $(tr '\n' '|' < "$t/out")"); }
listing() { (cd "$1" && find . -exec ls -ld {} + | awk '{print $1, $5, $NF}' | sort); }

r=$t/root
mkdir -p "$r/usr/lib" "$r/home/deck/.local/share/Steam" "$r/etc/systemd/system"
echo 'ID=steamos' > "$r/usr/lib/os-release"; echo save > "$r/home/deck/.local/share/Steam/save"
ln -s /dev/null "$r/etc/systemd/system/home.mount"
before=$(listing "$r"); chmod -R a-w "$r"

# The Mac's 25 GB free with a 10 GiB home: a 13 GiB image plus 8 GiB kept free fits.
COMMAND_ROOT_FREE_BYTES=25000000000 COMMAND_HOME_USED_BYTES=$((10 * G)) "$c" "$r" > "$t/out" 2>&1; check "10 GiB home fits" $? 0
has "sees the masked unit" "home.mount: SteamOS's unit is masked"
has "image size chosen" "image $((13 * G)) bytes; keep $((8 * G)) bytes free"
has "fits line" "Home.img on the root: needs $((21 * G)) bytes, free 25000000000: fits; afterwards $((25000000000 - 3 * G)) bytes free"
has "partition plan named" "home partition from nvme0n1p5: same space ($((21 * G)) bytes)"
# A 20 GiB home does not fit: 25 GiB image + 8 GiB.
COMMAND_ROOT_FREE_BYTES=25000000000 COMMAND_HOME_USED_BYTES=$((20 * G)) "$c" "$r" > "$t/out" 2>&1; check "20 GiB home too big" $? 1
has "bytes short" "does not fit, $((33 * G - 25000000000)) bytes short"
# Small home: at least 4 GiB; the keep figure and image size can be set.
COMMAND_ROOT_FREE_BYTES=$((5 * G)) COMMAND_HOME_USED_BYTES=1000 COMMAND_ROOT_KEEP_GIB=1 "$c" "$r" > "$t/out" 2>&1; check "4 GiB minimum fits in 5" $? 0
has "minimum image" "image $((4 * G)) bytes"
COMMAND_ROOT_FREE_BYTES=$((5 * G)) COMMAND_HOME_USED_BYTES=$((2 * G)) COMMAND_HOME_IMAGE_BYTES=$G "$c" "$r" 2>/dev/null >/dev/null; check "image smaller than home refused" $? 2
# Real df and du on the fake root.
"$c" "$r" > "$t/out" 2>&1; x=$?; check "real df/du runs" "$(( x == 0 || x == 1 ))" 1
has "real figures printed" "root: $r, free "

# Already split, unknown unit, not Command OS, bad numbers.
chmod -R u+w "$r"; rm "$r/etc/systemd/system/home.mount"
COMMAND_ROOT_FREE_BYTES=$((30 * G)) COMMAND_HOME_USED_BYTES=$G "$c" "$r" > "$t/out" 2>&1
has "unmasked unit warned" "check \`systemctl cat home.mount\` first"
printf '[Mount]\nWhat=/var/lib/command-os/Home.img\n' > "$r/etc/systemd/system/home.mount"
"$c" "$r" > "$t/out" 2>&1; check "already split" $? 3
rm "$r/etc/systemd/system/home.mount"; before=$(listing "$r")
COMMAND_ROOT_FREE_BYTES=x "$c" "$r" >/dev/null 2>&1; check "bad free figure" $? 2
"$c" 2>/dev/null; check "needs an argument" $? 2
mkdir -p "$t/other/home"; "$c" "$t/other" 2>/dev/null; check "not Command OS" $? 2
check "nothing written" "$(listing "$r")" "$before"

if ((${#fail[@]})); then printf 'FAIL check-home: %d of %d checks: %s\n' "${#fail[@]}" "$n" "${fail[*]}"; exit 1; fi
echo "PASS check-home: $n checks"
