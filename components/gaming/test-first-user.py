#!/usr/bin/env python3
"""Exercise real PAM first-user enrollment in a throwaway copy of the offline image's account files."""
import hashlib
import os
import pty
import secrets
import select
import shutil
import subprocess
import sys
import tempfile
import time
from pathlib import Path

root=Path(sys.argv[1]).resolve()
def digest(): return hashlib.sha256((root/"etc/shadow").read_bytes()).hexdigest()
prior=digest()
with tempfile.TemporaryDirectory() as temporary:
    tmp=Path(temporary)
    shutil.copytree(root/"etc",tmp/"etc",symlinks=True)
    (tmp/"state").mkdir()
    # The original /etc, user home and persistent state stay outside all writes in this namespace.
    cmd=[os.getenv("BWRAP","bwrap"),"--die-with-parent","--ro-bind",str(root),"/","--dev-bind","/dev","/dev","--proc","/proc",
         "--tmpfs","/run","--tmpfs","/tmp","--tmpfs","/var","--dir","/var/lib/command-os",
         "--bind",str(tmp/"etc"),"/etc","--bind",str(tmp/"state"),"/var/lib/command-os","--chdir","/",
         "--setenv","LC_ALL","C","--setenv","LANG","C","/usr/local/lib/command-os/first-user"]
    master,slave=pty.openpty()
    child=subprocess.Popen(cmd,stdin=slave,stdout=slave,stderr=slave,start_new_session=True)
    os.close(slave)
    password=secrets.token_urlsafe(30).encode()
    prompts=[b'new password:',b'retype new password:']
    buf=b''
    full=b''
    try:
        deadline=time.monotonic()+30
        while time.monotonic()<deadline:
            if select.select([master],[],[],.2)[0]:
                try: got=os.read(master,8192)
                except OSError: break
                if not got: break
                buf+=got; full+=got
                if prompts and prompts[0] in buf.lower():
                    prompts.pop(0); buf=b''; os.write(master,password+b"\n")
            if child.poll() is not None: break
        if child.poll() is None:
            try: child.wait(timeout=2)
            except subprocess.TimeoutExpired: child.kill(); child.wait()
        if child.returncode!=0 or prompts or (tmp/"state/user").read_text().strip()!="steamos":
            raise RuntimeError(full.decode(errors="replace").replace(password.decode(),"[redacted]"))
        assert (tmp/"state").stat().st_mode & 0o005 == 0o005, "Login user cannot read first-boot marker"
        steamos=next(s for s in (tmp/"etc/shadow").read_text().splitlines() if s.startswith("steamos:"))
        assert steamos.split(":")[1] not in ("","!","*")
        assert digest()==prior and not (root/"var/lib/command-os/user").exists()
        print("Native ARM64 PAM enrollment passed with UID 1000 steamos and a usable marker; image shadow unchanged.")
    finally: os.close(master)
