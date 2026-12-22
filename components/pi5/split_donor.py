"""Split the pinned Raspberry Pi OS disk into two private, mount-free image files."""

import argparse
import hashlib
import json
import lzma
import struct
from pathlib import Path

URL = "https://downloads.raspberrypi.com/raspios_lite_arm64/images/raspios_lite_arm64-2026-12-10/2026-12-10-raspios-trixie-arm64-lite.img.xz"
SHA256 = "0e3fef94294c589a1ef202f07f57edccaed405609b3e14b30527fa426aea62fb"


# All image-stage checks must run, including when the caller inherited PYTHONOPTIMIZE.
if not __debug__:
    raise RuntimeError("Run the image tools with Python checks enabled")


def digest(p):
    h = hashlib.sha256()
    with p.open("rb") as source:
        for b in iter(lambda: source.read(4 * 1024 * 1024), b""):
            h.update(b)
    return h.hexdigest()


def main():
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument("xz", type=Path)
    ap.add_argument("output", type=Path)
    a = ap.parse_args()
    if not a.xz.is_file() or digest(a.xz) != SHA256:
        raise SystemExit("Raspberry Pi donor image digest mismatch")
    a.output.mkdir(parents=True, exist_ok=True)
    with lzma.open(a.xz) as s:
        mbr = s.read(512)
        assert mbr[-2:] == b"\x55\xaa"
        offset = 512
        parts = []
        for index, name, typ in [(0, "boot.fat", 12), (1, "donor.ext4", 131)]:
            entry = 446 + 16 * index
            start, sectors = struct.unpack_from("<II", mbr, entry + 8)
            assert mbr[entry + 4] == typ and start * 512 >= offset
            s.read(start * 512 - offset)
            dest = a.output / name
            tmp = dest.with_suffix(".partial")
            if tmp.exists():
                raise RuntimeError(f"Existing partial image {tmp}")
            left = sectors * 512
            with tmp.open("xb") as f:
                while left:
                    b = s.read(min(8 * 1024 * 1024, left))
                    if not b:
                        raise EOFError
                    f.write(b)
                    left -= len(b)
            tmp.replace(dest)
            parts.append(
                dict(
                    name=name, start_sector=start, sectors=sectors, sha256=digest(dest)
                )
            )
            offset = (start + sectors) * 512
    report = {
        "url": URL,
        "sha256": SHA256,
        "disk_signature": hex(struct.unpack_from("<I", mbr, 440)[0]),
        "partitions": parts,
    }
    (a.output / "donor.json").write_text(json.dumps(report, indent=2) + "\n")
    print(json.dumps(report))


if __name__ == "__main__":
    main()
