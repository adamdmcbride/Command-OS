#!/bin/bash
# pack.sh LIBRARY COMPILER OUT   makes the standalone folder: our two libraries, and the libraries of LLVM that the compiler needs.
#   lib/libGalliumOpenCL.so.1                     the driver; no LLVM in it
#   lib/gallium-opencl/lib/libGalliumOpenCLc.so       opened with the first program in OpenCL C, finds the rest beside it ($ORIGIN)
#   lib/gallium-opencl/lib/libLLVM*, libclang-cpp*, libLLVMSPIRVLib* and what those need beyond the base system
# What every Linux system has stays out (BASE). licenses/ has the text of each package. No symbolic links, so a copy is complete.
set -euo pipefail; umask 022; L=$1 C=$2 O=$3
BASE='^(linux-vdso|ld-linux.*|libc|libm|libdl|libpthread|librt|libstdc\+\+|libgcc_s|libz|libzstd|libdrm)\.so'
rm -rf "$O"; d=$O/lib/gallium-opencl/lib; mkdir -p "$d" "$O/licenses"; cp -L "$L" "$O/lib/libGalliumOpenCL.so.1"; cp -L "$C" "$d/libGalliumOpenCLc.so"
readelf -d "$O/lib/libGalliumOpenCL.so.1" | grep -E 'NEEDED.*lib(LLVM|clang)' && { echo "WRONG the driver itself needs LLVM"; exit 1; }
grep -q 'lib/clang' "$d/libGalliumOpenCLc.so" && { echo "WRONG the compiler looks for opencl-c.h on the system: build with -Dmesa-clc-bundle-headers=enabled"; exit 1; }
readelf -d "$d/libGalliumOpenCLc.so" | grep -qE '\(RPATH\).*\$ORIGIN' || { echo "WRONG the compiler does not look beside itself"; exit 1; }
ldd "$C" | awk '$3 ~ /^\// {print $1, $3}' | sort -u | while read -r n f; do [[ $n =~ $BASE ]] && continue; cp -L "$f" "$d/$n"
   p=$(dpkg-query -S "$(readlink -f "$f")" "$f" 2>/dev/null | head -1 | cut -d: -f1 || :); [ -z "$p" ] || [ ! -e "/usr/share/doc/$p/copyright" ] || cp -L "/usr/share/doc/$p/copyright" "$O/licenses/$p"; done
strip --strip-unneeded "$O"/lib/*.so.1 "$d"/*.so*
# each library looks beside itself first, before LD_LIBRARY_PATH and the system (RPATH, not RUNPATH): a system may have an LLVM 19.1 of its own. After strip, which can break a file that patchelf has changed
for f in "$d"/*; do patchelf --force-rpath --set-rpath '$ORIGIN' "$f"; readelf -d "$f" | grep -q '(RPATH).*\[$ORIGIN\]' || { echo "WRONG $f has no RPATH"; exit 1; }; done
(cd "$O" && find lib licenses -type f | LC_ALL=C sort | xargs sha256sum > SHA256SUMS)
cp "$(dirname "$0")/install.sh" "$(dirname "$0")/use.sh" "$O/"
# without any help from outside, everything beyond the base system must come from this folder
got=$(for f in "$d"/*; do env -u LD_LIBRARY_PATH ldd "$f"; done); ! grep 'not found' <<< "$got" || { echo "WRONG missing"; exit 1; }
out=$(awk '$3 ~ /^\// {print $1, $3}' <<< "$got" | while read -r n f; do [[ $n =~ $BASE ]] || [[ $f == "$d"/* ]] || echo "$n $f"; done); [ -z "$out" ] || { echo "WRONG taken from elsewhere: $out"; exit 1; }
bash "$(dirname "$0")/needs.sh" "$O" > "$O.needs" || { cat "$O.needs"; echo "WRONG a function is missing"; exit 1; }; tail -9 "$O.needs"
echo "PACKED $(du -sm "$O" | cut -f1) MB, $(find "$O/lib" -type f | wc -l) libraries, newest GLIBC $(objdump -T "$O"/lib/*.so.1 "$d"/* | grep -o 'GLIBC_[0-9.]*' | sort -uV | tail -1), GLIBCXX $(objdump -T "$O"/lib/*.so.1 "$d"/* | grep -o 'GLIBCXX_[0-9.]*' | sort -uV | tail -1)"
