#!/bin/bash
# sudo ./install.sh     makes this the OpenGL driver of a Raspberry Pi 5 with 64 bit Raspberry Pi OS 13 (trixie). Back: sudo /opt/command-os/mesa-command/remove.sh
#   It copies the driver to /opt/command-os/mesa-command and adds ONE file, /etc/ld.so.conf.d/00-command-gl.conf, which puts that folder first in the search for libraries.
#   No file of the system is replaced or changed, except the list that ldconfig makes (/etc/ld.so.cache). Nothing is restarted.
#   ROOT=/folder   works in a copy of the few files of a system that it reads, for a rehearsal
set -u; umask 022; PATH=$PATH:/usr/local/sbin:/usr/sbin:/sbin; export LC_ALL=C; d=$(cd "$(dirname "$0")" && pwd) || exit 1; ROOT=${ROOT:-}; stop() { echo "STOP: $*. Nothing was changed."; exit 1; }
top=$ROOT/opt/command-os base=$ROOT/opt/command-os/mesa-command conf=$ROOT/etc/ld.so.conf.d/00-command-gl.conf
libs="libEGL_mesa.so.0 libGLX_mesa.so.0 libgbm.so.1 libgallium-27.0.0-devel.so" ours="libEGL_mesa.so.0 libGLX_mesa.so.0 libgbm.so.1" theirs="libEGL.so.1 libGL.so.1 libGLX.so.0 libOpenGL.so.0 libGLdispatch.so.0 libGLESv2.so.2 libGLESv1_CM.so.1"
files="lib/libEGL_mesa.so.0 lib/libGLX_mesa.so.0 lib/libgbm.so.1 lib/libgallium-27.0.0-devel.so lib/gbm/dri_gbm.so share/drirc.d/00-mesa-defaults.conf share/drirc.d/00-v3d-defaults.conf remove.sh"
cache() { if [ -n "$ROOT" ]; then ldconfig -X -f "$ROOT/etc/ld.so.conf" -C "$ROOT/etc/ld.so.cache"; else ldconfig -X; fi; }              # writes the list, and with -X no link in a folder of the system
list() { if [ -n "$ROOT" ]; then ldconfig -p -C "$ROOT/etc/ld.so.cache"; else ldconfig -p; fi | grep AArch64; }                            # shows it
first() { awk -v n="$1" '$1 == n && !f {f = $NF} END {print f}' <<< "$2"; }                                                               # the file that a program gets for a name
hashes() { for x in $ours $theirs; do awk -v n="$x" -v b="$base/" '$1 == n && index($NF, b) != 1 {print $NF}' <<< "$1"; done | sort -u | while read -r f; do sha256sum "$f"; done; }
(cd "$d" && sha256sum --quiet -c SHA256SUMS) || stop "the package is not complete"
for p in ldconfig ldd awk sha256sum; do command -v $p > /dev/null || stop "the program $p is missing"; done
if [ -z "$ROOT" ]; then [ "$(id -u)" = 0 ] || stop "run it with sudo"; [ "$(uname -m)" = aarch64 ] || stop "this is not a 64 bit ARM system"; tr '\0' '\n' < /proc/device-tree/compatible 2> /dev/null | grep -qx raspberrypi,5-model-b || stop "this is not a Raspberry Pi 5, the only machine this package was tested on (a Pi 500 or a Compute Module 5 is another one)"; fi
[ -e "$ROOT/etc/rpi-issue" ] && grep -qx 'VERSION_ID="13"' "$ROOT/etc/os-release" || stop "this is not Raspberry Pi OS 13 (trixie), the only system this package was made for. try.sh may still work"
if [ -e "$base/state" ]; then stop "it is installed already, or an installation was stopped halfway. Take that back first: sudo $d/remove.sh"; fi
[ ! -L "$base" ] && [ -z "$(find "$base" ! -type d 2> /dev/null | head -1)" ] || stop "$base exists already and is not from this package"
[ ! -e "$conf" ] && [ ! -L "$conf" ] || stop "$conf exists already"
grep -Eq '^include[[:space:]].*ld\.so\.conf\.d/\*\.conf' "$ROOT/etc/ld.so.conf" || stop "/etc/ld.so.conf does not read /etc/ld.so.conf.d"
for x in "$ROOT"/etc/ld.so.conf.d/*.conf; do [[ $(basename "$x") > 00-command-gl.conf ]] || stop "$x would come before the new file"; done
json=$ROOT/usr/share/glvnd/egl_vendor.d/50_mesa.json; grep -Eq '"library_path"[[:space:]]*:[[:space:]]*"libEGL_mesa\.so\.0"' "$json" 2> /dev/null || stop "$json does not name libEGL_mesa.so.0 without a folder"
for x in "$ROOT"/etc/glvnd/egl_vendor.d/*.json "$ROOT"/usr/share/glvnd/egl_vendor.d/*.json; do [ ! -e "$x" ] || ! grep -Eq '"library_path"[[:space:]]*:[[:space:]]*"[^"]*/libEGL_mesa' "$x" || stop "$x names another Mesa driver with its folder, so programs would get a mix of two"; done
for x in $libs gbm/dri_gbm.so; do bad=$(LD_LIBRARY_PATH=$d/lib ldd "$d/lib/$x" 2>&1 | grep -E 'not found|not a dynamic|cannot') && stop "this system lacks what the driver needs: $(tr -s '\t\n' ' ' <<< "$bad")"; done
was=$(list); [ -n "$was" ] || stop "ldconfig does not show the libraries"; for x in $ours libEGL.so.1; do [ -n "$(first $x "$was")" ] || stop "the system has no $x of its own"; done; before=$(hashes "$was")
madetop=; [ -d "$top" ] || madetop=1
listed= temp=$ROOT/etc/ld.so.cache~ oldtemp=; [ ! -e "$temp" ] || oldtemp=1                                                                  # ldconfig leaves its half written list there when the disk is full
# takes away only what this script has just made. The record goes last: as long as it is there, remove.sh can finish the work
undo() { trap '' INT TERM HUP; rm -f "$conf" "${conf%/*}/.00-command-gl.new"; for x in $files; do rm -f "${base:?}/$x"; done; rmdir "${base:?}/lib/gbm" "${base:?}/lib" "${base:?}/share/drirc.d" "${base:?}/share" 2> /dev/null; rm -f "${base:?}/state"; rmdir "${base:?}" 2> /dev/null; [ -z "$madetop" ] || rmdir "${top:?}" 2> /dev/null; l=0; [ -z "$listed" ] || cache || l=1; [ -n "$oldtemp" ] || rm -f "$temp"; [ $l = 0 ] || { echo "STOP: $1. All is taken back except the list of ldconfig. Make some room on the disk, then: sudo ldconfig"; exit 1; }; stop "$1"; }
trap 'undo "interrupted"' INT TERM HUP
# the record comes first, so that remove.sh can also take back an installation that was cut off, by a power cut for example
mkdir -p "$base" && { [ -z "$madetop" ] || echo madetop; } > "$base/state" && mkdir -p "$base/lib/gbm" "$base/share/drirc.d" || undo "$base can't be made, perhaps the disk is full"
for x in $files; do cp "$d/$x" "$base/$x" && cmp -s "$d/$x" "$base/$x" || undo "copying $x failed, perhaps the disk is full"; done; chmod 644 "$base"/lib/*.so* "$base/lib/gbm/dri_gbm.so" "$base"/share/drirc.d/*.conf && chmod 755 "$base/remove.sh" || undo "the rights can't be set"
{ (cd "$base" && for x in $files; do sha256sum "$x" || exit 1; done | sed 's/^/ours /') && sed 's/^/system /' <<< "$before"; } >> "$base/state" || undo "the record can't be written"
listed=1; sync; printf '# OpenGL driver of Command OS. Away with it: sudo /opt/command-os/mesa-command/remove.sh\n%s\n' "$base/lib" > "${conf%/*}/.00-command-gl.new" && mv "${conf%/*}/.00-command-gl.new" "$conf" && cache || undo "ldconfig failed"
now=$(list); for x in $ours; do [ "$(first $x "$now")" = "$base/lib/$x" ] || undo "programs would not get the new $x"; done
for x in $theirs; do [ "$(first $x "$now")" = "$(first $x "$was")" ] || undo "$x would no longer be the one of the system"; done; [ "$(hashes "$now")" = "$before" ] || undo "a file of the system changed meanwhile"
trap - INT TERM HUP; sync
echo "Installed. Programs that you start from now on use it. Those that run, the desktop too, keep the old driver until you log out or restart. Nothing was restarted."
echo "Back, also from a text console or ssh:   sudo /opt/command-os/mesa-command/remove.sh"
