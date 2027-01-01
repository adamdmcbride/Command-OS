#!/bin/bash
# needs.sh FOLDER [ALSO.so ...]     every function that the libraries of a package take from outside: who has it, and from which version on (Debian's lists of symbols). Runs on Debian.
#   Ends with 1 if a function is nowhere, comes from a library that is not in SYSTEM below, or if Debian's list does not know it. Prints one line for each library of the system, then the newest functions
set -uo pipefail; export LC_ALL=C; o=$(realpath "$1"); shift; t=$(mktemp -d); trap 'rm -rf "${t:?}"' EXIT; bad=0; l=/usr/lib/aarch64-linux-gnu
# Debian has no list for zstd: these are in the stable part of zstd.h, "requires v1.4.0" at the latest
ZSTD=' ZSTD_CCtx_setParameter ZSTD_compress ZSTD_compress2 ZSTD_compressBound ZSTD_createCCtx ZSTD_decompress ZSTD_findFrameCompressedSize ZSTD_freeCCtx ZSTD_getErrorName ZSTD_getFrameContentSize ZSTD_isError '
SYSTEM='libc.so.6 libm.so.6 ld-linux-aarch64.so.1 libstdc++.so.6 libgcc_s.so.1 libz.so.1 libzstd.so.1 libdrm.so.2'
syms() { nm -D --with-symbol-versions "$@" 2> /dev/null; }
for f in $(find "$o" -name '*.so*' -type f) "$@"; do syms --defined-only "$f" | awk '{print $NF}' | sed 's/@.*//'; done | sort -u > "$t/own"
for s in $SYSTEM; do syms --defined-only "$l/$s" | awk -v s="$s" '{n=$NF; sub(/@@/, "@", n); print n, s; if (n !~ /@/) next}'; done | sort -u > "$t/sys"
for f in $(find "$o" -name '*.so*' -type f) "$@"; do b=$(basename "$f"); for n in $(readelf -d "$f" | sed -n 's/.*NEEDED.*\[\(.*\)\]/\1/p'); do [ -n "$(find "$o" -name "$n")" ] || [[ " $SYSTEM " == *" $n "* ]] || { echo "WRONG $b needs $n, which is neither in the package nor allowed"; bad=1; }; done
  # U = must be there; w and v may be missing
  syms --undefined-only "$f" | awk '$1 == "U" {print $2}' | sed 's/@@/@/' | sort -u | while read -r u; do echo "$b $u"; done; done | tee >(grep ^WRONG >&2) | grep -v ^WRONG > "$t/want"
grep -c . "$t/want" > "$t/n"; awk 'FILENAME==ARGV[1] {own[$1]; next} FILENAME==ARGV[2] {sys[$1]=$2; next} {n=$2; sub(/@.*/, "", n); if ($2 in sys) print "S", sys[$2], $2, $1; else if (n in own) print "P", $2, $1; else print "NOWHERE", $2, $1}' "$t/own" "$t/sys" "$t/want" > "$t/all"
if grep ^NOWHERE "$t/all"; then bad=1; fi; echo "$(cat "$t/n") functions are wanted: $(grep -c ^P "$t/all") are in the package, $(grep -c ^S "$t/all") come from the system"
for s in $SYSTEM; do awk -v s="$s" '$1=="S" && $2==s {print $3}' "$t/all" | sort -u > "$t/u"; [ -s "$t/u" ] || continue; p=$(dpkg-query -S "*/$s" 2> /dev/null | grep -m1 "aarch64\|/lib/" | sed 's/: .*//'); q=/var/lib/dpkg/info/$p.symbols; [ -e "$q" ] || q=/var/lib/dpkg/info/${p%%:*}.symbols
  while read -r u; do n=${u%@*} v=${u#*@}; [ "$n" != "$u" ] || v=Base; m=$(awk -v a="$n@$v" -v c="(c++)" '$1==a {print $2; exit}' "$q" 2> /dev/null); [ -n "$m" ] || m=$(awk -v a="(symver)$v" '$1==a || $1=="(symver|optional)" a {print $2; exit}' "$q" 2> /dev/null); [ -n "$m" ] || [[ "$ZSTD" != *" $u "* ]] || m=1.4.0; echo "${m:-unknown} $u"; done < "$t/u" | sort -V > "$t/v"
  tags=$(sed -n 's/.*@//p' "$t/u" | grep -oE '^(GLIBC|GLIBCXX|CXXABI|GCC|ZLIB)_[0-9.]+' | sort -uV | awk -F_ '{m[$1]=$0} END {for (i in m) printf "%s ", m[i]}'); k=$(grep -v ^unknown "$t/v" | tail -1 | cut -d' ' -f1)
  echo "$s: $(wc -l < "$t/u") functions, ${tags:-no versions in the names; }from version ${k:-?} on${k:+ because of $(grep "^$k " "$t/v" | head -3 | cut -d' ' -f2 | tr '\n' ' ')}"; if [ -z "$tags" ] && grep -q ^unknown "$t/v"; then grep ^unknown "$t/v" | head -5; bad=1; fi; done
echo "NEEDS wrong=$bad"; [ $bad = 0 ]
