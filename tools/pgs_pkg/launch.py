"""Request a handoff from the foreground menu. Never spawn a bundle from ADB."""
import os
from pathlib import Path
import re
import select
import signal
import socket
import struct
import time
from typing import NamedTuple

ENDPOINT = b"\0pgs.menu.launch.v1"
APPS = Path("/usr/lib/pgs/apps")
PROC = Path("/proc")


class Foreground(NamedTuple):
    app: str
    pid: int
    started: int
    device: int
    inode: int


class ForegroundChanged(RuntimeError):
    """Nothing has been signalled when this is raised."""


def owns_display(proc):
    for fd in (proc / "fd").iterdir():
        try:
            if os.readlink(fd) == "/dev/dri/card0":
                return True
        except FileNotFoundError:
            continue
    return False


def connect():
    bus = socket.socket(socket.AF_UNIX, socket.SOCK_SEQPACKET)
    try:
        bus.settimeout(.5)
        bus.connect(ENDPOINT)
        pid, uid, _ = struct.unpack("iII", bus.getsockopt(socket.SOL_SOCKET, socket.SO_PEERCRED, 12))
        proc = PROC / str(pid)
        if uid != 0 or not (proc/"exe").samefile(APPS/"menu/pgs_menu") or not owns_display(proc):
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
    for proc in PROC.glob("[0-9]*"):
        try:
            if (proc / "exe").samefile(executable):
                yield proc
        except OSError:
            continue


def running(executable):
    for proc in processes(executable):
        try:
            if owns_display(proc):
                return proc
        except OSError:
            continue
    return None


def switch_source(root):
    """Identify the sole installed foreground app. Never use a PID supplied by ADB."""
    if (root != Path("/") or os.geteuid() != 0 or not hasattr(os, "pidfd_open")
            or not hasattr(signal, "pidfd_send_signal")):
        return None
    found = None
    for proc in PROC.glob("[0-9]*"):
        try:
            exe = Path(os.readlink(proc/"exe"))
            if exe.parent.parent != APPS or not owns_display(proc):
                continue
            app = exe.parent.name
            if (found or app == "menu" or not re.fullmatch("[A-Za-z_][A-Za-z_0-9]{0,99}", app)
                    or exe.name != "pgs_"+app or exe.parent.is_symlink() or exe.is_symlink()
                    or not (proc/"exe").samefile(exe)):
                return None
            # The core registers SIGTERM to perform its normal D-Bus return to
            # menu. Never terminate an arbitrary process with a default handler.
            status = dict(line.split(":", 1) for line in (proc/"status").read_text().splitlines() if ":" in line)
            if int(status["Uid"].split()[1]) or not int(status["SigCgt"], 16) & (1 << (signal.SIGTERM-1)):
                return None
            # Field 22, after the parenthesized command which may contain spaces.
            started = int((proc/"stat").read_text().rsplit(")", 1)[1].split()[19])
            st = exe.stat()
            found = Foreground(app, int(proc.name), started, st.st_dev, st.st_ino)
        except (FileNotFoundError, ProcessLookupError):
            continue
        except (KeyError, ValueError, IndexError, OSError):
            return None
    return found


def return_to_menu(root, source):
    """Exit one approved app, then wait for the real menu. Do not send UI keys."""
    if root != Path("/") or os.geteuid() != 0:
        raise PermissionError("not on device")
    try:
        fd = os.pidfd_open(source.pid)
        try:
            if switch_source(root) != source:
                raise ForegroundChanged()
            signal.pidfd_send_signal(fd, signal.SIGTERM)
            poller = select.poll()
            poller.register(fd, select.POLLIN)
            if not poller.poll(5000):
                raise TimeoutError("foreground did not exit")
        finally:
            os.close(fd)
    except ProcessLookupError as exc:
        raise ForegroundChanged() from exc
    deadline = time.monotonic() + 6
    while not available(root):
        if time.monotonic() >= deadline:
            raise TimeoutError("menu did not acquire the display")
        time.sleep(.08)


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
