# One Adaptive Graph on Command OS

Studio and Command Game use the live Vulkan device even when no kit file exists.
A qualified kit can narrow those choices for an exact device, driver and output.
The login shell, systemd user environment and private Mesa wrapper select
`share/command/mesa/caps.graph` under the same prefix as the Broadcom ICD.
Switching to another prefix clears the prior selection. Start a new process
after changing drivers or installing a record.

## Qualifying a kit

Build the probe with the target Vulkan headers and loader. Run it on the intended
device with the candidate ICD selected, in a private staging prefix. For example,
when qualifying a 1920 by 1080 output, use the following commands in a shell
with `prefix` set to the extracted private Mesa directory.

```sh
set -eu
c++ -std=c++20 -O2 -Wall -Wextra -Werror graph-caps.cpp -lvulkan -o graph-caps
VK_DRIVER_FILES="$prefix/share/vulkan/icd.d/broadcom_icd.aarch64.json"
export VK_DRIVER_FILES VK_ICD_FILENAMES="$VK_DRIVER_FILES"
./graph-caps 1920 1080 > candidate.graph
cat candidate.graph
```

Verify the mapped driver, output size and image quality against the kit's
qualification results. After review, stage the exact record in the offline
image under the matching prefix. Both Mesa package recipes also archive
this directory when present in the staged root.

```sh
install -d "$prefix/share/command/mesa"
install -m 0644 candidate.graph "$prefix/share/command/mesa/caps.graph"
```

Rebuilding an archive changes its hash. Retain the previous installer pins
until the new package passes release review. No driver or record is installed
by the probe. Removing the optional file restores live-only selection.

## Runtime contract

The probe requires one Mesa Vulkan 1.2 or newer device. The key combines the
raw adapter name, Vulkan driverName and driverInfo joined by a space, and
the output in pixels. The record describes a compute queue, sampled texture
limits and optimal RGBA16F storage, sampling and color attachment support.
It measures capabilities only. A physical device can support storage while
the active viewport uses a lean target with no storage usage.

The binding consumes only the [machine line](pi5/GRAPH_CAPS_FORMAT.md) up to
4096 bytes. Use the probe output directly. Keep lane measurements, failure
logs, experimental providers and approvals in separate files. A file with
additional lines or the wrong identity is ignored. No record can grant a
native handoff. Check `CommandDrawing.capabilities(size)` for the effective
tokens, `kit_filtered`, driver identity and `storage_passes`. Inspect the
actual per-frame decisions independently via `CommandDrawing.graph()`.
