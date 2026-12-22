# Haswell allocation experiments

These are private source inputs for the Iris 5100 tests. The image and the selected driver series do not consume them.

Apply [iris69-pack.patch](iris69-pack.patch) once to the clean Iris69 export with the [sweep patch](../../iris69/sweep.patch). Verify the input using [base.sha256](base.sha256). The combined patch includes the indexing, variant, host copy, event ordering and small allocation changes. Keep the earlier [overlays](overlay) separate. Some Crocus experiments were never part of the combined build.

[budget.patch](budget.patch) is a second experiment on top of the packing patch. The Command battle reached its memory guard. The recorded comparison of 734 cases per ABI excluded that budget change. Each ABI had 631 passes and 103 unsupported results in that comparison. The additional focused tests covered 27 of those 103. These figures are not conformance results.

## Rechecking the evidence

[clean.sha256](clean.sha256) identifies the private builds. The recorded artifacts and raw device logs remain in the lab. The Rust reader uses [audit.rs](audit.rs) for the QPA parser. Set HSW_PROBE_DIR to the absolute directory containing pack32.so and pack64.so as recorded in the original loader logs. The reader checks those exact paths. Use the private residency directory as the working directory for the four report modes. It expects the earlier intel-1219 data beside that directory.

```sh
rustc --edition=2021 --test verify.rs -o "$WORK/check-tests"
"$WORK/check-tests"
rustc --edition=2021 verify.rs -o "$WORK/check"
cd "$LAB"
for mode in buffers events cts optional
do
    "$WORK/check" "$mode" || exit 1
done
```

## Standalone budget test

Run from this directory in a clean checkout with a C++17 compiler. This checks the limit calculation without a GPU or device installation.

```sh
src=$(pwd)
work=$(mktemp -d)
mkdir -p "$work/src/intel/vulkan_hasvk"
cp hsw_packing.h hsw_packing.cpp "$work/src/intel/vulkan_hasvk/"
cd "$work"
git apply --include='src/intel/vulkan_hasvk/hsw_packing.*' "$src/budget.patch"
c++ -std=c++17 -O2 -Isrc/intel/vulkan_hasvk "$src/budget_test.cpp" src/intel/vulkan_hasvk/hsw_packing.cpp -o budget
./budget
```
