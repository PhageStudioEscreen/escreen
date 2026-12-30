"""Private bus and fake controller. Never contact host Bluetooth or WLAN."""
import hashlib
import os
from pathlib import Path
import socket
import select
import subprocess
import sys
import tempfile
import time

import dbus
import dbus.service
from dbus.mainloop.glib import DBusGMainLoop
from gi.repository import GLib

ADAPTER = "/org/bluez/hci7"
PEER = ADAPTER + "/dev_test"
LOCAL = "02:00:00:00:00:01"
REMOTE = "02:00:00:00:01:02"
KEY = hashlib.sha256(f"{LOCAL}/public/{REMOTE}".encode()).hexdigest().encode()
DEVICE = "org.bluez.Device1"


class Manager(dbus.service.Object):
    @dbus.service.method("org.freedesktop.DBus.ObjectManager", out_signature="a{oa{sa{sv}}}")
    def GetManagedObjects(self):
        return {
            ADAPTER: {"org.bluez.Adapter1": {"Address": LOCAL, "Powered": True, "Discoverable": False}},
            PEER: {DEVICE: {"Address": REMOTE, "AddressType": "public", "Paired": True,
                            "Adapter": dbus.ObjectPath(ADAPTER), "Connected": False,
                            "Blocked": False, "Alias": "Keyboard", "Icon": "input-keyboard"}},
        }


class Peer(dbus.service.Object):
    calls = 0

    @dbus.service.signal("org.freedesktop.DBus.Properties", signature="sa{sv}as")
    def PropertiesChanged(self, interface, changes, invalid):
        pass

    @dbus.service.method(DEVICE, in_signature="s")
    def Connect(self, kind):
        assert kind == "auto"
        self.calls += 1
        self.PropertiesChanged(DEVICE, {"Connected": True}, [])

    @dbus.service.method(DEVICE, in_signature="s")
    def Disconnect(self, kind):
        raise AssertionError("the daemon must not disconnect devices")

    @dbus.service.method(DEVICE, in_signature="s")
    def CancelPairing(self, kind):
        raise AssertionError("the daemon must not change pairing")


def wait_for(check, seconds=6):
    until = time.monotonic() + seconds
    while time.monotonic() < until:
        while GLib.MainContext.default().iteration(False):
            pass
        if check():
            return
        time.sleep(0.02)
    raise AssertionError("radio service deadline expired")


def exercise(binary, root, client_binary):
    DBusGMainLoop(set_as_default=True)
    bus = dbus.SessionBus()
    name = dbus.service.BusName("org.bluez", bus)
    manager = Manager(bus, "/")
    peer = Peer(bus, PEER)
    with tempfile.TemporaryDirectory() as tmp:
        path = tmp + "/radio.sock"
        enabled = Path(tmp, "enabled")
        launcher = Path(tmp, "fake-init")
        calls = Path(tmp, "calls")
        launcher.write_text('#!/bin/sh\necho "$1" >> "$PGS_TEST_CALLS"\n')
        launcher.chmod(0o700)
        env = dict(os.environ, PGS_SHARE_DIR=root, PGS_DATA_DIR=tmp + "/data", PGS_RADIO_TEST_SOCKET=path,
                   PGS_BT_FIXTURE=os.environ["DBUS_SESSION_BUS_ADDRESS"], PGS_TEST_RADIO_ENABLED=str(enabled),
                   PGS_TEST_RADIO_LAUNCHER=str(launcher), PGS_TEST_CALLS=str(calls))

        def request(op, key=KEY):
            with socket.socket(socket.AF_UNIX, socket.SOCK_SEQPACKET) as client:
                client.settimeout(2)
                client.connect(path)
                client.sendall(op + key + b"\0")
                wait_for(lambda: select.select([client], [], [], 0)[0], 4)
                return client.recv(4096)

        def client(action):
            with subprocess.Popen([client_binary, action, KEY.decode()], stdout=subprocess.PIPE, env=env) as proc:
                wait_for(lambda: proc.poll() is not None)
                assert proc.returncode == 0
                return proc.stdout.read().strip()

        def start():
            proc = subprocess.Popen([binary], env=env)
            try:
                wait_for(lambda: Path(path).is_socket())
                wait_for(lambda: KEY in request(b"?"))
                return proc
            except BaseException:
                proc.kill()
                proc.wait()
                raise

        def stop(proc):
            proc.terminate()
            assert proc.wait(timeout=4) == 0
            assert not Path(path).exists()

        proc = start()
        try:
            assert subprocess.run([binary], env=env, timeout=2).returncode != 0
            assert request(b"+", b"0"*64) == b"0"
            client("+")
            # No UI client exists when the actual connect takes place.
            wait_for(lambda: peer.calls == 1)
            client("P")
            peer.PropertiesChanged(DEVICE, {"Connected": False}, [])
            wait_for(lambda: KEY + b"\0\x04" in request(b"?"))
            assert client("?") == b"4"
            time.sleep(0.8)
            assert peer.calls == 1
            client("R")
            wait_for(lambda: peer.calls == 2)
        finally:
            stop(proc)
        proc = start()
        try:
            wait_for(lambda: peer.calls == 3)
            client("-")
            peer.PropertiesChanged(DEVICE, {"Connected": False}, [])
            wait_for(lambda: KEY + b"\0\x00" in request(b"?"))
        finally:
            stop(proc)
        proc = start()
        try:
            time.sleep(1.2)
            while GLib.MainContext.default().iteration(False):
                pass
            assert peer.calls == 3
            # BlueZ disappearing while administratively stopped must not
            # trigger recovery. A genuine loss should be retried once.
            bus.release_name("org.bluez")
            wait_for(lambda: KEY not in request(b"?"))
            time.sleep(2.6)
            assert not calls.exists()
            bus.request_name("org.bluez")
            wait_for(lambda: KEY in request(b"?"))
            enabled.touch()
            bus.release_name("org.bluez")
            wait_for(calls.exists)
            bus.request_name("org.bluez")
            wait_for(lambda: KEY in request(b"?"))
            assert calls.read_text().splitlines() == ["recover"]
            assert peer.calls == 3
        finally:
            stop(proc)
    assert name and manager


if __name__ == "__main__":
    if sys.argv[1] == "--private":
        exercise(*sys.argv[2:])
    else:
        subprocess.run(["dbus-run-session", "--", sys.executable, "-B", __file__, "--private", *sys.argv[1:]],
                       check=True, timeout=30)
