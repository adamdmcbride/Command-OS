"""Install only the verified Pi hardware layer into an offline, populated Linux root tree."""

import argparse
import json
import os
import re
import shutil
import stat
import tempfile
from pathlib import Path

from split_donor import digest


def below(root, relative):
    path = root / relative
    if root != path.parent.resolve() and root not in path.parent.resolve().parents:
        raise ValueError(f"Path escapes the offline root: {relative}")
    return path


def fstab_for_pi(old, disk_id):
    out = [
        f"PARTUUID={disk_id}-02 / ext4 defaults 0 1",
        f"PARTUUID={disk_id}-01 /boot/firmware vfat defaults,fmask=0022,dmask=0022 0 2",
    ]
    replaced = []
    for line in old.splitlines():
        content = line.partition("#")[0].strip()
        if not content:
            continue
        fields = content.split()
        if len(fields) < 4:
            raise ValueError(f"Malformed fstab line: {line}")
        source, mount, typ, options = fields[:4]
        logical = source.startswith(
            ("PARTUUID=", "PARTLABEL=", "UUID=", "LABEL=", "/dev/")
        )
        # The two-partition layout stores /home, /var and Valve’s /persist within the populated root.
        if mount in ("/", "/boot", "/esp", "/efi", "/boot/efi", "/boot/firmware") or (
            logical and mount in ("/var", "/home", "/persist")
        ):
            replaced.append(line)
        elif logical:
            raise ValueError(
                f"An additional volume is required by the source fstab: {line}"
            )
        else:
            out.append(line)
    return "\n".join(out) + "\n", replaced


def main():
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument("layer", type=Path)
    ap.add_argument("root", type=Path)
    ap.add_argument(
        "--hardware-test-root",
        action="store_true",
        help="Allow a non-Valve root for a separately identified integration fixture",
    )
    a = ap.parse_args()
    root = a.root.resolve()
    if os.uname().sysname != "Linux" or os.geteuid() != 0:
        raise SystemExit("Run in an offline Linux builder as root")
    if root == Path("/") or len(root.parts) < 3 or not root.is_dir():
        raise ValueError(
            "Choose a populated offline root, away from running system directories"
        )
    info = json.loads((a.layer / "layer.json").read_text())
    assert digest(a.layer / "overlay-manifest.json") == info["overlay_manifest_sha256"]
    expected = json.loads((a.layer / "overlay-manifest.json").read_text())
    overlay = a.layer / "root-overlay"
    osrel = below(root, "usr/lib/os-release").read_text()
    if not a.hardware_test_root and not re.search(
        r'^ID=["\']?steamos["\']?$', osrel, re.M
    ):
        raise ValueError("A SteamOS root is required")
    init = below(root, "usr/lib/systemd/systemd")
    with init.open("rb") as file:
        elf = file.read(20)
    assert elf[:6] == b"\x7fELF\x02\x01" and elf[18:20] == b"\xb7\0", (
        "Linux init must be little-endian AArch64"
    )
    fstab = below(root, "etc/fstab")
    if fstab.is_symlink():
        raise ValueError(
            "Resolve the OS-specific /etc/fstab symlink within the staged Linux tree before assembly"
        )
    old = fstab.read_text() if fstab.is_file() else ""
    fresh, replaced = fstab_for_pi(old, info["disk_id"])
    # Verify every source entry before making any changes to the staged root.
    for name, item in expected.items():
        src = overlay / name
        if "link" in item:
            assert src.is_symlink() and os.readlink(src) == item["link"], name
        else:
            assert digest(src) == item["sha256"], name
    backup = below(root, "usr/share/doc/command-os-pi5/original-fstab")
    backup.parent.mkdir(parents=True, exist_ok=True)
    if not backup.exists():
        backup.write_text(old)
    for name, item in expected.items():
        src = overlay / name
        dest = below(root, name)
        dest.parent.mkdir(exist_ok=True, parents=True)
        if dest.is_dir() and not dest.is_symlink():
            raise ValueError(f"Destination is a directory: {dest}")
        # Atomic per-file replacement also keeps Valve's existing hard links intact.
        with tempfile.TemporaryDirectory(dir=dest.parent) as td:
            tmp = Path(td) / "new"
            if "link" in item:
                tmp.symlink_to(item["link"])
            else:
                shutil.copyfile(src, tmp)
                tmp.chmod(stat.S_IMODE(src.stat().st_mode))
            os.chown(tmp, 0, 0, follow_symlinks=False)
            tmp.replace(dest)
    for directory in ("boot/firmware", "var", "home", "persist"):
        below(root, directory).mkdir(parents=True, exist_ok=True)
    for name, item in expected.items():
        installed = below(root, name)
        if "link" in item:
            assert installed.is_symlink() and os.readlink(installed) == item["link"], (
                name
            )
        else:
            assert installed.is_file() and digest(installed) == item["sha256"], name
    fstab.write_text(fresh)
    record = {
        "root_os_release": osrel,
        "kernel": info["kernel"],
        "disk_id": info["disk_id"],
        "overlay_manifest_sha256": info["overlay_manifest_sha256"],
        "fstab_entries_replaced": replaced,
        "verified_overlay_objects": len(expected),
    }
    below(root, "usr/share/doc/command-os-pi5/install.json").write_text(
        json.dumps(record, indent=2) + "\n"
    )
    print("Installed", len(expected), "Pi hardware files and symlinks into", root)


if __name__ == "__main__":
    main()
