"""Adapt a verified, offline Steam Frame filesystem to the Pi's single writable root."""
import json
import os
from pathlib import Path
import re
import shutil
import subprocess
import sys

root = Path(sys.argv[1]).resolve()
if root == Path("/") or not root.is_mount() or os.geteuid() != 0:
    sys.exit("An offline mounted root is required")
vendor = (root / "usr/lib/os-release").read_text()
if 'BUILD_ID=20261201.6121205' not in vendor or 'ID=steamos' not in vendor:
    sys.exit("Expected the qualified Steam Frame build")
release = root / "etc/os-release"
branded = re.sub(r'^NAME=.*$', 'NAME="Command"', vendor, flags=re.MULTILINE)
branded = re.sub(r'^PRETTY_NAME=.*$', 'PRETTY_NAME="Command for Raspberry Pi 5 (SteamOS 0.5.11)"', branded, flags=re.MULTILINE)
# Atomic replacement keeps the vendor identity in /usr/lib even if /etc was linked.
temp = release.with_name("os-release.command")
temp.write_text(branded + '\nCOMMAND_VARIANT_ID=pi5\n')
temp.replace(release)
system = root / "etc/systemd/system"
units = root / "usr/lib/systemd/system"
# These hardware devices, U-Boot hooks, stock partitions and the VR seat are absent on Pi.
mask = set(p.name for pattern in ("deckard-*.service", "steamvr-*.service") for p in units.glob(pattern))
mask.update("""dsp_service.service setubootenv.service iris-driver-rebind.service
softapmanager.service etc.mount home.mount efi.mount esp.mount steamos-offload.target steamos-boot.service steamos-dump-info.service
atomupd.service rauc.service steamos-post-update.service holo-post-update-shutdown.service
steamos-cfs-debugfs-tunings.service steam-video-codec-setup.service gpu-trace.service
usb-gadget.target""".split())
for name in sorted(mask):
    if not (units / name).is_file():
        raise SystemExit(f"Unknown vendor unit {name}")
    override = system / name
    if override.exists() and not override.is_symlink():
        raise SystemExit(f"Unexpected local unit {name}")
    override.unlink(missing_ok=True)
    override.symlink_to("/dev/null")
subprocess.run(["systemctl", "--root", str(root), "set-default", "multi-user.target"], check=True)
(root / "etc/machine-id").write_text("")
(root / "etc/hostname").write_text("command-pi5\n")
doc = root / "usr/share/doc/command-os"
doc.mkdir(parents=True, exist_ok=True)
check = root / "usr/local/lib/command-os/verify-boot"
check.parent.mkdir(parents=True, exist_ok=True)
shutil.copyfile(Path(__file__).with_name("verify-boot.sh"), check)
check.chmod(0o755)
(doc / "pi-profile.json").write_text(json.dumps({
    "vendor_build": "20261201.6121205", "display_name": "Command", "board": "Raspberry Pi 5",
    "privately_built": True, "masked_vendor_units": sorted(mask),
    "root_layout": "single ext4 with home, etc, var and persist on root; FAT firmware",
    "update_path": "rebuild offline for Pi; Valve Frame update units are masked"
}, indent=2) + "\n")
print(f"Adapted {len(mask)} hardware and partition-specific units; retained upstream unit files")
