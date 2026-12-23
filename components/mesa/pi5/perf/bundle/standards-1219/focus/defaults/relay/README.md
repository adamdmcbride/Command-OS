# Preserve an external wait across a V3D fence snapshot

On the private de4ef02374f7 Mesa export, the context can hold both a
last submitted GPU job (out_sync) and a later external dependency
(in_fence_fd). Flushing an empty job list leaves the latter pending.
Previously, signaling or returning a fence at this point copied only
the last job. A consumer could observe completion before its dependency.

Apply wait.patch then flush.patch. Both use the existing v3d_input_sync
helper, which merges the two sync files into the existing input syncobj.
No new descriptor is retained by the context. A signal snapshots the
merged dependency and leaves the pending file owned by the context.
Subsequent commands can therefore still wait on it. Successful job submission
consumes it through the existing v3d_sync_submitted path. No host wait
was added. A failed timeline transfer now logs the error without forcing
the point to signal. A failed flush export releases the old reference,
and an allocation failure closes the exported file.

## Offline test

[relay.cpp](relay.cpp) compiles the actual callback bodies with deterministic
stand-ins for DRM, file ownership and the two flush helpers. Each bit
represents a producer. The test checks every subset of producers released,
including both orders. The 72 cases combine four destinations, three input
kinds, zero to two external waits and a flush with or without a job.
The four repeated-signal checks add a second wait and then flush a job.
The fault tests cover export, merge, import, transfer and allocation.
They require an error, no premature publication, an intact pending
dependency and no outstanding temporary files. The M3 run with Clang
address and undefined behavior sanitizers matched the ordinary build.

| Change | Incorrect snapshots of 72 | Repeated chains correct | Mishandled errors of 18 |
| --- | ---: | ---: | ---: |
| None | 24 | 0/4 | 15 |
| Semaphore signal only | 6 | 3/4 | 5 |
| Signal and flush | 0 | 4/4 | 0 |

These tests start with available input points and successful acquisition.
They do not cover a failed wait import or an unavailable source point.
The signal callback returns void. A transfer error cannot tell an external
consumer that a reused destination still holds an older value. Keep this
candidate private pending error-path review and hardware interoperability
checks. No native sync-file operation was executed by the model.

## Reproduction

Use an isolated copy of the matching export. Verify source.sha from the
Mesa root before applying any patch. Run the following from the fixture
directory with V set to the absolute path of the selected source's
src/gallium/drivers/v3d. Use a separate scratch folder for each version.

```sh
set -eu
D=$(mktemp -d)
sed -n '/^v3d_input_sync(/,$p' "$V/v3d_pending.cpp" | sed '1s/^/bool /' >"$D/pending.inc"
sed -n '/^v3d_fence_server_signal(/,/^}/p; /^v3d_fence_server_sync(/,/^}/p' "$V/v3d_fence.c" |
    sed 's/^v3d_fence_server_/static void v3d_fence_server_/' >"$D/server.inc"
sed -n '/^v3d_pipe_flush(/,/^}/p' "$V/v3d_context.c" |
    sed '1s/^/static void /' >"$D/flush.inc"
c++ -std=c++17 -O2 -Wall -Wextra -Wno-unused-parameter -Werror -I"$D" relay.cpp -o "$D/test"
"$D/test"
```

The first two variants must return 1, the combined variant 0.
Compare results to [the recorded cases](evidence/expected.txt).

## ARM64 rebuild

M5 root `~/Developer/command-build/command-os/work/api1221.uIUi9FfO`.
Apply [the manifest](evidence/m5.sha256) there. relaybuild3.task and
relaybuild3.body contain the exact scratch build and test procedure.
The reference ELF c6068867 was followed by b5456f30 (signal alone),
d7bd5b46 (both), c6068867, d7bd5b46 and c6068867. Both reversals were
byte identical. The private library is relaybuild3/private.so. Its
needed libraries and SONAME matched the original. The only dynamic
symbol change was removal of the drmSyncobjTimelineSignal import.
The strict first build stopped on that difference. The second attempt
stopped on a shell quoting error. Both stops remain in the record.
The third build checks for exactly this deletion and runs all three
C++ model variants on ARM64 with no DRM device.

The full driver was linked. The callback tests compiled source extracts
separately. Deployment, physical producer/consumer timing, compositor
interoperability and conformance are outside this result.

The captured M5 fixture has one extra final newline. The checked-in
copy omits that blank line and was replayed locally. To check the
archived source digest, use `(cat relay.cpp && echo) | shasum -a 256`.
