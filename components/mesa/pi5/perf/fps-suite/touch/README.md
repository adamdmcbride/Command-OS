# First writes versus memory bandwidth

The [Pi comparison](../RESULTS-1221.md) times creation of a Rust vector
containing consecutive integers. This includes allocation, page faults
and initialization. The installed system took 4.349 ms for 16 MiB versus
3.143 ms on Raspberry Pi OS. Repeated reads of those pages measure
something different. Neither run isolated the cost of faulting in pages.

This Linux diagnostic allocates and frees one anonymous mapping at a time.
It touches a 2 MiB aligned, 16 MiB subrange of an 18 MiB mapping. A new
mapping starts each round. A uses the default kernel policy. B asks for
MADV_NOHUGEPAGE only on the subrange. No host-wide settings change.
Each of two ABBA blocks balances read order across its arms.

The same function writes consecutive integers twice with different
starting values. The first write must incur a minor fault. The checker
verifies every word outside both timed intervals. Two more intervals
record sequential and strided reads, each with an exact sum. Major
faults, an unsupported advice call and incomplete records fail the test.
Use the context-switch counts to review noise.

## Build and review

On Linux ARM64, under the operator's resource controls, use

```sh
g++ -std=c++20 -O3 -Wall -Wextra -Werror first_touch.cpp -o touch
g++ -std=c++17 -O2 -Wall -Wextra -Werror summary.cpp -o summary
timeout 10 ./touch --bounded >control && ./summary <control
```

The negative control `./touch --reject-swap` must stop at warm fill
after swapping two entries that preserve the sum. Unknown arguments
must also stop before reporting a pass. The summary requires the
entire stream, including all 32 phase records and a final pass.

M5 private Linux ARM64 guest work/touch21.rX8f3kwt/t1 passed including
both failures. SHA-256 for the binary was
`b560ff208410d18aad96105a8a39ea4a0ab86595cea560c9670da2499ec795ec`.
Input log digest `d381f4167d25e29b70e0d8da024eec8e3b1dadba3354b6ff450980984139291f`.
The Mac reader rejected omitted header or end marker, major faults,
wrong order, negative context switches and repeated round numbers.
Guest default first writes took 704075 ns median with eight minor
faults, versus 2509727.5 ns and 4096 faults for B. Repeat writes took
504959 and 516004.5 ns respectively. Page size was 4096 bytes. Fault
counts alone cannot establish a particular folio size.

Keep this diagnostic separate from bounded.rs and its historical scores.
No Pi result exists yet. For a later paired run, use the original CPU
affinity and priority on each system, the same binary, fresh mapping
per arm, normal thermal observation and no concurrent GPU or disk
benchmarks. Do not infer a policy change from guest timings.
