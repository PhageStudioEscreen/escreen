"""Exercise actual D-Bus activation/owner loss without touching the user's bus."""
import json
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
    until = time.monotonic() + 9
    while time.monotonic() < until:
        if test():
            return
        time.sleep(0.04)
    raise AssertionError("session transition timed out")


class Keyboard(dbus.service.Object):
    @dbus.service.method("com.pgsapp.keyboard", in_signature="ii", out_signature="")
    def States(self, state, pid):
        assert (state, pid) == (1, 0)
        Path("resumed").touch()


def application(name):
    bus = dbus.SessionBus()
    service = dbus.service.BusName("com.pgsapp." + name, bus)
    loop = GLib.MainLoop()
    bus.call_on_disconnection(lambda _: loop.quit())
    Path(name).write_text(str(os.getpid()))
    if name == "keyboard" and Path("boot").exists() and not Path("silent").exists():
        obj = Keyboard(bus, "/com/pgsapp/keyboard")
        menu = bus.get_object("com.pgsapp.menu", "/com/pgsapp/menu", introspect=False)
        menu.States(0, 0, dbus_interface="com.pgsapp.menu", timeout=2)
    loop.run()
    assert service


def install(name):
    bundle = Path("apps", name)
    (bundle / "resources").mkdir(parents=True)
    (bundle / f"pgs_{name}").touch(mode=0o755)
    library = Path("libs/pgs_core/1.0.0/libpgs_core_0123456789abcdef.so.1.0.0")
    library.parent.mkdir(parents=True, exist_ok=True)
    library.touch()
    (bundle / "info.json").write_text(json.dumps({
        "id": name, "package": f"com.pgsapp.{name}.service",
        "paths": {"executable": f"pgs_{name}", "config": "config.json", "defaults": "resources/default.json"},
        "dependencies": {"pgs_core": {"version": "1.0.0", "soname": library.name}}
    }))
    (bundle / "resources/default.json").write_text('{"current":"keyboard"}')


def exercise(executable, mode):
    if mode != "normal":
        Path("boot").touch()
        install("menu")
        install("keyboard")
        if mode == "silent":
            Path("silent").touch()
        if mode == "corrupt":
            Path("apps/menu/resources/default.json").write_text('{"current":')
        if mode == "invalid":
            Path("apps/menu/resources/default.json").write_text('{"current":"../keyboard"}')
        if mode == "missing":
            Path("apps/keyboard/pgs_keyboard").unlink()
        if mode == "broken":
            Path("dbus-1/services/com.pgsapp.keyboard.service").unlink()
    bus = dbus.SessionBus()
    menu = "com.pgsapp.menu"
    target = "com.pgsapp.keyboard"
    session = subprocess.Popen([executable])
    try:
        if mode == "direct":
            wait_for(lambda: Path("resumed").exists())
            assert not Path("menu").exists() and not bus.name_has_owner(menu)
            os.kill(int(Path("keyboard").read_text()), signal.SIGKILL)
            wait_for(lambda: Path("menu").exists() and bus.name_has_owner(menu))
            assert not bus.name_has_owner(target)
            return
        wait_for(lambda: Path("menu").exists() and bus.name_has_owner(menu))
        if mode != "normal":
            assert Path("keyboard").exists() == (mode == "silent")
            return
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
        exercise(sys.argv[2], sys.argv[3])
    else:
        for mode in ["normal", "direct", "invalid", "missing", "broken", "corrupt", "silent"]:
            with tempfile.TemporaryDirectory() as tmp:
                directory = Path(tmp, "dbus-1/services")
                directory.mkdir(parents=True)
                for name in ["menu", "keyboard"]:
                    (directory / f"com.pgsapp.{name}.service").write_text(
                        f"[D-BUS Service]\nName=com.pgsapp.{name}\n"
                        f"Exec={sys.executable} -B '{Path(__file__).resolve()}' app {name}\n"
                    )
                subprocess.run(["dbus-run-session", "--", sys.executable, "-B", str(Path(__file__).resolve()),
                                "test", str(Path(sys.argv[1]).resolve()), mode], cwd=tmp, check=True, timeout=15,
                               env=dict(os.environ, XDG_DATA_DIRS=tmp, XDG_DATA_HOME=tmp, PGS_SESSION_DIR=tmp,
                                    PGS_SHARE_DIR=tmp, PGS_DATA_DIR=tmp + "/data"))
