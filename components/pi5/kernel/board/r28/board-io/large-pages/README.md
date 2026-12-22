# Pi 5 anonymous memory policy

Use this opt-in profile only on the tested 4 KiB Command OS boardup3 kernel.
It switches anonymous transparent huge pages from 2 MiB to 64 KiB for
applications requesting large pages. The global setting stays at madvise.
It leaves explicit HugeTLB allocations, shared memory, defragmentation,
and the base page size alone. Existing allocations may retain their original size.

## Physical measurements

The same ARM64 Rust binary ran three fresh processes per group on one Pi 5,
with the performance governor and automatic cooling. The first sequence was
default, tuned, tuned, default. The second reversed that order. Each cell is
the median of four group medians in ns. Lower is better.

| Operation | Default | 64 KiB | Time change |
|---|---:|---:|---:|
| Thread round trip p50 | 5346.50 | 5346.50 | 0.00% |
| 16 MiB fill | 5123786.50 | 4351946.50 | -15.06% |
| 16 MiB sequential read | 1198504.25 | 1191815.75 | -0.56% |
| 16 MiB stride 4051 read | 14384620.50 | 10894430.25 | -24.26% |

The 16 and 32 KiB alternatives initialized a new vector faster, but cut
strided read time by less than 11% in their paired groups. The 64 KiB setting
cut that time by at least 20% in every pair. Keeping the original 2 MiB
setting and adding 64 KiB unconditionally gave little benefit. The single
64 KiB policy targets repeated access. Other workloads, especially very
large sequential mappings, may benefit from 2 MiB pages. Test on the
intended workload before enabling this on other images.

Use the [bounded Rust probe](../combined/internal-index/bounded.rs) and
the Command Mesa benchmark runner's `compare-host` on complete groups.
Verify the 64 KiB anonymous allocation counter rises and monitor memory,
allocation fallback, kernel warnings, clocks, temperatures and graphics.
An isolated memory result cannot predict whole-application FPS.

## Deployment and recovery

The original boardup3 settings are 64 KiB **never** and 2048 KiB **inherit**,
with both global transparent huge pages and defrag set to **madvise**.
First verify both size controls exist and no other policy manages them.
Place the included file in `/etc/tmpfiles.d` on Command OS only, owned by
root with mode 0644. Apply just this file with `systemd-tmpfiles --create /etc/tmpfiles.d/command-pi5-pages.conf` and read back both settings under
`/sys/kernel/mm/transparent_hugepage/hugepages-<size>kB/enabled`.
The file digest is `3420516b2e364a1c5050b8b4bff82b8afc00ea41f90868b944286096f4269aa5`.

To revert this profile, verify the installed file matches that digest,
remove only that file and restore 2048 KiB to **inherit** then 64 KiB to
**never**. Verify both settings. Restart the workload to release any
allocations made under the previous policy.
