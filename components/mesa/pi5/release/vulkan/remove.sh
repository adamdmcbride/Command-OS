#!/bin/bash
# sudo /opt/command-v3dv/remove.sh     takes back what install.sh did: the kept file goes back to its place, then the library is deleted. ROOT=/folder as for install.sh
#   The remove.sh in the folder of the download does the same, also after an installation or a removal that was cut off.
set -u; umask 022; export LC_ALL=C; ROOT=${ROOT:-}; base=$ROOT/opt/command-v3dv; stop() { echo "STOP: $*. Nothing was changed."; exit 1; }; sum() { sha256sum "$1" 2> /dev/null | cut -c1-64; }; get() { sed -n "s/^$1 //p" "$base/state"; }
[ -n "$ROOT" ] || [ "$(id -u)" = 0 ] || stop "run it with sudo"; [ -d "$base" ] && [ ! -L "$base" ] || stop "nothing is installed"
# cut off before the record was written, or after it was deleted: then nothing else is there
if [ ! -e "$base/state" ]; then [ -z "$(find "$base" ! -path "$base" ! -path "$base/state.new" | head -1)" ] || stop "$base has no record, so it is not from this package or was changed by hand"; rm -f "${base:?}/state.new"; rmdir "${base:?}" || exit 1; echo "Removed the rest of an installation that was cut off."; exit 0; fi
name=$(get file) h=$(get library); [[ $h =~ ^[0-9a-f]{64}$ ]] && [[ $name == /*.json ]] || stop "$base/state can't be read"; f=$ROOT$name t=$ROOT$name.command-v3dv
if [ "$(sum "$f")" = "$(get old)" ]; then echo "$name is the system's own file."
elif [ "$(sum "$f")" = "$(get new)" ]; then [ "$(sum "$base/old/icd.json")" = "$(get old)" ] || stop "the kept file has been changed: $base/old/icd.json"
  cp -p "$base/old/icd.json" "$t" && [ "$(sum "$t")" = "$(get old)" ] && mv "$t" "$f" || { rm -f "${t:?}"; stop "$f can't be replaced. Is the disk full?"; }; sync; echo "$name is the old file again."
elif [ -e "$f" ] && ! grep -q /opt/command-v3dv/ "$f"; then echo "$name has been replaced since, probably by a system update. It stays as it is."
elif [ ! -e "$f" ] && [ ! -L "$f" ]; then # deleted: by hand, or because the system's Vulkan driver was removed
  l=$(sed -n 's/.*"library_path"[^"]*"\([^"]*\)".*/\1/p' "$base/old/icd.json" 2> /dev/null)
  if [[ $l == /* && -e $ROOT$l && -d $(dirname "$f") ]]; then cp -p "$base/old/icd.json" "$t" && mv "$t" "$f" || { rm -f "${t:?}"; stop "$f can't be put back. Is the disk full?"; }; sync; echo "$name was gone, the old file is there again."
  else echo "$name is gone, and so is the system's own driver. It stays that way."; fi
else stop "$f was changed by hand; the kept file is $base/old/icd.json"; fi
rm -f "${t:?}" "${base:?}/${h:?}/lib/libvulkan_broadcom.so" "${base:?}/old/icd.json" "${base:?}/remove.sh" "${base:?}/state.new"
rmdir "${base:?}/${h:?}/lib" "${base:?}/${h:?}" "${base:?}/old" 2> /dev/null; rm -f "${base:?}/state"; rmdir "${base:?}" 2> /dev/null || echo "Something else lies in $base, it was left there."; sync
echo "Removed. Programs that run keep this driver until they end. Nothing was restarted."
