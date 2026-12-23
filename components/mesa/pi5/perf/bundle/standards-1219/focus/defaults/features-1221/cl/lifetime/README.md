# Failed migration event lifetime

Apply release.patch after defaults/features-1221/cl/migrate.patch (1346f740).
Use its existing parent order on both ARM64 configurations. The change is
limited to core/event.rs. Local zero-fuzz application and exact reversal
were checked against the retained Rusticl source. The M5 tests use isolated drivers with no DRM device.

## Scope

The worker skips its work closure after a failed prerequisite. On normal
submission the worker consumes that closure, but a failed submit or fence
bypasses the cleanup in Event::signal. The migration implementation retains
its object list in both closures. An application may keep the failed event
for diagnostics long after the original buffer, sub-buffer and image handles
have been released.

On a negative core or EXT migration status, Event::set_status now takes
both closures under its state lock. It drops them without running them
after unlocking, before invoking the collected callbacks. Rusticl memory
destructors can query the failed event without deadlocking. Semaphore
failure handling and successful events are unchanged. Waiters can wake
after status publication and before destruction. This change promises no
destructor ordering relative to waiters or callbacks registered concurrently
after publication. It does not change image descriptor or pitch validation.

## Offline regression

Use release.cpp alongside the unmodified migration and mirror probes.
Build with C++17, -O2 -lOpenCL -ldl. Use the same isolated single ICD as
the migration test and no /dev/dri. The software build expects llvmpipe.
For the optional V3D 7.1.10.2 no-device fixture define V3D_SHIM and keep
the known failed fence exports. The process has a 30-second alarm.

Run release with the absolute loaded driver path followed by parent or
fixed. Parent already includes the migration feature. Repeat each arm
in a new process, check reversal and require both opposite arguments to
fail on the first callback mask. The six modes cover EXT flags 0 and 1,
then core 0, 1, 2 and 3. Phase 0 supplies a failed user event, phase 1
fails the gate after flush, and phase 2 permits submission. Each case
drops all three application handles before flush and includes a duplicate
sub-buffer handle. Each queue is fresh to isolate sticky failures.

| Fixture | Events | Objects | Held at callback | Destructor status queries |
| --- | ---: | ---: | ---: | ---: |
| CPU parent | 18 | 54 | 36 | 18 |
| CPU fixed | 18 | 54 | 0 | 54 |
| V3D shim parent | 18 | 54 | 54 | 0 |
| V3D shim fixed | 18 | 54 | 0 | 54 |

The dependency failures keep status -81. Software phase 2 completes and
its destructor sees CL_RUNNING. The shim phase 2 requires -5, including
core undefined-content modes. It proves no successful GPU transfer.
Use the already registered completion callback as the observation point.
The test also waits for all three memory destructors after releasing the
event, detecting a missed release separately from temporary retention.
This is an implementation regression test, separate from conformance.

The clrelease1 software control ran both variants twice per build in the
order parent, corrected, parent, corrected, parent. The corrected f6e0c58b
and parent 5d42b519 libraries reproduced exactly. Each corrected run
released all 54 objects at callback observation and allowed 54 destructor
queries. Each parent run retained 36 until event release. Both arms kept
all successful host migrations, the 896-byte mirror and its padding intact.
The separate clretain1 V3D build reproduced 81ed6ce7 twice and restored
342a6955 byte for byte. All 144 shim events across both arms and their
repeats matched expected statuses. Each corrected process released all
54 objects before the pre-registered callbacks. The V3D test double
reported two export errors and one teardown failure for each of six
attempted submissions. This tests cancellation after an error. A real
driver must complete those submissions without fence errors.

Compile check.rs using Rust 2021. From here pass software software
or shim shim to select the capture folder and the expected results.
