"""Record the immutable package inventory and compression/ELF identities of the mounted medium."""
import hashlib
import json
import struct
import sys
from pathlib import Path

root = Path(sys.argv[1])
def field(record, key):
    value = record.split("%" + key + "%\n", 1)
    return value[1].split("\n\n", 1)[0].splitlines() if len(value) == 2 else []

packages = []
for path in sorted((root / "var/lib/pacman/local").glob("*/desc")):
    record = path.read_text()
    packages.append({"name": field(record, "NAME")[0], "version": field(record, "VERSION")[0],
                     "architecture": field(record, "ARCH")[0], "licenses": field(record, "LICENSE")})
binary = {}
for name in ["usr/bin/Hyprland", "usr/bin/quickshell", "usr/bin/bwrap", "usr/bin/start-hyprland", "usr/bin/sway", "usr/bin/foot"]:
    p = root / name
    data = p.read_bytes()
    assert data[:6] == b"\x7fELF\x02\x01"
    machine = struct.unpack_from("<H", data, 18)[0]
    assert machine == 183
    binary[name] = {"ELF": "64-bit little endian AArch64", "machine": machine,
                    "sha256": hashlib.sha256(data).hexdigest()}
print(json.dumps({"package_count":len(packages), "elfs":binary, "packages":packages}, indent=2))
