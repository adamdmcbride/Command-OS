# Pi worker and streaming trials

The [unchanged benchmark](../../RESULTS-1221.md) measured three losses on
the physical board. Thread round trips took 8.2% longer, cold vector fill
38.4% longer and sequential reads 7.5% longer. Strided reads already won.
Do not replace the board comparison with any of the numbers below.

These are opt-in helpers under test. Neither the image nor the public
benchmark imports them. The new tests change one variable per comparison.
No scheduler settings, system page policy or reserved memory are changed.

## Workers

[handoff.rs](handoff.rs) keeps the normal blocking receive for unpaired
workers. A caller with a distinct worker on each of two available cores
can try receiving for up to 64 polls and a two microsecond time budget,
then park for the remainder of the same deadline. Preemption can lengthen
the observed interval. No request is retransmitted. The timed receive
still returns disconnection and timeout independently. The comparison
pins the same two child threads in both arms, checks their masks and
leaves the parent alone. Every trial performs 128 warmups and verifies
2,048 sequenced exchanges and replies. Count CPU time on both threads.

## Memory

[stream.hpp](stream.hpp) offers two independent operations. The first
requests writable pages in bulk for an owned, dense anonymous buffer.
It includes that call in cold-fill time. On refusal, leave the mapping
owned by the caller and use ordinary demand paging in applications.
The diagnostic refuses the trial instead of silently counting fallback
as success. The second processes 16 words per block and prefetches two cache lines ahead of a sequential
sum. Keep ordinary loads at the tail and on strided access. Both arms
check all written words and the exact sum. No read-only, file-backed,
sparse or device mapping is a candidate for bulk preparation.

## Build and verify

Use a fresh directory on the Linux ARM64 builder. Set SRC to this folder.
Leave the existing published workloads intact.

```bash
cp "$SRC"/{handoff.rs,summarize.rs,stream.hpp} .
cp "$SRC"/../../touch/{first_touch.cpp,summary.cpp} .
cp "$SRC"/../../../../../../pi5/kernel/board/r28/board-io/placement/placement.rs .
patch -p1 < "$SRC/pair.patch"
patch -p1 < "$SRC/stream.patch"
mv placement.rs pair.rs
mv first_touch.cpp work.cpp
mv summary.cpp read.cpp
for name in pair summarize; do
    rustc --edition=2021 -Dwarnings --test "$name.rs" -o tests && ./tests || exit 1
    extra=()
    if [ "$name" = pair ]; then extra=(-C overflow-checks=yes); fi
    rustc --edition=2021 -Dwarnings -O "${extra[@]}" -C strip=symbols "$name.rs" -o "$name" || exit 1
done
for name in work read; do
    g++ -std=c++20 -O3 -Wall -Wextra -Werror "$name.cpp" -o "$name" || exit 1
done
timeout 10 ./pair --bounded >pair.tsv && ./summarize <pair.tsv
for mode in populate prefetch; do
    timeout 10 ./work "--$mode" >"$mode.tsv" && ./read "--$mode" <"$mode.tsv" || exit 1
done
```

The handoff reader checks sequence, CPU identity, deadlines and sample
counts. The stream reader checks operation order, errors, major faults
and complete records. Require the warm-fill check to reject
`./work --reject-swap`, which exchanges two words without changing the
sum. Reject altered mode, missing footer or nonzero major faults.

Use the same input binaries for three fresh processes per comparison.
Keep the ordinary clocks and cooling, identical affinity, no GPU workload
and independent health checks. Reject differences in effective placement.
Review p50, p99, combined CPU cost, cold and warm fill, sequential and
strided reads separately. A change that saves wall time by monopolizing
a second core is unsuitable for general workers. Keep stock and Command
results from the original workload as the only platform comparison.

## M5 Linux ARM64, December 21

Two independent builds produced identical binaries. The t2 run on the
M5 used three launches of each client. Each column is the median of the
three per-process medians. Times are in ns and apply only to the guest.

| Metric | Ordinary | Opt-in |
|---|---:|---:|
| Paired round trip p50 | 12938.5 | 291.5 |
| Paired round trip p99 | 21751.0 | 17271.5 |
| Combined worker CPU per exchange | 7320.0 | 1785.3 |
| Sequential read, 16 MiB | 488805.5 | 172491.0 |
| Fresh fill including page preparation, 16 MiB | 666984.0 | 669150.5 |

Treat the queue result cautiously. The guest can pay high wake-up costs,
and the three brief-wait p99 medians ranged from 375 to 17668 ns. The
read variant changes both loop structure and prefetching. The absolute
numbers can reflect host cache residency. Neither is a Pi prediction.
Bulk preparation lost one run and barely changed the median. Both arms
incurred just eight minor faults in their median samples. Leave ordinary
allocation enabled. Qualify any change on the physical board separately.

The timeout, disconnection, delayed delivery, CPU selection, invalid
record, swapped-word, mismatched mode, missing footer and major-fault
checks passed. The host independently reproduced all nine t2 summaries
with the saved readers. Input binaries and raw results are covered by
the parent review manifest.
