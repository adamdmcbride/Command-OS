# Same-program Rusticl rebuild

Derived from Command-OS components/mesa/pi5/perf/bundle/standards-1219/focus/defaults/cl/failure.cpp
(6fe02bde54f5720e64522d023ceea20edff1be1f49966b373c2925467db7e236).
Build with C++17, -O2 -Wall -Wextra -Werror -l:libOpenCL.so.1 -ldl in the
isolated ARM64 SDK. Use the focus/libclc/README.md strict fixture with the
normal-priority no-device shim and shader cache disabled. No arguments.
Keep each process's complete stdout, stderr and status separately, including
the first failure. Never run this client on hardware.

| Step | Build rc / status | Only published kernel |
| --- | --- | --- |
| 1 | 0 / 0 | tagged, two arguments |
| 2 | -11 / -2 | none |
| 3 | 0 / 0 | recovered, one argument |

Step 2 requires the exact constant buffer upload fence error, rejection of
all four names and both enumeration methods with -45. Successful steps
reject every other name with -46 and verify the kernel's program identity.
Each successful kernel is released before rebuilding the same program.
The final line must be SAME_PROGRAM_OK builds=3 failures=1 dispatches=0 readbacks=0.
This probes metadata invalidation and recovery only.

## Verified scope

Use one context and program with -cl-std=CL3.0 and -DSTEP=1, 2, 3 in order.
Run the normal compile and capability controls on the private parent
`acc1300e45487c53183ed651d5aac07c7b4a6356b7663b7f98c713211bcbf0ba`.
Apply [helper.patch](../../../cl/helper.patch) followed by
[helper-staging.patch](../../../cl/helper-staging.patch) without the
migration patch. The M5 built
`c309f76578c6d3543a015e902a299722d99faf95adb32bb4234675174ec75b4f`.
Run the three-step fixture on this helper version, reverse to the exact
parent for the capability control and reapply for a second run. The
failure sequence was exercised only on the helper builds. Each exited
zero with exactly one expected `MESA: error: Export failed` from the
offline shim. Stdout, stderr and exit status matched across both runs.
The parent and helper each rebuilt byte for byte. Never treat a real
device export error as the synthetic condition used here.
