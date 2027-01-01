#!/bin/sh
# try.sh PROGRAM [ARGUMENTS]     runs one program, and what it starts, on this OpenGL driver. Installs nothing
d=$(cd "$(dirname "$0")" && pwd) || exit 1; [ $# -gt 0 ] || { echo "try.sh PROGRAM [ARGUMENTS]"; exit 1; }
# a system that names its own Mesa with a folder, as Command OS does, would give a mix of two drivers
for x in /etc/glvnd/egl_vendor.d/*.json /usr/share/glvnd/egl_vendor.d/*.json; do
  if [ -z "${__EGL_VENDOR_LIBRARY_FILENAMES:-}" ] && grep -Eq '"library_path"[[:space:]]*:[[:space:]]*"[^"]*/libEGL_mesa' "$x" 2> /dev/null; then export __EGL_VENDOR_LIBRARY_FILENAMES="$d/share/glvnd/50_mesa.json"; fi; done
LD_LIBRARY_PATH=$d/lib${LD_LIBRARY_PATH:+:$LD_LIBRARY_PATH} GBM_BACKENDS_PATH=$d/lib/gbm DRIRC_CONFIGDIR=$d/share/drirc.d exec "$@"
