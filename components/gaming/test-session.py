#!/usr/bin/env python3
"""Exercise the real session socket, Hyprland IPC and Steam lifecycle with disposable clients."""
import importlib.machinery
import json
import os
from pathlib import Path
import signal
import socket
import subprocess
import sys
import tempfile
import time

entry = Path(sys.argv[1] if len(sys.argv)>1 else "/usr/local/bin/command-os-session").resolve()
mod = importlib.machinery.SourceFileLoader("seat_controller", str(entry)).load_module()


def until(fn):
    end=time.monotonic()+8
    while time.monotonic()<end:
        value=fn()
        if value:
            return value
        time.sleep(.03)
    raise RuntimeError("Timed out waiting for test condition")


def cli(*args, check=True):
    return subprocess.run([entry,*args],text=True,capture_output=True,check=check,timeout=10)


def status():
    return json.loads(cli("status").stdout)


with tempfile.TemporaryDirectory() as tmp:
    runtime=Path(tmp)
    os.environ.update(XDG_RUNTIME_DIR=tmp,DISPLAY=":3",WAYLAND_DISPLAY="wayland-7",
                      HYPRLAND_INSTANCE_SIGNATURE="fixture",COMMAND_OS_FACTORY_STEAM="1")
    (runtime/"hypr/fixture").mkdir(parents=True)
    (runtime/"command-omarchy/X11-unix").mkdir(parents=True)
    (runtime/"command-omarchy/Xauthority").touch()
    os.environ["XAUTHORITY"]=str(runtime/"command-omarchy/Xauthority")
    hypr=runtime/"hypr-fixture"
    steam=runtime/"steam-fixture"
    hypr.write_text("""#!/usr/bin/env python3
import json,os,re,socket
from pathlib import Path
root=Path(os.environ['XDG_RUNTIME_DIR'])
workspace='3'
w=socket.socket(socket.AF_UNIX,socket.SOCK_STREAM); w.bind(str(root/'wayland-7')); w.listen()
s=socket.socket(socket.AF_UNIX,socket.SOCK_STREAM); s.bind(str(root/'hypr/fixture/.socket.sock')); s.listen()
(root/'desktop-starts').open('a').write(str(os.getpid())+'\\n')
while True:
    c,_=s.accept()
    with c:
        msg=c.recv(4096).decode()
        if msg=='j/activeworkspace':
            value=json.dumps({'id':int(workspace) if workspace.isdecimal() else -1337,'name':workspace.removeprefix('name:')})
        else:
            m=re.fullmatch(r'/dispatch hl\\.dsp\\.focus\\(\\{ workspace = ("[^"]+") \\}\\)',msg)
            if m:
                workspace=json.loads(m.group(1))
                (root/'workspace').write_text(workspace)
            value='ok' if m else 'unknown'
        c.sendall(value.encode())
""")
    steam.write_text("""#!/usr/bin/env python3
import json,os,sys,time
from pathlib import Path
root=Path(os.environ['XDG_RUNTIME_DIR']); args=sys.argv[1:]
with (root/'launches').open('a') as f:
    print(json.dumps({'args':args,'display':os.environ['DISPLAY'],'home':os.environ['HOME'],'pid':os.getpid()}),file=f)
if not any(arg.startswith('-') for arg in args): sys.exit(0)
while not (root/'client-exit').exists(): time.sleep(.03)
f=root/'client-exit'; code=int(f.read_text()); f.unlink(); sys.exit(code)
""")
    for p in (hypr,steam): p.chmod(0o700)
    folder=mod.session_dir()
    # Check real production argv construction separately from process simulation.
    args=mod.steam_command(folder,["-gamepadui"])
    assert str(runtime/"command-omarchy/X11-unix") in args and "/tmp/.X11-unix" in args
    assert args[-2:]==["/usr/local/bin/command-os-steam","-gamepadui"]
    def launches():
        p=runtime/"launches"
        return [json.loads(line) for line in p.read_text().splitlines()] if p.exists() else []
    pid=os.fork()
    if pid==0:
        mod.DESKTOP=str(hypr)
        mod.steam_command=lambda folder,args:[steam,*args]
        signal.signal(signal.SIGTERM,lambda *_:sys.exit(0))
        os._exit(mod.run("desktop",folder))
    try:
        until(lambda:(runtime/"desktop-starts").exists())
        assert not status()["display_ready"]
        other=cli("run","gaming",check=False)
        assert other.returncode and "already running" in other.stderr
        cli("switch","gaming")
        assert not launches()
        cli("ready")
        until(lambda:len(launches())==1)
        a=status()
        assert a["compositor_pid"]==int((runtime/"desktop-starts").read_text())
        assert a["steam_launcher_pid"]==launches()[0]["pid"] and a["display_ready"]
        assert launches()[0]["args"]==["-inhibitbootstrap","-nobootstrapperupdate","-gamepadui"]
        assert launches()[0]["display"]==":3" and launches()[0]["home"]==os.environ["HOME"]
        assert (runtime/"workspace").read_text()=="name:steam"
        cli("switch","desktop"); assert (runtime/"workspace").read_text()=="3"
        assert status()["steam_launcher_pid"]==a["steam_launcher_pid"]
        cli("launch","steam"); until(lambda:len(launches())==2)
        assert launches()[1]["args"]==["steam://close/bigpicture"]
        cli("launch","big-picture"); until(lambda:len(launches())==3)
        assert launches()[2]["args"]==["steam://open/bigpicture"]
        (runtime/"client-exit").write_text("42")
        until(lambda:len(launches())==4 and status()["steam_launcher_pid"]!=a["steam_launcher_pid"])
        assert status()["last_client_exit"]==42 and launches()[3]["args"][-1]=="-gamepadui"
        (runtime/"client-exit").write_text("0")
        until(lambda:status()["steam_launcher_pid"] is None)
        assert status()["requested_mode"]=="desktop" and (runtime/"workspace").read_text()=="3"
        cli("switch","steam"); until(lambda:len(launches())==5)
        assert launches()[4]["args"][-1]=="steam://open/main"
        assert status()["compositor_pid"]==a["compositor_pid"] and len((runtime/"desktop-starts").read_text().splitlines())==1
    finally:
        os.kill(pid,signal.SIGTERM); os.waitpid(pid,0)
    assert not (folder/mod.SOCKET_NAME).exists()
print("PASS: one compositor, deferred launch, real display IPC, both Steam modes, workspace return, update exit 42, clean Steam exit, repeated launch and seat cleanup")
