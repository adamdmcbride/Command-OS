#!/bin/bash
# sudo ./install.sh     makes this the Vulkan driver of a Raspberry Pi 5. Back: sudo /opt/command-v3dv/remove.sh
#   It copies the library to /opt/command-v3dv and changes one file: the system's own description of the Broadcom Vulkan driver, broadcom_icd*.json. That file is kept. No file of Mesa is replaced, nothing is restarted.
#   ICD=/path/to/file.json   if the system has more than one        ROOT=/folder   works in a copy of the few files of a system that it reads, for a rehearsal
set -u; umask 022; export LC_ALL=C; d=$(cd "$(dirname "$0")" && pwd) || exit 1; ROOT=${ROOT:-}; stop() { echo "STOP: $*. Nothing was changed."; exit 1; }
sum() { sha256sum "$1" 2> /dev/null | cut -c1-64; }; json() { sed -n 's/.*"library_path"[^"]*"\([^"]*\)".*/\1/p' "$1"; }; base=$ROOT/opt/command-v3dv so=$d/lib/libvulkan_broadcom.so
(cd "$d" && sha256sum --quiet -c SHA256SUMS) || stop "the package is not complete"
if [ -z "$ROOT" ]; then [ "$(id -u)" = 0 ] || stop "run it with sudo"; [ "$(uname -m)" = aarch64 ] || stop "this is not a 64 bit ARM system"; tr '\0' '\n' < /proc/device-tree/compatible 2> /dev/null | grep -qx raspberrypi,5-model-b || stop "this is not a Raspberry Pi 5. Other computers with its chip, such as the Pi 500 and the Compute Module 5, are not tested"; fi
[ ! -e "$ROOT/opt/command-os/graphics" ] || stop "this is Command OS, which chooses its Vulkan driver in another way, so this would have no effect. try.sh works"
command -v ldd > /dev/null || stop "the program ldd is missing"
bad=$(ldd -r "$so" 2>&1 | grep -E 'not found|undefined symbol|not a dynamic|cannot') && stop "this system lacks what the library needs: $(echo "$bad" | tr -s '\t\n' ' ')"
[ ! -e "$base" ] && [ ! -L "$base" ] || stop "it is installed already, or an installation was stopped halfway. Take that back first: sudo $d/remove.sh"
if [ -n "${ICD:-}" ]; then f=$ROOT$ICD; else n=0 f=; for x in "$ROOT"/usr/share/vulkan/icd.d/broadcom_icd*.json "$ROOT"/usr/local/share/vulkan/icd.d/broadcom_icd*.json "$ROOT"/etc/vulkan/icd.d/broadcom_icd*.json; do [ -e "$x" ] && { f=$x n=$((n + 1)); }; done; [ $n = 1 ] || stop "$n files broadcom_icd*.json found, one is needed: name it with ICD=/path"; fi
[ -f "$f" ] && [ ! -L "$f" ] || stop "$f is not a plain file"; old=$(json "$f"); case $old in *libvulkan_broadcom.so) ;; *) stop "$f does not describe Mesa's Broadcom driver" ;; esac
case $old in /opt/command-v3dv/*) stop "$f names a driver of this kind already" ;; /*) [ -e "$ROOT$old" ] || stop "the driver that $f names does not exist" ;; esac
h=$(sum "$so") t=$f.command-v3dv; [[ $h =~ ^[0-9a-f]{64}$ ]] || stop "no checksum"; [ -w "$(dirname "$f")" ] || stop "$(dirname "$f") can't be written"; [ ! -e "$t" ] && [ ! -L "$t" ] || stop "$t exists already"
text=$(printf '{\n    "ICD": {\n        "api_version": "%s",\n        "library_path": "%s"\n    },\n    "file_format_version": "1.0.0"\n}' "$(cat "$d/api_version")" "/opt/command-v3dv/$h/lib/libvulkan_broadcom.so")
was=$(sum "$f") new=$(echo "$text" | sha256sum | cut -c1-64)
# takes back only what this script has just made, file by file. The record goes last: as long as it is there, remove.sh can finish the work
undo() { trap '' INT TERM HUP; if [ "$(sum "$f")" = "$new" ]; then cp -p "$base/old/icd.json" "$t" && mv "$t" "$f" || { echo "STOP: $1, and $f can't be put back. Run: sudo $d/remove.sh"; exit 1; }; fi
  rm -f "${t:?}" "${base:?}/old/icd.json" "${base:?}/${h:?}/lib/libvulkan_broadcom.so" "${base:?}/remove.sh"; rmdir "${base:?}/${h:?}/lib" "${base:?}/${h:?}" "${base:?}/old" 2> /dev/null; rm -f "${base:?}/state.new" "${base:?}/state"; rmdir "${base:?}" 2> /dev/null; stop "$1"; }
trap 'undo "interrupted"' INT TERM HUP
# the record comes first, so that remove.sh can also take back an installation that was cut off, by a power cut for example
mkdir "$base" && printf 'file %s\nnew %s\nold %s\nlibrary %s\n' "${f#"$ROOT"}" "$new" "$was" "$h" > "$base/state.new" && mv "$base/state.new" "$base/state" || undo "$base can't be made. Is the disk full?"
mkdir -p "$base/$h/lib" "$base/old" && cp "$so" "$base/$h/lib/" && [ "$(sum "$base/$h/lib/libvulkan_broadcom.so")" = "$h" ] && cp "$d/remove.sh" "$base/" && cmp -s "$d/remove.sh" "$base/remove.sh" && chmod 755 "$base/remove.sh" "$base/$h/lib/libvulkan_broadcom.so" || undo "copying failed. Is the disk full?"
cp -p "$f" "$base/old/icd.json" && [ "$(sum "$base/old/icd.json")" = "$was" ] && cp -p "$f" "$t" && echo "$text" > "$t" && [ "$(sum "$t")" = "$new" ] || undo "copying failed. Is the disk full?"
sync; mv "$t" "$f" && [ "$(sum "$f")" = "$new" ] || undo "$f can't be replaced"; trap - INT TERM HUP; sync
echo "Installed. Programs that you start from now on use it; those that run keep the old driver. Nothing was restarted."
echo "Back, also from a text console or ssh:   sudo /opt/command-v3dv/remove.sh"
