# Pi 5 Vulkan readback transport

This optional C++17 check runs on the observer, after capture and decoding.
It does not access a device, launch the test or change a driver. Keep this
directory separate from the sealed client and its source manifest.

Pass the entire original observer stdout, the three independently decoded
files and the pinned reference for the selected arm. For example, using
a new scratch directory with paths supplied by the operator,

```sh
c++ -std=c++17 -Wall -Wextra -Werror -O2 channels.cpp -o channels
./channels rt observer.log out err words.bin "$RT_REFERENCE"
```

Use `host` and `"$HOST_REFERENCE"` for host imports. The original log
must fit in 4 MiB and contain exactly three consecutive CHANNEL lines
in the order out, err, words.bin. The verifier independently re-encodes
each file as canonical unwrapped Base64 and compares the complete lines.
It checks the words against the reference in full. Verify reference
provenance independently using the hashes in [the client report](../README.md).
The executable cannot establish that input came from a GPU. Retain both
external inventories, timing, file identity, hardware activity, reset,
thermal, failure and cleanup checks and the arm-specific receipt and reader.

| File | Raw bytes | Base64 characters |
| --- | ---: | ---: |
| out or err | 1–32,767, LF terminated | ≤43,692 |
| rt words.bin | 7,680 | 10,240 |
| host words.bin | 655,360 | 873,816 |

Bound the binary **separately** at all stages, including the transport
and final inventory. The former texel size of 11,520 and blanket 32 KiB
limit cannot validate both arms. Avoid passing the encoded line through
an external command's arguments. Use a stream for long records.

## Offline controls

Use absolute paths for the two independently generated reference files.
The test uses the host's base64 utility, requires an empty current directory
for each arm and writes only local synthetic fixtures.

```sh
set -eu
c++ -std=c++17 -Wall -Wextra -Werror -O2 cases.cpp -o cases
mkdir check-rt check-host
(cd check-rt && ../cases ../channels rt "$RT_REFERENCE")
(cd check-host && ../cases ../channels host "$HOST_REFERENCE")
```

The positive controls cover short text and a 32,767-byte stdout. The
negative controls include reordered, duplicated, missing, wrapped and
damaged records, an out-of-bounds stream, and a different readback with
a matching transport but a mismatched reference. The host case also checks
32 KiB truncation and noncanonical padding bits.

The M5 offline run in binary1219.pHGnNBwD/channelproof.7ZmuCu7j passed
both positive checks per arm and rejected 14 ray and 16 host corruptions.
The eight-record results.sha digest was
`c67f26a0cdbeee49eea45fc315e1c95c9bbd3c58809e42d1496febb5085d8e3e`.
All inputs were synthetic text and pinned CPU output. This run gives
no evidence of Pi execution.
