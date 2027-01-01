#!/bin/sh
# try.sh PROGRAM [ARGUMENTS]     runs one program on this driver. Installs nothing
d=$(cd "$(dirname "$0")" && pwd) || exit 1; [ $# -gt 0 ] || { echo "try.sh PROGRAM [ARGUMENTS]"; exit 1; }
VK_DRIVER_FILES=$d/share/vulkan/icd.d/command_v3dv.aarch64.json VK_ICD_FILENAMES=$d/share/vulkan/icd.d/command_v3dv.aarch64.json exec "$@"
