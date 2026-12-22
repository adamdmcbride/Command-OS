#!/usr/bin/env python3
"""A virtual gamepad through Linux uinput, standard library only (no evdev module).

  virtual-pad.py serve       create the pad, then read commands from stdin:
                               press A|B|LB|RB [ms]   tap one button
                               unplug                 destroy the device
                               plug                   create it again (new event node)
                               quit                   destroy and exit
                             Each command answers one line: "ok ..." or "error ...".
  virtual-pad.py --self-test check the ioctl numbers, struct layouts and event
                             encoding without a device (runs on macOS too).

The device disappears when this process exits, however it exits: the kernel destroys
a uinput device when its file descriptor closes.
"""
import glob
import os
import struct
import sys
import time

# <linux/input-event-codes.h>
EV_SYN, EV_KEY, EV_ABS = 0x00, 0x01, 0x03
SYN_REPORT = 0
BUTTONS = {
    "A": 0x130,       # BTN_SOUTH
    "B": 0x131,       # BTN_EAST
    "X": 0x133,       # BTN_NORTH (xpad's X)
    "Y": 0x134,       # BTN_WEST  (xpad's Y)
    "LB": 0x136,      # BTN_TL
    "RB": 0x137,      # BTN_TR
    "BACK": 0x13A,    # BTN_SELECT
    "START": 0x13B,   # BTN_START
    "GUIDE": 0x13C,   # BTN_MODE
    "LS": 0x13D,      # BTN_THUMBL
    "RS": 0x13E,      # BTN_THUMBR
}
# Only these may be pressed by the journey: they can never reach Work's switch row
# in one tap from Desktop or Play (see tests/JOURNEY.md).
PRESSABLE = ("A", "B", "LB", "RB")
ABS_X, ABS_Y, ABS_Z, ABS_RX, ABS_RY, ABS_RZ, ABS_HAT0X, ABS_HAT0Y = 0, 1, 2, 3, 4, 5, 0x10, 0x11
AXES = [(a, -32768, 32767, 16, 128) for a in (ABS_X, ABS_Y, ABS_RX, ABS_RY)] + \
       [(a, 0, 255, 0, 0) for a in (ABS_Z, ABS_RZ)] + \
       [(a, -1, 1, 0, 0) for a in (ABS_HAT0X, ABS_HAT0Y)]
BUS_USB = 0x03
# Xbox 360 identifiers so SDL's built-in mapping applies; the name says what it is.
IDS = (BUS_USB, 0x045E, 0x028E, 0x0110)
NAME = b"Command Journey Virtual Pad"


# <asm-generic/ioctl.h>
def _ioc(direction, kind, nr, size):
    return (direction << 30) | (size << 16) | (ord(kind) << 8) | nr


IOC_NONE, IOC_WRITE, IOC_READ = 0, 1, 2
SETUP = struct.Struct("=HHHH80sI")        # struct uinput_setup
ABS_SETUP = struct.Struct("=H2xiiiiii")   # struct uinput_abs_setup
EVENT = struct.Struct("@llHHi")           # struct input_event on LP64
UI_DEV_CREATE = _ioc(IOC_NONE, "U", 1, 0)
UI_DEV_DESTROY = _ioc(IOC_NONE, "U", 2, 0)
UI_DEV_SETUP = _ioc(IOC_WRITE, "U", 3, SETUP.size)
UI_ABS_SETUP = _ioc(IOC_WRITE, "U", 4, ABS_SETUP.size)
UI_SET_EVBIT = _ioc(IOC_WRITE, "U", 100, 4)
UI_SET_KEYBIT = _ioc(IOC_WRITE, "U", 101, 4)
UI_SET_ABSBIT = _ioc(IOC_WRITE, "U", 103, 4)
SYSNAME_LEN = 64
UI_GET_SYSNAME = _ioc(IOC_READ, "U", 44, SYSNAME_LEN)


def event(kind, code, value):
    return EVENT.pack(0, 0, kind, code, value)


def tap(code):
    """Key down, report, key up, report: two separate frames."""
    return [event(EV_KEY, code, 1) + event(EV_SYN, SYN_REPORT, 0),
            event(EV_KEY, code, 0) + event(EV_SYN, SYN_REPORT, 0)]


class Pad:
    def __init__(self, path="/dev/uinput"):
        self.path, self.fd, self.sysname, self.node = path, None, None, None

    def plug(self):
        import fcntl
        fd = os.open(self.path, os.O_WRONLY | os.O_NONBLOCK | os.O_CLOEXEC)
        try:
            fcntl.ioctl(fd, UI_SET_EVBIT, EV_KEY)
            fcntl.ioctl(fd, UI_SET_EVBIT, EV_ABS)
            for code in BUTTONS.values():
                fcntl.ioctl(fd, UI_SET_KEYBIT, code)
            for code, lo, hi, fuzz, flat in AXES:
                fcntl.ioctl(fd, UI_SET_ABSBIT, code)
                fcntl.ioctl(fd, UI_ABS_SETUP, ABS_SETUP.pack(code, 0, lo, hi, fuzz, flat, 0))
            fcntl.ioctl(fd, UI_DEV_SETUP, SETUP.pack(*IDS, NAME, 0))
            fcntl.ioctl(fd, UI_DEV_CREATE)
            buf = bytearray(SYSNAME_LEN)
            fcntl.ioctl(fd, UI_GET_SYSNAME, buf)
        except BaseException:
            os.close(fd)
            raise
        self.fd = fd
        self.sysname = bytes(buf).split(b"\0", 1)[0].decode()
        self.node = None
        deadline = time.monotonic() + 10
        while time.monotonic() < deadline and not self.node:
            found = glob.glob(f"/sys/devices/virtual/input/{self.sysname}/event*")
            if found and os.path.exists("/dev/input/" + os.path.basename(found[0])):
                self.node = "/dev/input/" + os.path.basename(found[0])
            else:
                time.sleep(0.05)
        if not self.node:
            raise OSError(f"no event node appeared for {self.sysname}")
        return f"sys={self.sysname} event={self.node}"

    def unplug(self):
        if self.fd is None:
            return "already unplugged"
        import fcntl
        try:
            fcntl.ioctl(self.fd, UI_DEV_DESTROY)
        finally:
            os.close(self.fd)
            self.fd = None
        old, self.node = self.node, None
        return f"removed={old}"

    def press(self, name, hold_ms=80):
        if self.fd is None:
            raise OSError("pad is unplugged")
        if name not in PRESSABLE:
            raise ValueError(f"button {name} is not allowed in the journey")
        down, up = tap(BUTTONS[name])
        os.write(self.fd, down)
        time.sleep(hold_ms / 1000)
        os.write(self.fd, up)
        return f"pressed={name}"


def serve():
    pad = Pad()
    try:
        print("ready " + pad.plug(), flush=True)
        for line in sys.stdin:
            words = line.split()
            if not words:
                continue
            try:
                if words[0] == "press" and len(words) in (2, 3):
                    reply = pad.press(words[1], int(words[2]) if len(words) == 3 else 80)
                elif words == ["unplug"]:
                    reply = pad.unplug()
                elif words == ["plug"]:
                    reply = pad.plug() if pad.fd is None else "already plugged"
                elif words == ["quit"]:
                    print("ok " + pad.unplug(), flush=True)
                    return 0
                else:
                    raise ValueError("unknown command")
                print("ok " + reply, flush=True)
            except (OSError, ValueError) as exc:
                print(f"error {words[0]}: {exc}", flush=True)
        return 0
    finally:
        if pad.fd is not None:
            pad.unplug()


def self_test():
    failures = []

    def expect(name, got, want):
        if got != want:
            failures.append(f"{name}: got {got!r}, want {want!r}")

    # Values from <linux/uinput.h> as compiled for arm64 and x86-64.
    expect("UI_DEV_CREATE", UI_DEV_CREATE, 0x5501)
    expect("UI_DEV_DESTROY", UI_DEV_DESTROY, 0x5502)
    expect("UI_DEV_SETUP", UI_DEV_SETUP, 0x405C5503)
    expect("UI_ABS_SETUP", UI_ABS_SETUP, 0x401C5504)
    expect("UI_SET_EVBIT", UI_SET_EVBIT, 0x40045564)
    expect("UI_SET_KEYBIT", UI_SET_KEYBIT, 0x40045565)
    expect("UI_SET_ABSBIT", UI_SET_ABSBIT, 0x40045567)
    expect("UI_GET_SYSNAME(64)", UI_GET_SYSNAME, 0x8040552C)
    expect("sizeof uinput_setup", SETUP.size, 92)
    expect("sizeof uinput_abs_setup", ABS_SETUP.size, 28)
    expect("sizeof input_event (LP64)", EVENT.size, 24 if struct.calcsize("l") == 8 else 16)
    # A tap is two frames: key down + SYN_REPORT, then key up + SYN_REPORT.
    frames = tap(BUTTONS["A"])
    expect("tap frames", len(frames), 2)
    decoded = [EVENT.unpack_from(f, off)[2:] for f in frames for off in (0, EVENT.size)]
    expect("tap events", decoded, [(EV_KEY, 0x130, 1), (EV_SYN, 0, 0), (EV_KEY, 0x130, 0), (EV_SYN, 0, 0)])
    expect("event bytes", frames[0][:EVENT.size].hex(),
           "00" * 16 + "0100" + "3001" + "01000000" if EVENT.size == 24 else frames[0][:EVENT.size].hex())
    packed = SETUP.pack(*IDS, NAME, 0)
    expect("setup ids", packed[:8].hex(), "03005e048e021001")
    expect("setup name", packed[8:8 + len(NAME)], NAME)
    expect("abs layout", ABS_SETUP.pack(ABS_HAT0X, 0, -1, 1, 0, 0, 0)[:8].hex(), "10000000" "00000000")
    # Only A, B and the shoulders can be pressed; X/Y/Guide are refused before any write.
    pad = Pad("/nonexistent")
    pad.fd = -1
    for name in ("X", "Y", "GUIDE", "START"):
        try:
            pad.press(name)
            failures.append(f"press {name} was allowed")
        except ValueError:
            pass
    pad.fd = None
    try:
        pad.press("A")
        failures.append("press while unplugged was allowed")
    except OSError:
        pass
    for f in failures:
        print("FAIL " + f)
    print(("PASS" if not failures else "FAIL") + f" virtual-pad self-test ({len(failures)} failures)")
    return 1 if failures else 0


if __name__ == "__main__":
    if sys.argv[1:] == ["--self-test"]:
        sys.exit(self_test())
    if sys.argv[1:] == ["serve"]:
        sys.exit(serve())
    print(__doc__, file=sys.stderr)
    sys.exit(64)
