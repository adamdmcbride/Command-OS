#!/bin/sh
# use.sh PROGRAM [ARGUMENTS]     runs one program with this driver as its only OpenCL driver. Installs nothing; writes one line into the folder vendors beside it
d=$(cd "$(dirname "$0")" && pwd) || exit 1; [ $# -gt 0 ] || { echo "use.sh PROGRAM [ARGUMENTS]"; exit 1; }; l=$d/lib/libGalliumOpenCL.so.1 f=$d/vendors/command-opencl.icd
[ "$(cat "$f" 2> /dev/null)" = "$l" ] || { mkdir -p "$d/vendors" && echo "$l" > "$f"; } || exit 1
OCL_ICD_VENDORS=$d/vendors OCL_ICD_FILENAMES='' exec "$@"
