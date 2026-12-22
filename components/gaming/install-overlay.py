#!/usr/bin/env python3
"""Install Command OS session files into an offline SteamOS image tree."""
import argparse
import hashlib
import subprocess
import runpy
import json
import os
from pathlib import Path
import shutil
import tempfile

HERE=Path(__file__).resolve().parent

def rooted(root, path):
    target=root/path
    if not target.parent.resolve().is_relative_to(root):
        raise RuntimeError(f"Offline path escapes the image: {path}")
    return target

def main():
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument("root",type=Path)
    parser.add_argument("--report", type=Path)
    parser.add_argument("--gpu-archive", type=Path, help="The verified Pi GPU runtime archive")
    parser.add_argument("--backend", choices=("pi-gles","gamescope"), default="pi-gles")
    args=parser.parse_args()
    root=args.root.resolve(strict=True)
    if root==Path("/") or not ((root/"usr/lib/os-release").is_file() or (root/"etc/os-release").is_file()):
        parser.error("An extracted, offline operating-system root is required.")
    with tempfile.TemporaryDirectory() as build:
        check=Path(build)/"command-steam-check"
        subprocess.run([os.environ.get("CXX","g++"),"-std=c++20","-static","-O2","-s",
                        HERE/"runtime/steam-check.cpp","-o",check],check=True)
        with check.open("rb") as binary:
            if binary.read(20)[18:]!=b"\xb7\x00": raise RuntimeError("ARM64 compiler required")
        dest=rooted(root,Path("usr/local/bin/command-steam-check"))
        dest.parent.mkdir(parents=True,exist_ok=True)
        if dest.is_symlink(): raise RuntimeError("Refusing symlink destination")
        shutil.copy2(check,dest)
        dest.chmod(0o755)
    for source in (HERE/"overlay").rglob("*"):
        if source.is_dir(): continue
        target=rooted(root,source.relative_to(HERE/"overlay"))
        target.parent.mkdir(parents=True,exist_ok=True)
        if target.is_symlink(): raise RuntimeError(f"Refusing symlink destination {target}")
        shutil.copy2(source,target)
    if args.gpu_archive:
        recorded = (HERE/"pi-gpu/runtime.sha256").read_text().split()[0]
        with args.gpu_archive.open("rb") as stream:
            digest=hashlib.sha256()
            for part in iter(lambda:stream.read(1<<20), b""): digest.update(part)
        if digest.hexdigest()!=recorded: raise RuntimeError("Pi GPU runtime archive hash did not match")
        target=rooted(root,Path("opt/command-os/pi-gpu"))
        target.mkdir(parents=True,exist_ok=True)
        subprocess.run(["tar","-xf",str(args.gpu_archive.resolve()),"-C",str(target)],check=True)
    if args.backend=="pi-gles" and not (root/"opt/command-os/pi-gpu/usr/bin/cage").is_file():
        raise RuntimeError("Supply the Pi GPU runtime for the pi-gles session")
    if args.backend=="pi-gles": runpy.run_path(str(HERE/"prepare-client-drivers.py"))["install"](root)
    config=rooted(root, Path("etc/command-os/gaming-backend"))
    config.parent.mkdir(parents=True,exist_ok=True)
    config.write_text(args.backend+"\n")
    wants=rooted(root,Path("etc/systemd/system/getty.target.wants/getty@tty1.service"))
    wants.parent.mkdir(parents=True,exist_ok=True)
    if not os.path.lexists(wants): wants.symlink_to("/usr/lib/systemd/system/getty@.service")
    accounts=(root/"etc/passwd").read_text().splitlines() if (root/"etc/passwd").is_file() else []
    account=next((r.split(":")[0] for r in accounts if r.split(":")[2:3]==["1000"]),None)
    result={"uid_1000":account,"first_login":"/dev/tty1","requires_tty_password":True,"session":"Command OS Omarchy",
            "backend":args.backend,"gaming_executable":"/usr/bin/steam","desktop_executable":"/usr/bin/command-omarchy-session"}
    if args.report: args.report.write_text(json.dumps(result,indent=2)+"\n")
    print(json.dumps(result))

if __name__=="__main__": main()
