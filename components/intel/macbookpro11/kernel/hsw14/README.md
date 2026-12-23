# Haswell kernel source replay

The HSW14 delta follows [HSW13](../hsw13/README.md). It changes the i915
execbuffer relocation and handle lists and the ASIX USB Ethernet receive
path. Only these two files differ across the 26 paths in the manifests.
Boot parameters, firmware, local modules and disk images are separate.

From the Command OS repository root on Linux, check the affected files
without a prebuilt kernel or private checkout. Run as a regular user.

```bash
set -euo pipefail
here="$PWD/components/intel/macbookpro11/kernel"
base=0c2bc7e77f8a46125d6da37a048612fe7dd4be24
work=$(mktemp -d)
cd "$work"
while read -r digest file; do
  curl -qfsSL --retry 3 --proto '=https' --create-dirs \
    "https://raw.githubusercontent.com/torvalds/linux/$base/${file#./}" -o "$file"
done < "$here/hsw13/linux-stock.sha256"
sha256sum -c "$here/hsw13/linux-stock.sha256"
for rev in hsw13 hsw14; do
  git apply "$here/$rev/$rev.patch"
  sha256sum -c "$here/$rev/$rev.sha256"
done
git apply -R "$here/hsw14/hsw14.patch"
sha256sum -c "$here/hsw13/hsw13.sha256"
git apply -R "$here/hsw13/hsw13.patch"
sha256sum -c "$here/hsw13/linux-stock.sha256"
```

For a complete Linux source tree start with the same upstream commit
and apply the two patches in order. The original HSW14 configuration
differs from the recorded HSW13 configuration only in
`CONFIG_LOCALVERSION="-command-hsw14"`. This procedure verifies source
contents. The [generic image build](../../../../../builder/clean/README.md)
continues to use the Valve kernel. Nothing in the replay changes a boot entry.
