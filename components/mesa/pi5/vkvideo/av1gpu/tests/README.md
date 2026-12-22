# AV1 Vulkan buffer allocation regression

Use an ARM64 Linux host with the Vulkan headers. The test supplies its own Vulkan callbacks. Run from this directory, without a Vulkan library or GPU.

```sh
unset AV1VK_IGNORE_STORAGE_LIMIT
out=$(mktemp -d)
c++ -std=c++17 -O1 -pthread -I../src/av1vk memory_types.cpp ../src/av1vk/av1vk.cpp -o "$out/test"
"$out/test" fixed
```

Only the original implementation should accept the `original` expectations. To compare, compile the same test against av1vk.cpp blob `7d81ca95b18d389e0ad4d40ab80ff07dcd806f2d` and av1vk.h blob `bc547bbeb0dfba535a0dd5c3f0636411cf2db164` with the same function list and use `original` instead of `fixed`.

The M5 ARM64 guest repeated both arms twice in `binary1219.pHGnNBwD/avtrial1-run.root`. Both original runs matched 36 expectations, including incorrect choices and the staging registration left behind on failure. Both revised runs matched 39 expectations, with zero live objects at exit. Both inverse controls returned 1 on the incompatible selection. The tests cover restricted memory type masks, bind and map errors and failed staging. They do not execute a decode, submit to a GPU, exercise a successful device-only clear or validate fence lifetimes.

The expanded fixed-mode run5 now checks 47 cases, including six failed
device-only clear steps and a successful mock fill, barrier, submit,
five-second fence contract and cleanup. It exercises the staging map error
with a real allocated mock destination. It also checks alignment overflow,
null and out-of-range upload inputs, a zero-size operation and the last
legal write. See [the combined worker checks](../../tests/README.md).
The original 39-case result above belongs to the earlier fixture.

Run6 extends the fixed fixture to 54 cases. It checks the exact ranges of
both flush and invalidation for a noncoherent 512-byte buffer, including
cross-atom writes, the final byte and a request for the remaining mapping.
