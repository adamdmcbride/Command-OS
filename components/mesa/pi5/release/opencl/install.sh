#!/bin/bash
# sudo ./install.sh add       puts this OpenCL driver beside the one a Raspberry Pi 5 has: a copy in /opt/command-opencl and one new file, /etc/OpenCL/vendors/command-opencl.icd.
# sudo ./install.sh remove    takes both away again, also after an installation that was cut off. /opt/command-opencl/install.sh remove does the same.
#   No file of the system is changed or replaced and nothing is restarted.      ROOT=/folder   works in a folder instead, for a rehearsal
set -u; umask 022; export LC_ALL=C; d=$(cd "$(dirname "$0")" && pwd) || exit 1; ROOT=${ROOT:-} name=/opt/command-opencl; base=$ROOT$name v=$ROOT/etc/OpenCL/vendors; icd=$v/command-opencl.icd
stop() { echo "STOP: $*. Nothing was changed."; exit 1; }
# only what the list names goes, so a file of somebody else stays. The list goes last: as long as it is there, this can finish the work
clean() { rm -f "$icd.new" "${base:?}/files.new"; [ ! -f "$base/files" ] || { while read -r _ f; do case $f in lib/*|licenses/*|install.sh) rm -f "${base:?}/$f";; esac; done < "$base/files"; rm -f "${base:?}/files"; }
  [ ! -d "$base" ] || find "$base" -depth -type d -empty -delete; [ ! -e "$base" ] || echo "Something else lies in $base, it was left there."; }
undo() { trap '' INT TERM HUP; rm -f "$icd"; clean; echo "STOP: $1. What had been copied is gone again."; exit 1; }
case ${1:-} in add|remove) ;; *) echo "install.sh add, or install.sh remove"; exit 2;; esac
[ -n "$ROOT" ] || [ "$(id -u)" = 0 ] || stop "run it with sudo"; [ ! -L "$base" ] || stop "$base is a link"; { [ ! -e "$base" ] || [ -d "$base" ]; } || stop "$base is not a folder"
if [ "$1" = remove ]; then [ -e "$base/files" ] || [ -e "$base/files.new" ] || grep -qs "^$name/" "$icd" || stop "nothing is installed"
  if grep -qs "^$name/" "$icd"; then rm -f "$icd" || stop "$icd can't be deleted"; elif [ -e "$icd" ]; then echo "$icd names another driver now, it stays."; fi
  clean; sync; echo "Removed. The other OpenCL drivers were never touched."; exit 0; fi
(cd "$d" && sha256sum --quiet -c SHA256SUMS) || stop "the package is not complete"
if [ -z "$ROOT" ]; then [ "$(uname -m)" = aarch64 ] || stop "this is not a 64 bit ARM system"; tr '\0' '\n' < /proc/device-tree/compatible 2> /dev/null | grep -qx raspberrypi,5-model-b || stop "this is not a Raspberry Pi 5"; fi
[ ! -e "$icd" ] || stop "it is installed already. Take that back first: sudo $d/install.sh remove"
[ -e "$base/files" ] || [ -z "$(find "$base" -type f ! -name files.new 2> /dev/null | head -1)" ] || stop "$base holds files that are not from this package"
command -v ldd > /dev/null || stop "the program ldd is missing"
for so in lib/libGalliumOpenCL.so.1 lib/gallium-opencl/lib/libGalliumOpenCLc.so; do bad=$(ldd -r "$d/$so" 2>&1 | grep -E 'not found|undefined symbol|not a dynamic|cannot') && stop "this system lacks what $so needs: $(echo "$bad" | tr -s '\t\n' ' ')"; done
clean; mkdir -p "$ROOT/opt" "$v" || stop "the folders can't be made"; need=$(( $(du -sm "$d/lib" | cut -f1) + 100 )); have=$(df -Pm "$ROOT/opt" | awk 'NR==2 {print $4}'); [ "$have" -ge "$need" ] || stop "$need MB of free space are needed, $have are there"
trap 'undo interrupted' INT TERM HUP
mkdir "$base" && { grep -E '  (lib/|licenses/)' "$d/SHA256SUMS"; sha256sum < "$d/install.sh" | sed 's/-$/install.sh/'; } > "$base/files.new" && mv "$base/files.new" "$base/files" || undo "$base can't be written"
cp -R "$d/lib" "$d/licenses" "$d/install.sh" "$base/" && (cd "$base" && sha256sum --quiet -c files) || undo "copying failed"
sync; echo "$name/lib/libGalliumOpenCL.so.1" > "$icd.new" && mv "$icd.new" "$icd" || undo "$icd can't be written"; trap - INT TERM HUP; sync
echo "Installed beside the driver that was there. Programs that you start from now on see one OpenCL platform more, \"Gallium OpenCL\"."
echo "Back:   sudo $name/install.sh remove"
