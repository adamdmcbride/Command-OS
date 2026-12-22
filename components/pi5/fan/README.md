# Fan: automatic, full speed while testing (Pi 5 and MacBookPro11,1)

Owner request R-0658 (2026-12-18): "The fan should be on an auto mode. Then when testing it should go to max."

- **Normally automatic.** After every boot the CPU thermal zone uses the kernel's `step_wise` governor. The fan steps up by itself at the trips 50, 60, 67.5 and 75 °C and steps back down as the board cools. Nothing needs to run for this.
- **Full speed while a test runs.** Wrap the test: `command-fan-max -- COMMAND [ARGS...]`. It switches the zone to `user_space`, sets the fan to its top step, runs the command and exits with its status. On exit, normal or by signal, it hands the fan back to automatic. Several tests may hold it at once; only the last one out hands it back.
- `command-fan-max status` prints the policy, fan step and temperature. `command-fan-max auto` forces automatic again, for example after a crash.

`step_wise` only lowers a fan it raised itself, so the hand-back first sets the fan to 0. The governor then raises it again if the board is hot. On the Pi with an emulated 62 °C (`emul_temp`), it went from 0 to 2 of 4 within 4 s, then back down at the real 45 °C.

Installed on the Pi at `/usr/local/bin/command-fan-max`. Offline test: `test-command-fan-max.sh` (fake thermal zone, needs bash 4.3+ and util-linux `flock`, so run it on Linux): 11 passed, 3 of 3 runs on the Pi.

## Pi wrapper update and optional native observer

The Pi wrapper arms its exit handler before requesting manual control. It
validates the maximum step before writing, checks the step and policy at
workload exit and verifies automatic policy on final release. A failed
reassertion requests termination of the direct child. A cooling failure
returns 70 even if the workload succeeded. If automatic control cannot be
confirmed after clearing the fan, the wrapper requests maximum again and
reports failure. Check the actual policy and temperature before resuming.
An uncatchable termination or a child that ignores termination still needs
external supervision.

The optional Linux helper uses a pidfd for a child of the wrapper and polls
the cooling files on the existing interval. It only reads state. The wrapper
retains the lock, writes policy, handles signals and collects the exit status.
On an unsupported kernel, missing helper or unavailable pidfd it falls back
to the shell check. This observer cannot replace the separate temperature,
fan and recovery checks for physical trials.

Build and test on Linux with a disposable output directory in `$out`.

```sh
c++ -std=c++17 -O2 -Wall -Wextra -Werror fan-wait.cpp -o "$out/fan-wait"
COMMAND_FAN_WAIT="$out/fan-wait" bash test-command-fan-max.sh
COMMAND_FAN_WAIT="$out/absent" bash test-command-fan-max.sh
```

Production lookup is at `/usr/local/lib/command-os/fan-wait`. No binary is
installed by these tests. The hardware tests above predate this revision.

## The MacBook

The same file runs on the MacBookPro11,1, from the boot file at `/run/command-os/bin/command-fan-max` ([../../intel/macbookpro11/run](../../intel/macbookpro11/run)). When `applesmc` is present it uses the Mac method; `COMMAND_FAN_METHOD=pi|applesmc` overrides the choice.

- The Mac's fans belong to the Command OS cooling service (Codex's live boot), which runs them at full speed while anyone holds a shared `flock` on `/run/command-cooling.request`. Codex's own test scripts hold it the same way (`exec 8</run/command-cooling.request; flock -s 8`).
- `command-fan-max -- COMMAND` holds that shared lock while COMMAND runs and exits with its status. Several holders may overlap; the lock ends with each holder's process, normally, by signal or by error. It never writes to the SMC.
- If the request file is missing (the cooling service is not running) it refuses with status 70 instead of running the test without cooling.
- `status` prints each fan's speed and range, the coretemp package temperature and whether the request file exists. `auto` only prints the status: the cooling service is always automatic.

The offline test covers both machines: 22 passed on the Linux builder (2026-12-18). Not run on the Mac.
