#!/usr/bin/env bash
# Produce Valve's host tool from the pinned public checkout in a native ARM64 Linux builder.
set -euo pipefail
src=$(realpath "${1:?path to public Lepton git checkout}")
out=$(realpath -m "${2:?output archive path}")
commit=273ad7d11f67f30205f2e5274775fe17a0cc7d9f
test "$(uname -sm)" = "Linux aarch64"
test ! -e "$out"
test "$(git -C "$src" rev-parse "$commit^{commit}")" = "$commit"
work=$(mktemp -d)
trap 'rm -rf -- "$work"' EXIT
mkdir -p "$work/source" "$work/package" "$(dirname "$out")"
git -C "$src" archive "$commit" -- compat_tool LICENSE.md LICENSES README.md | tar -xf - -C "$work/source"
ct=$work/source/compat_tool
p=$work/package
cp -a "$work/source"/{LICENSE.md,LICENSES,README.md} "$p/"
cp -a "$ct"/{lepton,toolmanifest.vdf} "$p/"
mkdir -p "$p/liblepton" "$p/images"
cp -a "$ct/liblepton/"*.sh "$ct/liblepton/"{perfetto,soreplacements.txt,lepton.seccomp.json} "$p/liblepton/"
cp -a "$ct/images/rootfs_overlay" "$p/images/"
export CARGO_TARGET_DIR=$work/target
for component in apk_extractor mdns_publisher binderctl; do
    manifest="$ct/liblepton/$component/Cargo.toml"
    case "$component" in
        apk_extractor) name=apk-info-extractor; dest=liblepton/apk_extractor/bin ;;
        mdns_publisher) name=lepton-mdns-publish; dest=liblepton/mdns_publisher/bin ;;
        binderctl) name=binderctl; dest=images/rootfs_overlay/vendor/bin ;;
    esac
    if [[ $component == binderctl ]]; then
        RUSTFLAGS='-C target-feature=+crt-static' cargo build --release --locked --manifest-path "$manifest"
    else
        cargo build --release --locked --manifest-path "$manifest"
    fi
    install -Dm755 "$CARGO_TARGET_DIR/release/$name" "$p/$dest/$name"
    install -Dm644 "${manifest%/*}/Cargo.lock" "$p/locks/$component.lock"
    cargo metadata --locked --format-version 1 --manifest-path "$manifest" | python3 -c 'import json,sys
for x in sorted(json.load(sys.stdin)["packages"],key=lambda p:p["id"]):
 print(x["name"],x["version"],x["license"] or x["license_file"] or "see source",sep="\t")' >"$p/locks/$component-licenses.tsv"
done
printf '%s\n' 'v3.3.3' >"$p/version.txt"
printf '%s\n' "$commit" >"$p/SOURCE-COMMIT"
tool="$p/liblepton/apk_extractor/bin/apk-info-extractor"
test "$("$tool" --print-app-id "$ct/liblepton/apk_extractor/test/OpenBrush.xml")" = foundation.icosa.openbrush
(cd "$p" && find . -type f ! -name SHA256SUMS -print0 | sort -z | xargs -0 sha256sum >SHA256SUMS)
tmp=$(mktemp "$(dirname "$out")/.command-lepton-archive.XXXXXX")
trap 'rm -rf -- "$work"; rm -f -- "$tmp"' EXIT
tar -C "$p" --sort=name --mtime=@0 --owner=0 --group=0 --numeric-owner --zstd -cf "$tmp" .
chmod 0644 "$tmp"
mv -T "$tmp" "$out"
sha256sum "$out"
