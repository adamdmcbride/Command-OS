#!/bin/bash
# sudo /opt/command-os/mesa-command/remove.sh     back to the OpenGL driver of the system. Needs no picture, no network and no other file of the package. ROOT=/folder as for install.sh
#   The remove.sh in the folder of the download does the same, also after an installation that was cut off.
#   First the one file that leads programs to this driver goes, so that the way back works even when the rest is damaged.
set -u; umask 022; PATH=$PATH:/usr/local/sbin:/usr/sbin:/sbin; export LC_ALL=C; ROOT=${ROOT:-}; top=$ROOT/opt/command-os base=$ROOT/opt/command-os/mesa-command conf=$ROOT/etc/ld.so.conf.d/00-command-gl.conf
[ -n "$ROOT" ] || [ "$(id -u)" = 0 ] || { echo "STOP: run it with sudo. Nothing was changed."; exit 1; }
[ -e "$base/state" ] || grep -qF 'Away with it: sudo /opt/command-os/mesa-command/remove.sh' "$conf" 2> /dev/null || { echo "STOP: nothing of this package is installed. Nothing was changed."; exit 1; }
cache() { if [ -n "$ROOT" ]; then ldconfig -X -f "$ROOT/etc/ld.so.conf" -C "$ROOT/etc/ld.so.cache"; else ldconfig -X; fi; }; list() { if [ -n "$ROOT" ]; then ldconfig -p -C "$ROOT/etc/ld.so.cache"; else ldconfig -p; fi | grep AArch64; }
rm -f "$conf" "${conf%/*}/.00-command-gl.new"; [ ! -e "$conf" ] || { echo "STOP: $conf can't be deleted. Nothing was changed."; exit 1; }
temp=$ROOT/etc/ld.so.cache~ oldtemp=; [ ! -e "$temp" ] || oldtemp=1                    # a full disk: ldconfig leaves its half written list there
cache || { [ -n "$oldtemp" ] || rm -f "$temp"; echo "STOP: ldconfig failed, perhaps the disk is full. Programs keep this driver until then: make some room, then start this again"; exit 1; }
if list | grep -qF "$base/"; then echo "STOP: another file in /etc/ld.so.conf.d still leads to $base/lib. The driver files were left there."; exit 1; fi
bad=0; while read -r h f; do if [ "$(sha256sum "$f" 2> /dev/null | cut -c1-64)" = "$h" ]; then :; else echo "note: $f is not the file it was when this driver was installed, probably a system update. It stays as it is."; bad=1; fi; done < <(sed -n 's/^system //p' "$base/state" 2> /dev/null)
[ $bad = 1 ] || ! grep -q '^system ' "$base/state" 2> /dev/null || echo "The system's own OpenGL files are byte for byte what they were."
madetop=$(grep -cx madetop "$base/state" 2> /dev/null)
for x in lib/libEGL_mesa.so.0 lib/libGLX_mesa.so.0 lib/libgbm.so.1 lib/libgallium-27.0.0-devel.so lib/gbm/dri_gbm.so share/drirc.d/00-mesa-defaults.conf share/drirc.d/00-v3d-defaults.conf remove.sh; do rm -f "${base:?}/$x"; done
rmdir "${base:?}/lib/gbm" "${base:?}/lib" "${base:?}/share/drirc.d" "${base:?}/share" 2> /dev/null; rm -f "${base:?}/state"; rmdir "${base:?}" 2> /dev/null; [ ! -e "$base" ] || echo "Something else lies in $base, it was left there."
[ "$madetop" != 1 ] || rmdir "${top:?}" 2> /dev/null; sync
echo "Removed. Programs that you start from now on use the system's driver. Those that run, the desktop too, keep this one until they end. Nothing was restarted."
echo "No picture on the screen? Now: sudo systemctl restart lightdm   or   sudo reboot"
