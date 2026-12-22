# CPU placement control for the Pi 5

An earlier boardup3 comparison measured a thread round trip of 5,389 ns
on Command OS and 4,983 ns on stock Pi OS. Neither that difference
nor a VM measurement identifies the scheduler as its cause. This
additional comparison uses the same sequenced channel request and
complement reply as the [board probe](../combined/internal-index/bounded.rs).
The extra warmup and scope mean the two binaries need separate results.

Two fresh worker threads either inherit the allowed CPUs (A) or each
request one separate CPU from the highest two already allowed (B).
Only the two child threads call sched_setaffinity, always for themselves.
The parent checks that its mask stays the same. No privileged operation,
machine policy, file, device or network change is involved. The worker
threads exit before the next pair starts. A restricted process with fewer
than two CPUs refuses with exit 77. Use Linux ARM64 only.

```sh
rustc --edition=2021 -Dwarnings --test placement.rs -o tests
./tests
rustc --edition=2021 -Dwarnings -O -C overflow-checks=yes -C strip=symbols placement.rs -o worker
timeout -k 1 10 ./worker --bounded
```

For an operator-reviewed trial, keep the same binary, power mode,
display, cooling and background activity on both boots. Verify identities
and the effective CPU set independently. Run three fresh processes per
system, preserving complete stdout and stderr. Require exit zero, empty
stderr, identical allowed sets and selected pair, eight ordered PAIR rows
with split values 01101001 and the final PLACEMENT_PASS line. Each trial
checks 128 warmups and 2,048 measured exchanges. A timeout, missing pair,
unexpected worker placement or system health change invalidates the run.

Report the median of each condition per process then the median of three
processes for p50, p99, total elapsed time and summed worker CPU time.
Keep maxima and both ABBA and BAAB blocks visible to detect order effects.
CPU time is a separate estimate with slightly different start and end
points. Endpoints cannot count intervening migrations. The same-core
scheduler behavior and independent cores can differ, especially when the
desktop is busy. Do not apply a profile without a consistent improvement
under application load and review of tail times and CPU cost. This test
does not measure frame latency or select a system setting.

## Off-device checks

The M5 ARM64 Linux guest checked the CPU-selection model, including all
16 low four-core masks and sparse masks to CPU 1023. Two full runs
completed 32,768 timed exchanges and 2,048 warmups. A single allowed
CPU and a wrong argument yielded 77 and 64 with no stdout. No Pi
timing or host policy recommendation follows from the guest results.

Under ~/Developer/command-build/pi-kernel-r27/csq.cM0oyiAE on M5 the
cpu1.receipt digest is 3559f43c9552fd08e2f7d39b861f928b6dde825f70ff4b086077df734f583d4c.
The ARM64 cpu1.out/worker digest is
67d3bda72370f8588b7277271a28f48642d00f437064ada1f20788b4742cf2fa.
