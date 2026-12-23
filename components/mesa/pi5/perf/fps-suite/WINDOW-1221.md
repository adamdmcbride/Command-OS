# Pi 5 window kit, 21 December 2026

This profile supersedes the earlier Studio-sized example for the independent
[**vkmark**](https://github.com/vkmark/vkmark) and
[**glmark2-es2**](https://github.com/glmark2/glmark2) tests. Each process
uses a fresh home, no Mesa shader disk cache, CPUs 0 and 1, nice 15 and an
identical 1920×1080 five-second scene list. For the platform comparison use
stock labwc and XWayland on Pi OS and private borderless Gamescope
`2ad622fe` on CPU 3 on Command OS. The latter uses automatic composition
and no frame limiter. Neither client includes Adaptive Graph. The separate
Studio demo uses graph off on stock and throughput on Command.

## Build and verify offline

Use Linux ARM64 in the M5 r27 guest, with rustc 1.85.1 and the private
operator input `pi-updates/gsinstalled01/body.in`. All paths in the example
are relative to a private copy. The generator writes review text only.

```sh
set -eu
for tool in matrix window; do
    rustc --edition=2021 -Dwarnings --test "$tool.rs" -o tests
    ./tests
    rustc --edition=2021 -Dwarnings -O -C strip=symbols "$tool.rs" -o "$tool"
done
rustc --edition=2021 -Dwarnings command.rs -o review
for api in vk es; do
    ./matrix window-argv "$api" /suite | cmp "$api.argv" -
    ./review "$api" body.in > "$api.in"
    bash -n "$api.in"
    awk '/^cat > .*INSIDE/{copy=1;next}/^INSIDE$/{copy=0}copy' "$api.in" >inside
    test -s inside
    bash -n inside
done
```

The M5 package is `pi-kernel-r27/fpssuite.xAEp2y0Y/window-suite` under
command-build. It contains 179 hashed inputs. The operator archive contains
`window` and this directory as `fps`, with no system libraries. Use the
original pinned tar stream. Repacking with different metadata changes its
identity. The launcher rejects different kernels, ownership, permissions,
affinity, nice values, display routes, file membership and asset digests.
The supervisor separately checks provider mappings, cooling, process
ownership, boot, runtime and cleanup.

| Item | SHA-256 |
|---|---|
| window.sha | 8b7bb5f53bb1af622a1b73e0b6eacbed7ebb3835521fafca37a5f8e1761e283a |
| window | b58268a77c19c0a2da29ab034f744e13d1c3f79ad8a5c32642252638eeace575 |
| kit.tar, 14,678,528 bytes | 65e93b8241d4f6b07c89c9a5b4872642b9cec3a1f39eff0ec8939aab661dace5 |
| vk.in | ccaac4b00b2d7559d1e143c08401282bb235aa988613b5e4f5250edd3fd9b6f6 |
| es.in | be2509c39abc69a97fc5ecd40f1cc5a53f946ce0076d003cbf830266ccb61ec3 |

The Command templates require fresh session and inode observations. The
recovery inode refers to prior-de4ef02374f7. Independently verify the
rollback link prior-8bb810b789f5 points to mesa-next-3341efa89e14. Require
the corrected driver and manifest hashes pinned by the generator. Give the
owner the exact Gamescope stream followed by the pinned kit, with separate
limits of 100 s Vulkan and 135 s ES. No boot or selection action is included.

## Read the measurements

Use extracted client stdout after the operator verifies the full run,
including the external evidence in [GAMESCOPE.md](GAMESCOPE.md). Keep
the output and driver maps from each process together. Never infer route
or driver selection from client stdout alone.

```sh
./matrix check vk stock afvkstock03/stock.log
./matrix check es stock afesstock01/stock.log
./matrix check vk command C1/command.log
./matrix check es command E1/command.log
./matrix compare-pinned vk ae91034339d36b0767bf34b834aeafa0 fd4802aac834d7f0876b8607e48f6479 \
    afvkstock03/stock.log afvkstock04/stock.log afvkstock05/stock.log \
    C1/command.log C2/command.log C3/command.log
./matrix compare es afesstock01/stock.log afesstock02/stock.log afesstock03/stock.log \
    E1/command.log E2/command.log E3/command.log
```

The historical unpinned Vulkan comparison is specific to 3341efa8.
`single` takes one stock log and one Command log for triage only.
Use the actual three independent processes in order for medians. Mark any
first run without a discarded pass. Stock ES reports 3.1 and Command ES 3.2.
Compare the common ES scenes with identical surface formats. Record any
difference as a mismatch. Results measure client throughput. Actual monitor
flips, input latency and the driver-only contribution remain unmeasured.

## Launcher corrections

The generated templates above are revision 3. The physical logs retain the
operator's separately pinned edits and session values. Keep those for replay.
The first Command Vulkan attempt stopped before rendering when the standalone
XCB module could not resolve three functions supplied by vkmark at runtime.
The second stopped when the generator dropped blank lines in the embedded
idle helper. Neither attempt contributes a score.

The revised generator checks the XCB imports against the host's dynamic
function exports, omits that module check for ES, and preserves the original
idle source including blank lines. M5 Linux ARM64 run `fps-window-1221/gen3`
replayed the physical plugin diagnostics with the exact vkmark binary and
rejected an extra unresolved function on both generated branches when run
through the Vulkan check. Both restored the helper SHA-256
`6d2c5fe803c98c2e66fd1197dc047a5376e22073b07c89e70351c49a3a9ed76b`.
The first accepted run was afvkcmd03.
