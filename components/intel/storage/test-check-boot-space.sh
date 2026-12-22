#!/bin/bash
# Offline checks for check-boot-space on fake EFI folders with sparse files. Prints one line: PASS or FAIL.
set -u
here=$(cd "$(dirname "$0")" && pwd)
t=$(mktemp -d); trap 'chmod -R u+w "$t"; rm -rf "$t"' EXIT
c=$here/check-boot-space fail=() n=0
check() { n=$((n + 1)); [[ $2 == "$3" ]] || fail+=("$1: got '$2' want '$3'"); }
has() { n=$((n + 1)); grep -qF -- "$2" "$t/out" || fail+=("$1: no '$2' in: $(tr '\n' '|' < "$t/out")"); }
sparse() { mkdir -p "$(dirname "$1")"; dd if=/dev/zero of="$1" bs=1 count=0 seek="$2" 2>/dev/null; }
listing() { (cd "$1" && find . -exec ls -ld {} + | awk '{print $1, $5, $NF}' | sort; find . -type f -print0 | sort -z | xargs -0 cat | cksum); }

# The Mac as Codex measured it (Dec 18): 743424 bytes free on the EFI partition.
esp=$t/esp tools=$t/esp/EFI/OC/Tools
sparse "$tools/OpenShell.efi" 1167360; sparse "$tools/BootKicker.efi" 40960; sparse "$tools/PanelRead.efi" 5120
sparse "$tools/XeCheck.efi" 4608; sparse "$tools/Command.efi" 18079744; sparse "$tools/HSW13.efi" 17668608
echo '<plist/>' > "$esp/EFI/OC/config.plist"
chmod -R a-w "$esp"; before=$(listing "$esp")
mac() { COMMAND_ESP_FREE_BYTES=743424 COMMAND_ESP_CLUSTER_BYTES=512 "$c" "$@" > "$t/out" 2>&1; }
mac "$esp"; check "measured Mac: previous copy does not fit" $? 1
has "names the Tools folder" "tools: $tools"
has "reports the free bytes" "free: 743424 bytes (cluster 512, reserve 65536)"
has "keep previous short by" "keep previous (Command-previous.efi + new Command.efi): needs 18145280 bytes, free 743424: does not fit, 17401856 bytes short"
has "safe replace does not fit either" "replace, written beside then renamed: needs 18145280 bytes, free 743424: does not fit, 17401856 bytes short"
has "same-size overwrite fits" "replace, overwritten in place: needs 0 bytes, free 743424: fits"
has "lists the other files largest first" "HSW13.efi 17668608, OpenShell.efi 1167360, BootKicker.efi 40960, PanelRead.efi 5120, XeCheck.efi 4608"
mac "$tools"; check "the Tools folder itself works" $? 1
has "Tools folder gives the same answer" "17401856 bytes short"

# Rotation into HSW13.efi (if the owner agrees it may be overwritten): only the growth is needed.
mac "$esp" "$tools/Command.efi" HSW13.efi; check "rotation into HSW13.efi fits" $? 0
has "rotation figure" "rotate in place (Command.efi into HSW13.efi, then the new file into Command.efi): needs 476672 bytes, free 743424: fits"
mac "$esp" "$tools/Command.efi" BootKicker.efi; check "rotation into a small slot does not fit" $? 1
has "small slot short" "needs 18104320 bytes, free 743424: does not fit, 17360896 bytes short"
mac "$esp" "$tools/Command.efi" Command.efi; check "slot cannot be Command.efi" $? 2
mac "$esp" "$tools/Command.efi" Nope.efi; check "slot must exist" $? 2
mac "$esp" "$tools/Command.efi" ../config.plist; check "slot must be in Tools" $? 2

# A bigger new boot file: in-place growth counts whole clusters.
sparse "$t/new/Command.efi" 18080000
mac "$esp" "$t/new/Command.efi"; check "bigger file still short" $? 1
has "in-place growth rounded to clusters" "replace, overwritten in place: needs 512 bytes, free 743424: fits"
has "keep previous with the bigger file" "needs 18145792 bytes, free 743424: does not fit, 17402368 bytes short"

# Enough room: 40 MB free.
COMMAND_ESP_FREE_BYTES=40000000 COMMAND_ESP_CLUSTER_BYTES=4096 "$c" "$esp" > "$t/out" 2>&1; check "fits with room" $? 0
has "fits line" "keep previous (Command-previous.efi + new Command.efi): needs 18145280 bytes, free 40000000: fits"
# Exactly enough is enough; one byte less is one byte short.
COMMAND_ESP_FREE_BYTES=18145280 COMMAND_ESP_CLUSTER_BYTES=512 "$c" "$esp" > "$t/out" 2>&1; check "exact fit" $? 0
COMMAND_ESP_FREE_BYTES=18145279 COMMAND_ESP_CLUSTER_BYTES=512 "$c" "$esp" > "$t/out" 2>&1; check "one byte less" $? 1
has "one byte short" "does not fit, 1 bytes short"
# The reserve can be set.
COMMAND_ESP_FREE_BYTES=18079744 COMMAND_ESP_CLUSTER_BYTES=512 COMMAND_ESP_RESERVE_BYTES=0 "$c" "$esp" > "$t/out" 2>&1; check "no reserve" $? 0
# Real df and stat on the fake folder (no overrides): a number comes out and the exit is 0 or 1.
"$c" "$esp" > "$t/out" 2>&1; r=$?; check "real df runs" "$(( r == 0 || r == 1 ))" 1
n=$((n + 1)); grep -Eq '^free: [0-9]+ bytes' "$t/out" || fail+=("real df: $(head -2 "$t/out" | tr '\n' '|')")

# Bad input exits 2.
"$c" 2>/dev/null; check "needs arguments" $? 2
"$c" "$t/none" 2>/dev/null; check "missing folder" $? 2
mkdir "$t/empty"; "$c" "$t/empty" 2>/dev/null; check "folder without Command.efi" $? 2
"$c" "$esp" "$t/nofile" 2>/dev/null; check "missing new file" $? 2
COMMAND_ESP_FREE_BYTES=lots "$c" "$esp" 2>/dev/null; check "bad free figure" $? 2
COMMAND_ESP_CLUSTER_BYTES=0 COMMAND_ESP_FREE_BYTES=1 "$c" "$esp" 2>/dev/null; check "zero cluster" $? 2

# It never wrote anything.
check "nothing written" "$(listing "$esp")" "$before"

if ((${#fail[@]})); then printf 'FAIL check-boot-space: %d of %d checks: %s\n' "${#fail[@]}" "$n" "${fail[*]}"; exit 1; fi
echo "PASS check-boot-space: $n checks"
