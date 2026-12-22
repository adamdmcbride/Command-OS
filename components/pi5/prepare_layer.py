"""Assemble a Pi 5 FAT boot volume and kernel module overlay from the pinned donor."""

import argparse
import gzip
import hashlib
import json
import lzma
import os
import re
import struct
import subprocess
import tempfile
from pathlib import Path

from split_donor import SHA256, digest

RELEASE = "6.18.65+rpt-rpi-v8"
BOARD_DTBS = ("bcm2712-rpi-5-b.dtb", "bcm2712-d-rpi-5-b.dtb", "bcm2712d0-rpi-5-b.dtb")
MODULE_BASE = Path("usr/lib/modules") / RELEASE
FAT_BYTES = 256 * 1024 * 1024
FAT_START = 8192
DEFAULT_ID = 0x434D4435


def run(args, env=None):
    result = subprocess.run(
        [str(x) for x in args], env=env, stdout=subprocess.PIPE, stderr=subprocess.PIPE
    )
    if result.returncode:
        raise RuntimeError(result.stderr.decode(errors="replace")[-1200:])
    return result.stdout


def unpack_prop(data, wanted):
    magic, _, st, strings, _, _, _, _, _, stsize = struct.unpack_from(">10I", data)
    assert magic == 0xD00DFEED
    pos = st
    level = 0
    while pos < st + stsize:
        token = struct.unpack_from(">I", data, pos)[0]
        pos += 4
        if token == 1:
            pos = (data.index(b"\x00", pos) + 4) & ~3
            level += 1
        elif token == 2:
            level -= 1
        elif token == 3:
            size, idx = struct.unpack_from(">II", data, pos)
            pos += 8
            key = data[strings + idx : data.index(0, strings + idx)].decode()
            if level == 1 and key == wanted:
                return data[pos : pos + size].rstrip(b"\0").decode().split("\0")
            pos = (pos + size + 3) & ~3
        elif token == 4:
            continue
        elif token == 9:
            break
        else:
            raise ValueError(token)
    return []


def tree_manifest(folder):
    found = {}
    for path in sorted(folder.rglob("*")):
        key = path.relative_to(folder).as_posix()
        if path.is_symlink():
            found[key] = {"link": os.readlink(path)}
        elif path.is_file():
            found[key] = {"size": path.stat().st_size, "sha256": digest(path)}
    return found


def main():
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument("donor", type=Path)
    ap.add_argument("output", type=Path)
    ap.add_argument("--disk-id", default=f"{DEFAULT_ID:08x}")
    a = ap.parse_args()
    if os.environ.get("COMMAND_OS_E2FS_LIB"):
        os.environ["DYLD_LIBRARY_PATH"] = os.environ["COMMAND_OS_E2FS_LIB"]

    if not re.fullmatch("[0-9a-f]{8}", a.disk_id):
        raise ValueError("disk-id must be eight lower-case hexadecimal digits")
    if not a.output.parent.is_dir() or a.output.exists():
        raise ValueError("Choose a new output directory")
    meta = json.loads((a.donor / "donor.json").read_text())
    assert meta["sha256"] == SHA256
    for item in meta["partitions"]:
        assert digest(a.donor / item["name"]) == item["sha256"]
    out = a.output.resolve()
    out.mkdir()
    boot = out / "fat-files"
    boot.mkdir()
    overlay = out / "root-overlay"
    overlay.mkdir()
    docs = overlay / "usr/share/doc/command-os-pi5"
    docs.mkdir(parents=True)
    fat = a.donor / "boot.fat"
    donor = a.donor / "donor.ext4"

    def debug(cmd):
        result = subprocess.run(["debugfs", "-R", cmd, str(donor)], capture_output=True)
        err = result.stderr.decode(errors="replace").splitlines()
        if cmd.startswith("rdump "):
            err = [
                line
                for line in err
                if not line.startswith(
                    (
                        "rdump: Operation not permitted while changing ownership of ",
                        "dump_file: Operation not permitted while changing ownership of ",
                    )
                )
            ]
        if result.returncode or any(
            line and not line.startswith("debugfs ") for line in err
        ):
            raise RuntimeError((cmd, err[-5:]))
        return result.stdout

    def fatcopy(name):
        path = boot / name
        path.parent.mkdir(parents=True, exist_ok=True)
        run(["mcopy", "-i", fat, "::/" + name, path])

    for name in [
        "kernel8.img",
        *BOARD_DTBS,
        "LICENCE.broadcom",
    ]:
        fatcopy(name)
    # The firmware loads board-stepping overlays before any dtoverlay= directives.
    run(["mcopy", "-s", "-i", fat, "::/overlays", boot])
    for name in ("README", "overlay_map.dtb", "bcm2712d0.dtbo", "vc4-kms-v3d-pi5.dtbo"):
        assert (boot / "overlays" / name).stat().st_size > 0, name
    # The four normal stage-1 storage drivers are built in. Jump directly into the Valve root.
    (boot / "config.txt").write_text(
        "[all]\narm_64bit=1\nkernel=kernel8.img\nauto_initramfs=0\ndtoverlay=vc4-kms-v3d-pi5\nmax_framebuffers=2\ndisable_fw_kms_setup=1\ndtparam=audio=on\n"
    )
    root_opt = f"root=PARTUUID={a.disk_id}-02"
    (boot / "cmdline.txt").write_text(
        f"console=serial0,115200 console=tty1 {root_opt} rootfstype=ext4 rootwait rw init=/usr/lib/systemd/systemd\n"
    )
    kernel = gzip.decompress((boot / "kernel8.img").read_bytes())
    assert kernel[56:60] == b"ARM\x64"
    assert re.search(rb"Linux version " + re.escape(RELEASE.encode()) + rb"\s", kernel)
    config = debug("cat /boot/config-" + RELEASE)
    required = [
        "ARM64_4K_PAGES",
        "MSDOS_PARTITION",
        "EFI_PARTITION",
        "EXT4_FS",
        "DEVTMPFS",
        "MMC_BLOCK",
        "MMC_SDHCI",
        "MMC_SDHCI_BRCMSTB",
        "PCIE_BRCMSTB",
        "BLK_DEV_NVME",
        "PINCTRL_RP1",
    ]
    for name in required:
        assert f"CONFIG_{name}=y\n".encode() in config, name
    (docs / "kernel.config").write_bytes(config)
    for name in BOARD_DTBS:
        compat = unpack_prop((boot / name).read_bytes(), "compatible")
        assert any(
            x in compat for x in ("raspberrypi,5-model-b", "raspberrypi,5-model-b-d0")
        ) and any(x in compat for x in ("brcm,bcm2712", "brcm,bcm2712-d0")), (
            name,
            compat,
        )
    # Compare the selected boot kernel to its installed kernel package, not merely a matching filename.
    with tempfile.TemporaryDirectory(dir=out) as scratch:
        other = Path(scratch) / "packaged.img"
        debug(f'dump /boot/vmlinuz-{RELEASE} "{other}"')
        assert digest(other) == digest(boot / "kernel8.img")
    (overlay / MODULE_BASE.parent).mkdir(parents=True)
    debug(f'rdump /{MODULE_BASE.as_posix()} "{overlay / MODULE_BASE.parent}"')
    # Retain the firmware selected for the board and recursively materialize its package's symlink targets.
    board_fw = [
        "brcm/BCM4345C0.raspberrypi,5-model-b.hcd",
        "brcm/brcmfmac43455-sdio.raspberrypi,5-model-b.bin",
        "brcm/brcmfmac43455-sdio.raspberrypi,5-model-b.clm_blob",
        "brcm/brcmfmac43455-sdio.raspberrypi,5-model-b.txt",
        "brcm/brcmfmac43455-sdio.bin",
        "brcm/brcmfmac43455-sdio.clm_blob",
        "brcm/brcmfmac43455-sdio.txt",
    ]
    # Debian selects some radio images through /etc/alternatives. Resolve those
    # in the donor and give the new distro the precise bytes under the Linux request name.
    firmware_sources = {}
    board_fw.append("brcm/BCM4345C0.hcd")
    for name in board_fw:
        target = overlay / "usr/lib/firmware" / name
        target.parent.mkdir(parents=True, exist_ok=True)
        remote = "/usr/lib/firmware/" + name
        chain = []
        while remote not in chain and len(chain) < 12:
            chain.append(remote)
            stat = debug(f'stat "{remote}"').decode()
            if "Type: regular" in stat:
                debug(f'dump "{remote}" "{target}"')
                break
            assert "Type: symlink" in stat, (name, remote)
            link = re.search(r'Fast link dest: "([^"]+)"', stat).group(1)
            remote = os.path.normpath(os.path.join(os.path.dirname(remote), link))
            if remote.startswith("/lib/firmware/"):
                remote = "/usr" + remote
            if not remote.startswith(("/usr/lib/firmware/", "/etc/alternatives/")):
                raise ValueError(remote)
        else:
            raise ValueError(chain)
        firmware_sources[name] = chain
    for package in [
        "bluez-firmware",
        "raspi-firmware",
        "firmware-brcm80211",
        "linux-base-" + RELEASE,
    ]:
        dest = docs / (package + "-copyright")
        debug(f'dump /usr/share/doc/{package}/copyright "{dest}"')
    (docs / "pi-gen-version").write_bytes(run(["mtype", "-i", fat, "::/issue.txt"]))
    status = debug("cat /var/lib/dpkg/status").decode()
    packages = {}
    for para in status.split("\n\n"):
        fields = dict(re.findall(r"^(Package|Version|Source): (.+)$", para, re.M))
        if fields.get("Package", "") in [
            "raspi-firmware",
            "bluez-firmware",
            "firmware-brcm80211",
            "linux-image-" + RELEASE,
        ]:
            packages[fields["Package"]] = fields
    assert len(packages) == 4, packages
    module_base = overlay / MODULE_BASE
    deps = (module_base / "modules.dep").read_text().splitlines()
    for row in deps:
        key, _, others = row.partition(":")
        for relative in [key, *others.split()]:
            assert (module_base / relative).is_file(), relative
    module_checks = {}
    for name in ["v3d", "vc4", "brcmfmac", "hci_uart"]:
        path = next(module_base.rglob(name + ".ko.xz"))
        module = lzma.decompress(path.read_bytes())
        assert (
            module[:4] == b"\x7fELF" and struct.unpack_from("<H", module, 18)[0] == 183
        )
        ver = re.search(rb"vermagic=([^\0]+)", module).group(1).decode()
        assert ver.split()[0] == RELEASE
        module_checks[name] = {"path": str(path.relative_to(overlay)), "vermagic": ver}
    image = out / "boot.fat"
    with image.open("xb") as f:
        f.truncate(FAT_BYTES)
    # mformat takes an eight-digit hexadecimal serial. Pin the FAT directory timestamps, too.
    os.environ["SOURCE_DATE_EPOCH"] = "1796860800"
    os.environ["TZ"] = "UTC"
    run(["mformat", "-i", image, "-F", "-v", "CMDBOOT", "-N", a.disk_id, "::"])
    run(["mmd", "-i", image, "::/overlays"])
    for path in sorted(boot.rglob("*")):
        if path.is_file():
            run(["mcopy", "-i", image, path, "::/" + path.relative_to(boot).as_posix()])
    fs = tree_manifest(boot)
    for name, v in fs.items():
        value = run(["mtype", "-i", image, "::/" + name])
        assert hashlib.sha256(value).hexdigest() == v["sha256"], name
    om = tree_manifest(overlay)
    (out / "overlay-manifest.json").write_text(
        json.dumps(om, sort_keys=True, indent=2) + "\n"
    )
    result = {
        "donor": meta,
        "disk_id": a.disk_id,
        "fat_start_lba": FAT_START,
        "fat_bytes": FAT_BYTES,
        "fat_sha256": digest(image),
        "kernel": RELEASE,
        "kernel_page_size": 4096,
        "built_in": required,
        "modules": module_checks,
        "packages": packages,
        "root_parameter": root_opt,
        "fat_files": fs,
        "overlay_files": len(om),
        "overlay_bytes": sum(v.get("size", 0) for v in om.values()),
        "modules_dep_entries": len(deps),
        "overlay_manifest_sha256": digest(out / "overlay-manifest.json"),
        "firmware_sources": firmware_sources,
    }
    (out / "layer.json").write_text(json.dumps(result, indent=2) + "\n")
    print(
        f"Pi boot layer: {len(fs)} FAT files, {len(om)} overlay objects, kernel {RELEASE}"
    )


if __name__ == "__main__":
    main()
