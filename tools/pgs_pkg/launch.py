"""Request a handoff from the foreground menu. Never spawn a bundle from ADB."""
import os
from pathlib import Path
import socket
import struct
import time

ENDPOINT = b"\0pgs.menu.launch.v1"


def connect():
    bus = socket.socket(socket.AF_UNIX, socket.SOCK_SEQPACKET)
    try:
        bus.settimeout(.5)
        bus.connect(ENDPOINT)
        _, uid, _ = struct.unpack("iII", bus.getsockopt(socket.SOL_SOCKET, socket.SO_PEERCRED, 12))
        if uid != 0:
            raise PermissionError("unexpected menu owner")
        return bus
    except Exception:
        bus.close()
        raise


def available(root):
    if root != Path("/") or os.geteuid() != 0:
        return False
    try:
        with connect():
            return True
    except OSError:
        return False


def processes(executable):
    # Compare inodes, not user-controlled process names or command lines.
    for proc in Path("/proc").glob("[0-9]*"):
        try:
            if (proc / "exe").samefile(executable):
                yield proc
        except OSError:
            continue


def running(executable):
    for proc in processes(executable):
        try:
            if any(os.readlink(fd) == "/dev/dri/card0" for fd in (proc / "fd").iterdir()):
                return proc
        except OSError:
            continue
    return None


def start(root, app):
    if root != Path("/") or os.geteuid() != 0:
        raise PermissionError("not on device")
    executable = root / "usr/lib/pgs/apps" / app / ("pgs_" + app)
    if next(processes(executable), None):
        raise RuntimeError("already running")
    st = executable.stat()
    with connect() as menu:
        # A delayed request must not activate an unrelated replacement or
        # unexpectedly run the next time the user returns to the desktop.
        deadline = time.monotonic_ns() // 1_000_000 + 1500
        menu.sendall(f"{app} {st.st_dev} {st.st_ino} {deadline}".encode("ascii"))
        menu.settimeout(8)
        if menu.recv(8) != b"OK":
            raise RuntimeError("handoff failed")
    end = time.monotonic() + 6
    while time.monotonic() < end:
        pid = running(executable)
        if pid:
            time.sleep(.3)
            if running(executable) == pid:
                return
        time.sleep(.1)
    raise RuntimeError("application display not verified")
