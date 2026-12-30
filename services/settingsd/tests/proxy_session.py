"""Run in a disposable desktop session against the real fixture settings daemon."""
import json
import os
from pathlib import Path
import subprocess
import sys
import time

import dbus


def activation(name):
    values = [os.environ.get(k) for k in ("http_proxy", "https_proxy", "PGS_SOCKS5", "ALL_PROXY")]
    Path(name + ".json").write_text(json.dumps(values))
    bus = dbus.SessionBus()
    bus.request_name("com.pgsapp." + name)
    time.sleep(0.3)


def exercise():
    bus = dbus.SessionBus()
    system = dbus.bus.BusConnection(os.environ["PGS_TEST_BUS_ADDRESS"])
    session = subprocess.Popen([sys.argv[1]])
    try:
        for name, address, flag in [("menu", "socks5h://proxy.example.org:7890", "1"),
                                    ("mixed", "http://proxy.example.org:7890", ""), ("off", "", "")]:
            if name != "menu":
                server = system.get_object("com.pgs.Settings1", "/com/pgs/Settings1/Proxy")
                proxy = dbus.Interface(server, "com.pgs.Settings1.Proxy1")
                epoch, rev, *_ = proxy.GetProxy()
                proxy.SetProxy(epoch, rev, name != "off", 2, "proxy.example.org", 7890)
                time.sleep(0.12)
                bus.start_service_by_name("com.pgsapp." + name)
            file = Path(name + ".json")
            for _ in range(100):
                if file.exists() and file.stat().st_size:
                    break
                time.sleep(0.02)
            actual = json.loads(file.read_text())
            assert actual == [address, address, flag, ""], (name, actual)
    finally:
        session.terminate()
        assert session.wait(timeout=3) == 0


if sys.argv[1] == "app":
    activation(sys.argv[2])
else:
    exercise()
