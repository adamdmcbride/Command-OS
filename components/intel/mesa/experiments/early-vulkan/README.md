# Intel Vulkan source history before v48

This archive reconstructs the December 19 Intel handoff. Keep these
experiments separate from [the selected Vulkan series](../../vulkan/FINAL_SERIES).
Use the current series for the later fixes to fragment shading, texture
offsets and border colors. No build or hardware qualification is implied.

[trees.tsv](trees.tsv) records the exact Git tree before and after each
source change. The seven numbered patches in order reproduce the local
history from 9f8096d through 14e705d. Patch 00 bridges the shared Intel
base to the original lab root. The five worktree patches include the
corresponding new source files. They are independent endpoints.

| Starting point | Apply one of these |
| --- | --- |
| After 05, d345106 | mesa-g.patch or mesa-video.patch |
| After 06, 14e705d | mesa.patch, mesa-rt.patch or mesa-tc.patch |

The historical GL lane already reproduces from the shared ELK patch and
the current [GL patches](../../gl/patches). Comparing after every change
matched the 15 source trees through 487a08a. No raw bundles, personal
paths, build products or system configuration are included here.

## Recheck the Vulkan trees

Use a Mesa repository containing the shared Intel base
`d8ea3a6ac31f9766977b513978bcb18e35147fff`. Set MESA to that
repository's absolute path. Run from this folder. The separate Git index
leaves the checkout untouched. Each numbered change creates the base tree
for the next, so keep the order in the manifest.

```sh
set -eu
shasum -a 256 -c source.sha256
scratch=$(mktemp -d)
export GIT_INDEX_FILE="$scratch/index"
while read -r patch before after
do
    if [ "$patch" = patch ]; then continue; fi
    git -C "$MESA" read-tree "$before"
    git -C "$MESA" apply --cached --whitespace=nowarn "$PWD/$patch"
    test "$(git -C "$MESA" write-tree)" = "$after"
    git -C "$MESA" apply --cached --whitespace=nowarn -R "$PWD/$patch"
    test "$(git -C "$MESA" write-tree)" = "$before"
    echo "Verified $patch"
done < trees.tsv
```
