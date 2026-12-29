"""Exercise actual D-Bus activation/owner loss without touching the user's bus."""
import os
from pathlib import Path
import signal
import subprocess
import sys
import tempfile
import time

import dbus
import dbus.service
from dbus.mainloop.glib import DBusGMainLoop
from gi.repository import GLib

DBusGMainLoop(set_as_default=True)


def wait_for(test):
    until = time.monotonic() + 6
    while time.monotonic() < until:
        if test():
            return
        time.sleep(0.04)
    raise AssertionError("session transition timed out")


def application(name):
    bus = dbus.SessionBus()
    service = dbus.service.BusName("com.pgsapp." + name, bus)
    loop = GLib.MainLoop()
    bus.call_on_disconnection(lambda _: loop.quit())
    Path(name).write_text(str(os.getpid()))
    loop.run()
    assert service


def exercise(executable):
    bus = dbus.SessionBus()
    menu = "com.pgsapp.menu"
    target = "com.pgsapp.keyboard"
    session = subprocess.Popen([executable])
    try:
        wait_for(lambda: Path("menu").exists() and bus.name_has_owner(menu))
        assert subprocess.run([executable], timeout=2).returncode != 0
        initial = bus.get_name_owner(menu)
        bus.start_service_by_name(target)
        wait_for(lambda: Path("keyboard").exists())
        owner = bus.get_name_owner(target)
        os.kill(int(Path("menu").read_text()), signal.SIGKILL)
        time.sleep(1.2)
        assert not bus.name_has_owner(menu) and bus.get_name_owner(target) == owner
        os.kill(int(Path("keyboard").read_text()), signal.SIGKILL)
        wait_for(lambda: bus.name_has_owner(menu))
        assert bus.get_name_owner(menu) != initial
    finally:
        session.terminate()
        assert session.wait(timeout=3) == 0
        assert not Path("pid").exists()


if __name__ == "__main__":
    if sys.argv[1] == "app":
        application(sys.argv[2])
    elif sys.argv[1] == "test":
        exercise(sys.argv[2])
    else:
        with tempfile.TemporaryDirectory() as tmp:
            directory = Path(tmp, "dbus-1/services")
            directory.mkdir(parents=True)
            for name in ["menu", "keyboard"]:
                (directory / f"com.pgsapp.{name}.service").write_text(
                    f"[D-BUS Service]\nName=com.pgsapp.{name}\n"
                    f"Exec={sys.executable} -B '{Path(__file__).resolve()}' app {name}\n"
                )
            subprocess.run(["dbus-run-session", "--", sys.executable, "-B", str(Path(__file__).resolve()),
                            "test", str(Path(sys.argv[1]).resolve())], cwd=tmp, check=True, timeout=15,
                           env=dict(os.environ, XDG_DATA_DIRS=tmp, XDG_DATA_HOME=tmp, PGS_SESSION_DIR=tmp))
