"""Exercise real GDBus dispatch and the headless device UI on a disposable bus."""
import concurrent.futures
import json
import os
from pathlib import Path
import re
import shutil
import socket
import subprocess
import sys
import tempfile
import time
import unittest

DAEMON, CLIENT, FACTORY, HARDWARE = map(Path, sys.argv[1:])
BUS = "com.pgs.Settings1"
ADDRESS = os.environ["DBUS_SESSION_BUS_ADDRESS"]
os.umask(0o077)


class Service(unittest.TestCase):
    process = None

    def setUp(self):
        temp = tempfile.TemporaryDirectory()
        self.addCleanup(temp.cleanup)
        self.addCleanup(self.stop)
        self.root = r = Path(temp.name)
        self.env = dict(os.environ, PGS_TEST_BUS_ADDRESS=ADDRESS, PGS_TEST_ROOT=temp.name,
                        PGS_DATA_DIR=str(r / "userdata/pgs"), LC_ALL="C", G_DEBUG="fatal-warnings")
        for folder in ("run", "userdata", "etc/pgs", "proc/device-tree"):
            (r / folder).mkdir(parents=True)
        (r / ".fixture").touch()
        self.factory = r / "etc/pgs/defaults.json"
        self.hardware = r / "etc/pgs/hardware.json"
        self.model = r / "proc/device-tree/model"
        self.model.write_text("PhageStudio EScreen 1.91\0")
        shutil.copyfile(FACTORY, self.factory)
        # Phase-one compatibility tests have no commissioned panel.
        hw = json.loads(HARDWARE.read_text())
        hw.pop("display", None)
        hw.pop("keyboard", None)
        self.hardware.write_text(json.dumps(hw))
        self.system = r / "userdata/pgs/system"
        self.legacy = r / "userdata/pgs/apps/setting/config.json"
        self.main = self.system / "settings.json"
        self.backup = self.system / "settings.bak"
        self.marker = self.system / "initialized"
        self.fault = r / "fault"

    def call(self, method, *args, error=None):
        result = subprocess.run(["gdbus", "call", "--address", ADDRESS, "--dest", BUS,
                                 "--object-path", "/com/pgs/Settings1", "--method", BUS+"."+method,
                                 *map(str, args)], text=True, capture_output=True, timeout=5, env=self.env)
        if error:
            self.assertNotEqual(result.returncode, 0)
            self.assertIn(error, result.stderr)
        else:
            self.assertEqual(result.returncode, 0, result.stderr)
        return result.stdout

    def snapshot(self, state="Ready", revision=None):
        text = self.call("GetSnapshot")
        match = re.match(r"\('([^']+)', uint32 1, uint32 (\d+), '([^']+)'", text)
        self.assertIsNotNone(match, text)
        self.epoch, rev, actual = match.groups()
        self.rev = int(rev)
        self.assertEqual(actual, state, text)
        if revision is not None:
            self.assertEqual(self.rev, revision, text)
        return text

    def stop(self):
        if self.process:
            p, self.process = self.process, None
            p.terminate()
            self.assertEqual(p.wait(5), 0)

    def start(self, state="Ready", revision=None, *, supervise=False):
        self.stop()
        args = [DAEMON, "--supervise"] if supervise else [DAEMON]
        self.process = subprocess.Popen(args, env=self.env)
        subprocess.run(["gdbus", "wait", "--address", ADDRESS, "--timeout", "3", BUS],
                       check=True, timeout=5, env=self.env)
        return self.snapshot(state, revision)

    def apply(self, changes, **kwargs):
        if isinstance(changes, dict):
            changes = "{" + ", ".join(f"'{k}': <{str(v).lower() if type(v) is bool else 'uint32 '+str(v)}>"
                                       for k, v in changes.items()) + "}"
        return self.call("Apply", self.epoch, self.rev, changes, **kwargs)

    def module_call(self, module, method, *args, error=None):
        result = subprocess.run(["gdbus", "call", "--address", ADDRESS, "--dest", BUS,
                                 "--object-path", f"/com/pgs/Settings1/{module}", "--method", f"{BUS}.{module}1.{method}", "--",
                                 *map(str, args)], text=True, capture_output=True, timeout=12, env=self.env)
        if error:
            self.assertNotEqual(result.returncode, 0)
            self.assertIn(error, result.stderr)
        else:
            self.assertEqual(result.returncode, 0, result.stderr)
        return result.stdout

    def proxy(self, method, *args, error=None):
        return self.module_call("Proxy", method, *args, error=error)

    def clock(self, method, *args, error=None):
        return self.module_call("Clock", method, *args, error=error)

    def clock_setup(self):
        self.localtime = self.root / "etc/localtime"
        self.zone = self.root / "etc/timezone"
        self.clock_file = self.system / "clock.json"
        self.zones = self.root / "usr/share/zoneinfo"
        for name in ("Asia/Shanghai", "Asia/Tokyo", "Etc/UTC"):
            dest = self.zones / name
            dest.parent.mkdir(parents=True, exist_ok=True)
            shutil.copyfile(Path("/usr/share/zoneinfo") / name, dest)
        self.localtime.symlink_to("../usr/share/zoneinfo/Asia/Shanghai")
        self.zone.write_text("Asia/Shanghai\n")
        self.start()

    def test_clock_preferences(self):
        self.clock_setup()
        original = self.main.read_bytes()
        self.assertIn("uint32 0, 'Asia/Shanghai', true, true, true", self.clock("GetClock"))
        self.assertFalse(self.clock_file.exists())
        subprocess.run([CLIENT.with_name("test_clock")], env=self.env, check=True, timeout=10)
        self.assertTrue(self.localtime.samefile(self.zones / "Asia/Tokyo"))
        self.assertEqual(self.zone.read_text(), "Asia/Tokyo\n")
        self.assertEqual(self.zone.stat().st_mode & 0o777, 0o644)
        self.assertEqual(self.clock_file.stat().st_mode & 0o777, 0o600)
        self.assertEqual(self.main.read_bytes(), original)
        saved = self.clock_file.read_bytes()
        epoch = self.epoch
        self.stop()
        # A new rootfs has the factory zone but preserves the userdata selection.
        self.localtime.unlink()
        self.localtime.symlink_to("../usr/share/zoneinfo/Asia/Shanghai")
        self.zone.write_text("Asia/Shanghai\n")
        self.start()
        self.assertIn("uint32 1, 'Asia/Tokyo', false, true, true", self.clock("GetClock"))
        self.assertEqual(self.clock_file.read_bytes(), saved)
        self.assertTrue(self.localtime.samefile(self.zones / "Asia/Tokyo"))
        self.clock("SetClock", epoch, 1, "Etc/UTC", "true", error="Conflict")
        self.assertIn("uint32 2, 'Etc/UTC', true, true, true", self.clock("SetClock", self.epoch, 1, "Etc/UTC", "true"))
        self.assertTrue(self.localtime.samefile(self.zones / "Etc/UTC"))
        stat = self.localtime.lstat()
        self.clock("SetClock", self.epoch, 2, "Etc/UTC", "false")
        self.assertEqual(self.localtime.lstat().st_ino, stat.st_ino)
        self.assertFalse(json.loads(self.clock_file.read_text())["hour_24"])

    def test_clock_rejects_bad_changes(self):
        self.clock_setup()
        for name in ("../etc/passwd", "Europe/Paris", "/etc/localtime", "UTC+8"):
            self.clock("SetClock", self.epoch, 0, name, "false", error="InvalidChange")
        (self.zones / "Asia/Tokyo").unlink()
        self.clock("SetClock", self.epoch, 0, "Asia/Tokyo", "true", error="ZoneUnavailable")
        (self.root / "deny-apply").touch()
        self.assertIn("true, false, true", self.clock("GetClock"))
        self.clock("SetClock", self.epoch, 0, "Etc/UTC", "true", error="AccessDenied")
        (self.root / "deny-apply").unlink()
        for fault in ("full", "clock.json", "file-sync"):
            self.fault.write_text(fault)
            self.clock("SetClock", self.epoch, 0, "Etc/UTC", "false", error="WriteFailed")
            self.assertFalse(self.clock_file.exists())
            self.assertTrue(self.localtime.samefile(self.zones / "Asia/Shanghai"))
            self.assertEqual(self.zone.read_text(), "Asia/Shanghai\n")
            self.assertFalse(list((self.root / "etc").glob(".pgs-clock-*")))
        self.fault.write_text("aux-sync")
        self.clock("SetClock", self.epoch, 0, "Etc/UTC", "false", error="CommitUncertain")
        self.fault.unlink()
        self.assertIn("uint32 1, 'Etc/UTC', false, true, false", self.clock("GetClock"))
        self.assertIn("uint32 1, 'Etc/UTC', false, true, true", self.clock("SetClock", self.epoch, 1, "Etc/UTC", "false"))
        for text, result in [('{"schema_version":2}', "UnsupportedSchema"), ("{", "StorageError")]:
            self.clock_file.write_text(text)
            self.clock("GetClock", error=result)
            self.clock("SetClock", self.epoch, 1, "Asia/Shanghai", "true", error=result)
            self.assertEqual(self.clock_file.read_text(), text)
        self.clock_file.unlink()
        self.localtime.unlink()
        self.localtime.write_text("unmanaged")
        self.clock("GetClock", error="ZoneUnavailable")
        self.assertEqual(self.localtime.read_text(), "unmanaged")

    def test_proxy_storage(self):
        self.start()
        cfg = self.system / "proxy.json"
        original = self.main.read_bytes()
        self.assertIn("uint32 0, false", self.proxy("GetProxy"))
        self.assertFalse(cfg.exists())
        for host in ("127.1", "0x7f000001", "bad..lan", "user@host", "https://host", "host:80",
                     "123.456.789.1", "a" * 64, "-bad", "host\\nname", "test-"):
            self.proxy("SetProxy", self.epoch, 0, "true", 0, host, 80, error="InvalidChange")
        for kind, port in ((1, 0), (2, 65536), (3, 7890)):
            self.proxy("TestProxy", kind, "proxy.lan", port, error="InvalidChange")
        self.assertFalse(cfg.exists())
        self.proxy("SetProxy", self.epoch, 0, "true", 1, "proxy.lan", 1080)
        self.assertEqual(cfg.stat().st_mode & 0o777, 0o600)
        self.assertEqual(self.main.read_bytes(), original)
        self.proxy("SetProxy", self.epoch, 0, "false", 0, "proxy.lan", 1080, error="Conflict")
        before = cfg.read_bytes()
        for fault in ("full", "proxy.json", "file-sync"):
            self.fault.write_text(fault)
            self.proxy("SetProxy", self.epoch, 1, "true", 2, "proxy.lan", 80, error="WriteFailed")
            self.assertEqual(cfg.read_bytes(), before)
        self.fault.unlink()
        epoch = self.epoch
        self.start()
        self.proxy("SetProxy", epoch, 1, "true", 1, "other.lan", 80, error="Conflict")
        self.assertIn("uint32 1, true, uint32 1, 'proxy.lan', uint32 1080", self.proxy("GetProxy"))
        self.call("Reset", self.epoch, self.rev)
        self.assertEqual(cfg.read_bytes(), before)
        (self.root / "deny-apply").touch()
        self.assertIn("1080, false", self.proxy("GetProxy"))
        self.proxy("SetProxy", self.epoch, 1, "true", 1, "proxy.lan", 80, error="AccessDenied")
        self.proxy("TestProxy", 1, "proxy.lan", 80, error="AccessDenied")
        (self.root / "deny-apply").unlink()
        cfg.write_text('{"schema_version":2}')
        self.proxy("GetProxy", error="UnsupportedSchema")
        self.proxy("SetProxy", self.epoch, 1, "true", 0, "proxy.lan", 80, error="UnsupportedSchema")
        cfg.write_text("{")
        self.proxy("GetProxy", error="StorageError")
        cfg.unlink()
        cfg.symlink_to(self.main)
        self.proxy("GetProxy", error="StorageError")
        self.assertEqual(self.main.read_bytes(), original)

    def test_proxy_client(self):
        self.start()
        with socket.socket() as listener:
            listener.bind(("127.0.0.1", 0))
            listener.listen()
            listener.settimeout(5)
            port = listener.getsockname()[1]
            with subprocess.Popen([CLIENT.with_name("test_proxy"), str(port)], env=self.env) as client:
                conn, _ = listener.accept()
                with conn:
                    self.assertEqual(conn.recv(3, socket.MSG_WAITALL), b"\x05\x01\x00")
                    self.proxy("TestProxy", 1, "127.0.0.1", port, error="Busy")
                    self.snapshot()
                    conn.sendall(b"\x05\xff")
                self.assertEqual(client.wait(timeout=5), 0)
            for kind in (0, 2):
                with concurrent.futures.ThreadPoolExecutor(1) as pool:
                    result = pool.submit(self.proxy, "TestProxy", kind, "127.0.0.1", port)
                    conn, _ = listener.accept()
                    with conn:
                        self.assertTrue(conn.recv(1024).startswith(b"CONNECT www.google.com:443 "))
                        conn.sendall(b"HTTP/1.1 407 Authentication Required\r\nContent-Length: 0\r\n\r\n")
                    self.assertIn("AuthRequired", result.result())
            self.assertIn("'Timeout', uint32 0, uint32 0", self.proxy("TestProxy", 0, "127.0.0.1", port))
        self.assertIn("ConnectionFailed", self.proxy("TestProxy", 1, "127.0.0.1", port))

    def test_proxy_session(self):
        self.start()
        self.proxy("SetProxy", self.epoch, 0, "true", 1, "proxy.example.org", 7890)
        self.stop()
        services = self.root / "dbus-1/services"
        services.mkdir(parents=True)
        script = Path(__file__).with_name("proxy_session.py").resolve()
        for name in ("menu", "mixed", "off"):
            (services / f"com.pgsapp.{name}.service").write_text(
                f"[D-BUS Service]\nName=com.pgsapp.{name}\nExec=/usr/bin/python3 -B '{script}' app {name}\n")
        env = dict(self.env, XDG_DATA_HOME=str(self.root), XDG_DATA_DIRS=str(self.root),
                   PGS_SESSION_DIR=str(self.root), PGS_SHARE_DIR=str(self.root), ALL_PROXY="http://example.invalid:81")
        with subprocess.Popen(["dbus-run-session", "--", "/usr/bin/python3", "-B", script,
                               CLIENT.parent / "session/pgs-session"], cwd=self.root, env=env) as desktop:
            # A cold desktop can win the race against the background service.
            until = time.monotonic() + 4
            while not (self.root / "pid").exists() and time.monotonic() < until:
                time.sleep(0.01)
            time.sleep(0.1)
            self.start()
            self.assertEqual(desktop.wait(timeout=12), 0)

    def panel(self, kind="dcs", readback="cached", auto=False):
        r = self.root
        is_dcs = kind == "dcs"
        model = "PhageStudio EScreen " + ("1.91" if is_dcs else "2.29")
        self.model.write_text(model + "\0")
        hw = json.loads(self.hardware.read_text())
        profile = dict(model=model, driver=kind, max_raw=255 if is_dcs else 8,
                       min_visible_raw=1, rescue_raw=144 if is_dcs else 5,
                       allow_dim=auto, allow_off=auto, readback=readback)
        hw["display"] = dict(version=1, profiles=[profile])
        self.hardware.write_text(json.dumps(hw))
        tree = r / "sys/firmware/devicetree/base"
        panel = tree / "dsi@ff640000/panel@0"
        panel.mkdir(parents=True)
        (tree / "model").symlink_to(self.model)
        (panel / "compatible").write_bytes(b"simple-panel-dsi\0")
        if not is_dcs:
            pwm = tree / "backlight"
            pwm.mkdir()
            (pwm / "compatible").write_bytes(b"pwm-backlight\0")
            (panel / "backlight").write_bytes(b"\0\0\1\2")
            (pwm / "phandle").write_bytes(b"\0\0\1\2")
        dev = r / "sys/devices/platform/panel"
        bl = dev / "backlight/test"
        bl.mkdir(parents=True)
        (dev / "of_node").symlink_to(panel if is_dcs else pwm)
        (bl / "device").symlink_to(dev)
        (bl / "type").write_text("raw\n")
        self.power = bl / "bl_power"
        self.power.write_text("0\n")
        (bl / "max_brightness").write_text(str(profile["max_raw"])+"\n")
        self.brightness = bl / "brightness"
        self.brightness.write_text("1\n")
        self.link = r / "sys/class/backlight/test"
        self.link.parent.mkdir(parents=True)
        self.link.symlink_to(bl)
        self.actual = bl / "actual_brightness"
        self.actual.write_text("166\n")
        (r / "input").touch()
        self.clock = r / "clock"
        self.clock.write_text("0")

    def raw(self, expected):
        deadline = time.monotonic() + 3
        while time.monotonic() < deadline:
            if self.brightness.read_text().strip() == str(expected):
                return
            time.sleep(0.02)
        self.fail(f"Expected {expected}, got {self.brightness.read_text()!r}: {self.snapshot()}")

    def wait_display(self, status, revision):
        deadline = time.monotonic() + 3
        while time.monotonic() < deadline:
            reply = self.snapshot(revision=revision)
            if f"'status': <'{status}'>" in reply:
                return reply
            time.sleep(.02)
        self.fail(f"Expected {status}, got {reply}")

    def keyboard(self, enabled=True, port="serial2-0", name="hidraw7"):
        self.channel = self.root / "run" / name
        self.listener = socket.socket(socket.AF_UNIX, socket.SOCK_SEQPACKET)
        self.addCleanup(self.listener.close)
        self.listener.bind(str(self.channel))
        self.listener.listen(4)
        self.listener.settimeout(3)
        hw = json.loads(self.hardware.read_text())
        hw["keyboard"] = dict(version=1, allow_queries=enabled)
        self.hardware.write_text(json.dumps(hw))
        self.clock = self.root / "clock"
        self.advance(0)
        self.port = self.root / "sys/bus/serial/devices" / port
        self.hid = self.port / "0013:4152:A401.0001"
        (self.hid / "hidraw" / name).mkdir(parents=True)
        (self.port / "of_node").mkdir()
        (self.port / "of_node/compatible").write_bytes(b"pgs,hid-over-uart\0")
        (self.hid / "uevent").write_text("HID_ID=0013:00004152:0000A401\nHID_NAME=Fixture\n")
        self.descriptor = self.hid / "report_descriptor"
        self.descriptor.write_bytes(bytes.fromhex(
            "06 a0 ff 09 a1 a1 01 85 0d 09 a2 15 00 26 ff 00 95 20 75 08 81 02 "
            "85 0e 09 a3 15 00 26 ff 00 95 16 75 08 91 02 c0"))

    def advance(self, ms):
        temp = self.clock.with_suffix(".tmp")
        temp.write_text(str(ms))
        temp.replace(self.clock)

    def query(self, cmd):
        self.peer.settimeout(3)
        self.assertEqual(self.peer.recv(64), bytes([14,cmd]))

    def report(self, cmd, *payload):
        self.peer.send(bytes([13,cmd,*payload]).ljust(22, b"\xaa"))

    def quiet(self, channel=None):
        import select
        self.assertFalse(select.select([channel or self.peer], [], [], .12)[0])

    def connect_keyboard(self, version=1):
        self.peer, _ = self.listener.accept()
        self.addCleanup(self.peer.close)
        self.query(1)
        if version is not None:
            self.report(1, version, 0)

    def kb(self, expected, state="Ready"):
        deadline = time.monotonic() + 3
        while True:
            reply=self.snapshot(state)
            self.assertIn("'keyboard': <",reply)
            part=reply.split("'keyboard': <",1)[1].split("}>",1)[0]
            if expected in part:
                self.generation=int(re.search(r"'generation': <uint64 (\d+)>",part).group(1))
                return part
            if time.monotonic()>deadline:
                self.fail(f"{expected} not found in {part}")
            time.sleep(.03)

    def hint(self, scope, error=None, generation=None, epoch=None):
        return self.call("RequestKeyboardRefresh",epoch or self.epoch,
                         str(generation or self.generation),scope,error=error)

    def test_keyboard_queries(self):
        self.keyboard()
        self.start()
        before=self.main.read_bytes()
        self.connect_keyboard()
        self.query(36)
        self.report(36,2,95)
        data=self.kb("'level': <uint32 95>")
        self.assertIn("Charging",data)
        self.assertIn("'protocol': <uint32 1>",data)
        self.hint("battery")
        self.hint("details")
        self.quiet()
        self.advance(5000)
        self.hint("battery")
        self.query(36)
        self.hint("theme")
        self.report(37,45)
        self.quiet()
        self.report(36,0,78)
        self.assertIn("Unknown",self.kb("'level': <uint32 78>"))
        for cmd in (32,33,34,35,37):
            self.query(cmd)
            self.report(cmd,0)
        self.quiet()
        self.assertEqual(before,self.main.read_bytes())
        self.assertFalse(self.backup.exists())
        self.snapshot(revision=1)

    def test_keyboard_live_stream(self):
        self.keyboard()
        monitor = bytes.fromhex("06 b0 ff 09 b1 a1 01 85 0f 09 b2 95 08 75 08 81 02 c0")
        self.descriptor.write_bytes(self.descriptor.read_bytes() + monitor)
        self.start()
        self.connect_keyboard()
        self.query(36)
        self.report(36, 1, 68)
        self.kb("Fresh")
        before = self.main.read_bytes()
        for epoch, mask, error in ((self.epoch, 0, "InvalidArgs"), (self.epoch, 4, "InvalidArgs"),
                                   ("old", 1, "Conflict"), (self.epoch, 1, "AccessDenied")):
            self.call("OpenKeyboardStream", epoch, self.generation, mask, error=error)
        self.quiet()
        pressed = bytes([15, 4, 0, 0, 0, 0, 0, 1])
        self.peer.send(pressed)  # must not be replayed to a later subscriber
        exe = CLIENT.with_name("test_keyboard_live")
        with subprocess.Popen([exe], env=self.env, cwd=self.root, stdout=subprocess.PIPE, text=True) as child:
            try:
                replies = {32: (1, 1, 0), 33: (3,), 34: (3,), 35: (1, 3, 2, 2, 3, 2, 2, 2), 37: (77,)}
                self.peer.settimeout(4)
                while replies:
                    query = self.peer.recv(64)
                    self.assertEqual(len(query), 2)
                    self.assertEqual(query[0], 14)
                    self.assertIn(query[1], replies)
                    self.report(query[1], *replies.pop(query[1]))
                self.assertEqual(child.stdout.readline().strip(), "initialized")
                public = self.snapshot(revision=1)
                self.assertIn("status-v1", public)
                self.assertNotIn("wpm", public.lower())
                self.assertNotIn("0x4d", public.lower())
                # A second consumer reads the already-populated indicators.
                self.advance(1100)
                self.hint("indicators")
                self.quiet()
                self.call("OpenKeyboardStream", self.epoch, self.generation, 1, error="AccessDenied")
                self.peer.send(pressed[:-1])
                self.peer.send(pressed[:-1] + bytes([0]))
                self.peer.send(pressed)
                self.assertEqual(child.stdout.readline().strip(), "released")
                self.peer.send(pressed)
                self.assertEqual(child.stdout.readline().strip(), "reclaimed")
                self.query(37)
                self.report(37, 0)
                self.assertEqual(child.stdout.readline().strip(), "reopened")
                self.peer.close()
                self.assertEqual(child.stdout.readline().strip(), "retired")
                self.assertEqual(child.wait(timeout=5), 0)
                self.assertEqual(before, self.main.read_bytes())
            finally:
                if child.poll() is None:
                    child.terminate()

    def test_keyboard_battery(self):
        self.keyboard()
        self.start()
        self.connect_keyboard()
        self.query(36)
        for frame in (b'\x0d\x24\x02\x60', bytes(22), bytes([15])+bytes(21),
                      bytes([13,36])+bytes(19), bytes([13,36])+bytes(21), bytes([13,36])+bytes(120)):
            self.peer.send(frame)
        self.report(36,0,100)
        self.assertNotIn("'level'", self.kb("InvalidSample"))
        self.report(36,0,78)
        self.assertIn("Unknown",self.kb("'level': <uint32 78>"))
        self.report(36,0,100)
        self.assertIn("Unknown",self.kb("'level': <uint32 100>"))
        self.report(36,1,0)
        self.assertIn("Idle",self.kb("'level': <uint32 0>"))
        self.report(36,2,255)
        data=self.kb("Charging")
        self.assertNotIn("'level'",data)
        self.assertIn("PartialSample",data)
        self.report(36,3,50)
        self.assertIn("Unknown",self.kb("'level': <uint32 50>"))

    def test_keyboard_timeout(self):
        self.keyboard()
        self.start()
        self.connect_keyboard()
        self.query(36)
        self.report(36,1,70)
        self.kb("Fresh")
        self.advance(30000)
        self.query(36)
        self.advance(30350)
        self.assertIn("'level': <uint32 70>",self.kb("Timeout"))
        self.hint("battery")
        self.advance(31349)
        self.quiet()
        self.advance(31350)
        self.query(36)
        self.advance(74999)
        self.assertIn("Fresh",self.kb("Timeout"))
        self.advance(75000)
        self.assertNotIn("'level'", self.kb("Stale"))
        self.report(36,1,70)
        renewed=self.kb("Fresh")
        self.advance(100000)
        self.report(36,1,70)
        self.quiet()
        self.assertEqual(renewed,self.kb("Fresh"))
        self.advance(150001)
        self.query(36)
        self.assertIn("Fresh",self.kb("Ready"))
        self.advance(175000)
        self.kb("Stale")

    def test_keyboard_identity_and_generation(self):
        self.keyboard()
        self.start()
        self.connect_keyboard()
        self.query(36)
        self.report(36,2,92)
        self.kb("Fresh")
        old=self.generation
        self.peer.close()
        self.connect_keyboard(None)
        self.assertNotIn("'level'", self.kb("Probing"))
        self.assertGreater(self.generation,old)
        self.hint("theme",error="Conflict",generation=old)
        self.report(1,2,0)
        self.assertIn("ProtocolVersion",self.kb("Unsupported"))
        self.advance(45000)
        self.quiet()
        self.hid.rename(self.root/"gone")
        self.advance(46000)
        self.assertNotIn("'instance'", self.kb("NotEnumerated"))

    def test_keyboard_no_queries(self):
        self.keyboard(enabled=False)
        self.start()
        self.kb("Disabled")
        self.hint("theme")
        self.quiet(self.listener)
        self.stop()
        hw=json.loads(self.hardware.read_text())
        hw["keyboard"]["allow_queries"]=True
        self.hardware.write_text(json.dumps(hw))
        (self.port/"of_node/compatible").write_bytes(b"pgs,hid-over-uart-extra\0")
        self.start()
        self.kb("NoInterface")
        self.quiet(self.listener)
        self.stop()
        (self.port/"of_node/compatible").write_bytes(b"pgs,hid-over-uart\0")
        other=self.hid/"hidraw/hidraw9"
        other.mkdir()
        self.start()
        self.kb("MultipleDevices")
        self.quiet(self.listener)
        self.stop()
        other.rmdir()
        self.descriptor.write_bytes(self.descriptor.read_bytes().replace(b'\x95\x20', b'\x95\x04'))
        self.start()
        self.kb("NoCollection")
        self.quiet(self.listener)

    def test_keyboard_access(self):
        self.keyboard()
        self.fault.write_text("nomount")
        self.start("ReadOnly")
        self.connect_keyboard()
        self.query(36)
        self.report(36,1,56)
        self.kb("Fresh","ReadOnly")
        self.hint("bad",error="InvalidArgs")
        self.hint("details",error="Conflict",epoch="wrong")
        (self.root/"deny-query").touch()
        self.hint("theme",error="AccessDenied")
        self.quiet()
        self.assertFalse(self.system.exists())

    def test_keyboard_write_faults(self):
        self.keyboard()
        for fault in ("eintr", "again", "short"):
            (self.root / ("keyboard-" + fault)).touch()
        self.start()
        self.peer, _ = self.listener.accept()
        self.addCleanup(self.peer.close)
        self.quiet()
        self.assertFalse((self.root / "keyboard-eintr").exists())
        self.assertFalse((self.root / "keyboard-again").exists())
        self.advance(10)
        self.kb("WriteError")
        self.report(1, 1, 0)  # a short write cannot authorize the v1 commands
        self.quiet()  # no tail of a short write, no battery query
        self.assertNotIn("'protocol'", self.kb("WriteError"))
        self.advance(1009)
        self.quiet()
        self.advance(1010)
        self.query(1)
        self.report(1, 1, 0)
        self.query(36)
        self.report(36, 1, 80)
        self.kb("Fresh")

    def test_keyboard_flood(self):
        self.keyboard()
        self.start()
        self.connect_keyboard()
        self.query(36)
        self.report(36, 1, 90)
        self.kb("Fresh")
        self.hint("theme")
        self.query(32)
        # More than one drain budget, with neither a status nor a valid reply.
        batch = bytes([11]) + bytes(32)
        for _ in range(256):
            self.peer.send(batch)
        self.advance(350)
        self.query(33)
        self.report(33, 0)
        self.query(34)
        self.report(34, 2)
        self.query(35)
        self.report(35, 0)
        self.query(37)
        self.report(37, 0)
        self.quiet()
        self.advance(1350)
        self.query(32)
        self.report(32, 0)
        self.assertIn("'level': <uint32 90>", self.kb("Fresh"))

    def test_keyboard_inconsistent_identity(self):
        self.keyboard()
        self.start()
        self.connect_keyboard()
        self.query(36)
        self.report(36, 2, 95)
        self.kb("Fresh")
        # The bus matches, but the sysfs child and its uevent disagree.
        (self.hid / "uevent").write_text("HID_ID=0013:00004152:0000A402\n")
        self.advance(1000)
        self.assertNotIn("'level'", self.kb("NotEnumerated"))
        self.quiet(self.listener)
        (self.hid / "uevent").write_text("HID_ID=0013:00004152:0000A401\n")
        self.hid.rename(self.port / "0013:4152:A401.not-hex")
        self.advance(2000)
        self.quiet(self.listener)

    def test_keyboard_sender_limit(self):
        self.keyboard()
        self.start()
        self.connect_keyboard()
        self.query(36)
        self.report(36, 1, 72)
        self.kb("Fresh")
        subprocess.run([CLIENT, "burst", self.epoch, str(self.generation)], env=self.env,
                       check=True, timeout=10)
        # Another sender can still read and ask for a refresh.
        self.hint("details")
        self.snapshot(revision=1)
        self.quiet()

    def test_keyboard_same_name_rebind(self):
        self.keyboard()
        self.start()
        self.connect_keyboard()
        self.query(36)
        self.report(36, 1, 68)
        self.kb("Fresh")
        self.hint("theme")
        self.query(32)
        old = self.generation
        # Retain the old fd while replacing the inode at precisely the same path.
        node = self.hid / "hidraw/hidraw7"
        node.rename(self.root / "retired")
        node.mkdir()
        self.advance(1000)
        previous = self.peer
        self.connect_keyboard(None)
        self.kb("Probing")
        self.assertGreater(self.generation, old)
        self.assertEqual(previous.recv(64), b"")
        self.report(1, 1, 0)
        self.query(36)
        self.report(36, 0, 100)
        self.assertNotIn("'level'", self.kb("InvalidSample"))
        self.report(36, 2, 96)
        self.kb("'level': <uint32 96>")
        self.quiet()

    def test_keyboard_off_traffic(self):
        self.panel(auto=True)
        self.keyboard()
        self.start(supervise=True)
        self.connect_keyboard()
        self.query(36)
        self.report(36,1,10)
        self.kb("Fresh")
        self.advance(30000)
        self.raw(51)
        self.query(36)
        self.report(36,1,22)
        self.kb("'level': <uint32 22>")
        self.advance(300000)
        self.raw(0)
        self.kb("Stale")
        # A 270s jump can make a background poll due in the same tick as
        # blanking. Finish that in-flight query, not a new one while Off.
        import select
        if select.select([self.peer], [], [], .05)[0]:
            self.query(36)
        self.report(36,2,24)
        self.kb("'level': <uint32 24>")
        self.raw(0)
        self.assertIn("'Off'",self.snapshot(revision=1))
        self.hint("theme")
        self.advance(330000)
        self.quiet()
        with socket.socket(socket.AF_UNIX,socket.SOCK_DGRAM) as m:
            m.sendto(bytes([15,1,2,3,4,5,1,1]),str(self.root/"run/monitor.sock"))
        self.raw(166)
        self.query(36)

    def test_keyboard_multi_port_and_limits(self):
        self.keyboard()
        diag=self.port / "uart_hid"
        diag.mkdir()
        for name,limit in (("input_max",21),("output_max",1)):
            node=diag / name
            node.write_text(str(limit))
            self.start()
            self.kb("NoCollection")
            self.quiet(self.listener)
            self.stop()
            node.unlink()
        other=self.port.parent / "serial3-1"
        (other / "of_node").mkdir(parents=True)
        (other / "of_node/compatible").write_bytes(b"pgs,hid-over-uart\0")
        self.start()
        self.kb("Ambiguous")
        self.quiet(self.listener)
        shutil.rmtree(other)
        self.advance(1000)
        self.connect_keyboard()
        self.query(36)
        self.report(36,1,90)
        old=self.kb("Fresh")
        self.assertIn("90",old)
        (self.hid/"uevent").write_text("HID_ID=0003:00004152:0000A401\n")
        self.advance(2000)
        self.assertNotIn("'level'",self.kb("NotEnumerated"))

    def test_keyboard_version_gate(self):
        self.keyboard()
        self.start()
        self.connect_keyboard(None)
        self.report(36,2,95)
        self.advance(350)
        data=self.kb("Timeout")
        self.assertNotIn("'level'",data)
        self.hint("details")
        self.hint("theme")
        self.advance(1349)
        self.quiet()
        self.advance(1350)
        self.query(1)
        self.report(1,1,0)
        self.query(36)
        self.report(36,1,56)
        self.kb("Fresh")
        for cmd in (32,33,34,35,37):
            self.query(cmd)
            self.report(cmd,0)
        self.quiet()

    def test_keyboard_internal(self):
        self.keyboard()
        hw=json.loads(self.hardware.read_text())
        hw["battery"]={"type":"internal"}
        self.hardware.write_text(json.dumps(hw))
        self.start()
        self.connect_keyboard()
        self.kb("Ready")
        self.advance(30000)
        self.hint("battery")
        self.quiet()
        self.hint("theme")
        self.query(36)
        self.report(36,2,95)
        self.assertIn("Charging",self.kb("Fresh"))
        self.assertIn("'battery.internal': <true>",self.snapshot(revision=1))
        self.apply({"battery.saver":True})
        self.snapshot(revision=2)

    def test_keyboard_with_draft_and_reset(self):
        self.panel(auto=True)
        self.keyboard()
        self.start(supervise=True)
        self.connect_keyboard()
        self.query(36)
        self.report(36, 2, 60)
        self.kb("Fresh")
        with subprocess.Popen([CLIENT, "mixed"], env=self.env, stdout=subprocess.PIPE, text=True) as child:
            try:
                self.assertEqual(child.stdout.readline().strip(), "draft")
                self.advance(30000)
                self.raw(51)
                self.snapshot(revision=1)
                self.report(36, 1, 72)
                self.assertEqual(child.stdout.readline().strip(), "confirm")
                self.snapshot(revision=2)
                self.report(36, 2, 81)
                self.assertEqual(child.wait(timeout=9), 0)
            finally:
                if child.poll() is None:
                    child.terminate()
        self.snapshot(revision=3)
        self.assertIn("Charging", self.kb("'level': <uint32 81>"))

    def test_keyboard_device_projection(self):
        self.keyboard()
        self.start()
        self.connect_keyboard()
        self.query(36)
        self.report(36,0,78)
        self.kb("Fresh")
        self.advance(6000)
        with subprocess.Popen([CLIENT,"battery"],env=self.env,stdout=subprocess.PIPE,text=True) as client:
            try:
                self.query(36)
                self.assertEqual(client.stdout.readline().strip(),"battery ready")
                self.report(36,2,95)
                self.assertEqual(client.stdout.readline().strip(),"battery updated")
                self.peer.close()
                self.assertEqual(client.wait(timeout=6),0)
            finally:
                if client.poll() is None:client.terminate()
        self.snapshot(revision=1)
        self.assertFalse(self.backup.exists())

    def test_dcs_transaction(self):
        self.panel()
        reply = self.start()
        self.assertIn("'driver': <'dcs'>", reply)
        self.assertIn("'status': <'Accepted'>", reply)
        self.raw(166)
        before = self.main.read_bytes()
        for problem in ("full", "settings.json"):
            self.fault.write_text(problem)
            self.apply({"display.brightness":50, "display.dim_brightness":15,
                        "sound.volume":20}, error="WriteFailed")
            self.raw(166)
            self.assertEqual(before, self.main.read_bytes())
        self.fault.unlink()
        for second, problem in enumerate(("panel-short", "panel-fail"), 1):
            flag = self.root / problem
            flag.touch()
            self.apply({"display.brightness":50, "display.dim_brightness":15},error="HardwareFailed")
            flag.unlink()
            self.assertEqual(before, self.main.read_bytes())
            self.assertIn("'Failed'", self.snapshot(revision=1))
            # Rapid edits can't become a second physical retry loop.
            self.apply({"display.brightness":50, "display.dim_brightness":15}, error="HardwareFailed")
            self.clock.write_text(str(second * 1000))
            self.wait_display("Accepted", 1)
        self.apply({"display.brightness":50, "display.dim_brightness":15})
        self.raw(128)
        self.snapshot(revision=2)
        self.call("Reset",self.epoch,2)
        self.raw(166)
        self.snapshot(revision=3)

    def test_dcs_readback(self):
        self.panel(readback="hardware")
        self.assertIn("'Verified'",self.start())
        self.apply({"display.brightness":50, "display.dim_brightness":15},error="HardwareFailed")
        self.raw(166)
        self.snapshot(revision=1)
        self.clock.write_text("1000")
        self.wait_display("Verified", 1)
        self.actual.write_text("128\n")
        self.apply({"display.brightness":50,"display.dim_brightness":15})
        self.raw(128)
        self.assertIn("'Verified'",self.snapshot(revision=2))

    def test_pwm_quantization(self):
        self.panel("pwm")
        self.assertIn("'driver': <'pwm'>",self.start())
        self.raw(5)
        self.apply({"display.brightness":50,"display.dim_brightness":15})
        self.raw(4)
        self.snapshot(revision=2)
        self.apply({"display.brightness":5,"display.dim_brightness":2})
        self.raw(1)
        self.snapshot(revision=3)
        self.apply({"display.brightness":10,"display.dim_brightness":3})
        self.raw(1)
        self.snapshot(revision=4)

    def test_panel_rejection(self):
        self.panel()
        base = json.loads(self.hardware.read_text())
        for change in ({"driver":"pwm"},{"model":"other"},{"min_visible_raw":0},
                       {"max_raw":256},{"allow_off":1}):
            hw = json.loads(json.dumps(base))
            hw["display"]["profiles"][0].update(change)
            self.hardware.write_text(json.dumps(hw))
            self.assertIn("UnsupportedPanel",self.start())
            self.stop()
            self.raw(1)
        self.hardware.write_text(json.dumps(base))
        self.power.write_text("4")
        self.assertIn("NotPrepared",self.start())
        self.raw(1)
        self.power.write_text("0")
        self.clock.write_text("1000")
        self.raw(166)
        self.stop()
        (self.link.parent/"other").symlink_to(self.link.resolve())
        self.assertIn("AmbiguousDevice",self.start())
        self.stop()
        (self.link.parent/"other").unlink()
        self.link.unlink()
        self.link.symlink_to(self.root)
        self.assertIn("NoDevice",self.start())

    def test_monitor_input_wake(self):
        self.panel(auto=True)
        self.start(supervise=True)
        main = self.main.read_bytes()
        path = str(self.root / "run/monitor.sock")
        press = bytes([15, 4, 1, 2, 0xff, 0xff, 1, 1])
        release = press[:-1] + bytes([0])
        with socket.socket(socket.AF_UNIX, socket.SOCK_DGRAM) as reports:
            self.clock.write_text("30000")
            self.raw(51)
            for bad in (b"\x0d\x26" + bytes(31), b"\x0d\x25" + bytes(6),
                        b"\x01" + bytes(8), b"\x0f", press[:-1], press + bytes(2),
                        press[:-1] + bytes([2])):
                reports.sendto(bad, path)
            time.sleep(.12)
            self.assertIn("'Dimmed'", self.snapshot(revision=1))
            reports.sendto(press, path)
            self.raw(166)
            self.clock.write_text("59999")
            time.sleep(.08)
            self.assertIn("'Active'", self.snapshot(revision=1))
            self.clock.write_text("60000")
            self.raw(51)  # release may be routed elsewhere; no stuck hold
            self.clock.write_text("330000")
            self.raw(0)
            reports.sendto(release + bytes(1), path)
            self.raw(166)
            self.assertIn("'Active'", self.snapshot(revision=1))
            self.clock.write_text("630000")
            self.raw(0)
            reports.sendto(press, path)
            self.raw(166)
        self.assertEqual(main, self.main.read_bytes())
        self.assertFalse(self.backup.exists())
        self.stop()
        self.assertFalse(Path(path).exists())

    def test_idle_and_wake(self):
        self.panel(auto=True)
        self.start(supervise=True)
        initial = self.main.read_bytes()
        self.raw(166)
        self.clock.write_text("30000")
        self.raw(51)
        self.assertIn("'Dimmed'",self.snapshot(revision=1))
        self.clock.write_text("300000")
        self.raw(0)
        self.assertIn("'Off'",self.snapshot(revision=1))
        self.assertEqual(initial,self.main.read_bytes())
        self.apply({"display.brightness":50,"display.dim_brightness":15})
        self.raw(0)
        (self.root/"held").touch()
        self.raw(128)
        self.clock.write_text("680000")
        self.assertIn("'Active'",self.snapshot(revision=2))
        self.raw(128)
        (self.root/"held").unlink()
        time.sleep(.1)
        self.clock.write_text("710000")
        self.raw(38)
        (self.root/"input").unlink()
        self.raw(128)
        self.assertIn("NoWakeSource",self.snapshot(revision=2))
        self.clock.write_text("1100000")
        self.raw(128)
        self.snapshot(revision=2)

    def test_off_recovery(self):
        self.panel(auto=True)
        self.start(supervise=True)
        self.apply({"display.dim_timeout":0, "display.off_timeout":180})
        self.snapshot(revision=2)
        self.clock.write_text("180000")
        self.raw(0)
        self.stop()
        self.raw(166)
        self.start(revision=2, supervise=True)
        self.raw(166)
        self.apply({"display.off_timeout":0})
        self.clock.write_text("9000000")
        self.snapshot(revision=3)
        self.raw(166)


    def test_hotplug_and_uncertain(self):
        self.panel(auto=True)
        self.start()
        self.raw(166)
        self.link.unlink()
        self.clock.write_text("2000")
        time.sleep(0.2)
        self.assertIn("NoDevice",self.snapshot())
        self.apply({"display.brightness":50,"display.dim_brightness":15})
        self.raw(166)
        self.link.symlink_to(self.brightness.parent)
        self.clock.write_text("4000")
        self.raw(128)
        self.snapshot(revision=2)
        self.fault.write_text("main-sync")
        self.apply({"display.brightness":65,"display.dim_brightness":20},error="CommitUncertain")
        self.snapshot("Uncertain")
        self.raw(144)
        self.fault.unlink()
        time.sleep(2)
        self.snapshot(revision=3)
        self.raw(166)

    def test_invalid_pwm_route(self):
        self.panel("pwm")
        hw=json.loads(self.hardware.read_text())
        profile=hw["display"]["profiles"][0]
        for change in ({"driver":"dcs"},{"driver":"pwm","readback":"hardware"}):
            profile.update(change)
            self.hardware.write_text(json.dumps(hw))
            self.assertIn("UnsupportedPanel",self.start())
            self.stop()
        profile["readback"]="cached"
        self.hardware.write_text(json.dumps(hw))
        compatible = self.root / "sys/firmware/devicetree/base/backlight/compatible"
        compatible.write_bytes(b"simple-panel-dsi\0")
        self.assertIn("NoDevice", self.start())
        self.stop()
        compatible.write_bytes(b"pwm-backlight\0")
        (self.root/"sys/firmware/devicetree/base/backlight/phandle").write_bytes(b"\0\0\1\3")
        self.assertIn("NoDevice",self.start())
        self.stop()
        for reserved in (bytes(4), bytes([255]) * 4):
            (self.root / "sys/firmware/devicetree/base/backlight/phandle").write_bytes(reserved)
            (self.root / "sys/firmware/devicetree/base/dsi@ff640000/panel@0/backlight").write_bytes(reserved)
            self.assertIn("NoDevice", self.start())
            self.stop()
        self.raw(1)

    def test_invalid_dcs_route(self):
        self.panel()
        panel = self.root / "sys/firmware/devicetree/base/dsi@ff640000/panel@0"
        for invalid in (b"pwm-backlight\0", b"simple-panel-dsi", b"simple-panel-dsi\0extra"):
            (panel / "compatible").write_bytes(invalid)
            self.assertIn("NoDevice", self.start())
            self.stop()
        (panel / "compatible").write_bytes(b"simple-panel-dsi\0")
        (panel / "backlight").write_bytes(b"\0\0\1\2")
        self.assertIn("NoDevice", self.start())
        self.raw(1)

    def inspect_display(self, expected):
        # Redirect the inventory's fixed paths only in this test copy.
        script = Path(__file__).resolve().parents[3] / "tools/inspect-display.sh"
        source = script.read_text().replace("/sys/", "$PWD/sys/").replace("/etc/", "$PWD/etc/")
        result = subprocess.run(["sh", "-c", source], cwd=self.root, text=True,
                                capture_output=True, timeout=5, env=self.env)
        self.assertEqual(result.returncode, expected, result.stdout + result.stderr)
        self.raw(1)

    def test_stock_dcs_inventory(self):
        self.panel()
        self.inspect_display(0)
        self.power.write_text("4\n")
        self.inspect_display(1)
        self.power.write_text("0\n")
        (self.root / "sys/firmware/devicetree/base/dsi@ff640000/panel@0/backlight").touch()
        self.inspect_display(1)

    def test_stock_pwm_inventory(self):
        self.panel("pwm")
        self.inspect_display(0)
        pwm = self.root / "sys/firmware/devicetree/base/backlight"
        (pwm / "compatible").write_bytes(b"wrong\0")
        self.inspect_display(1)
        (pwm / "compatible").write_bytes(b"pwm-backlight\0")
        (pwm / "phandle").write_bytes(bytes(4))
        self.inspect_display(1)

    def test_stop_off_during_transient_failure(self):
        self.panel(auto=True)
        shutil.copyfile(HARDWARE, self.hardware)
        for problem in ("write", "power"):
            with self.subTest(problem=problem):
                self.clock.write_text("0")
                self.start(supervise=True)
                self.raw(166)
                before = self.main.read_bytes()
                self.clock.write_text("300000")
                self.raw(0)
                self.assertIn("'Off'", self.snapshot(revision=1))
                if problem == "write":
                    (self.root / "panel-fail").touch()
                else:
                    self.power.write_text("4")
                    self.clock.write_text("301000")
                    self.wait_display("Waiting", 1)
                # Neither the first restore nor the next probe can be
                # relied on. No display worker remains after shutdown.
                self.process.terminate()
                time.sleep(.25)
                if problem == "write":
                    (self.root / "panel-fail").unlink()
                else:
                    self.power.write_text("0")
                self.assertEqual(self.process.wait(5), 0)
                self.process = None
                self.raw(166)
                self.assertEqual(self.main.read_bytes(), before)
                self.assertFalse(self.backup.exists())

    def test_shutdown_does_not_claim_failed_rescue(self):
        self.panel(auto=True)
        self.start(supervise=True)
        self.clock.write_text("300000")
        self.raw(0)
        self.assertIn("'Off'", self.snapshot(revision=1))
        (self.root / "panel-fail").touch()
        self.process.terminate()
        self.assertEqual(self.process.wait(5), 3)
        self.process = None
        (self.root / "panel-fail").unlink()
        self.start(revision=1, supervise=True)
        self.raw(166)

    def test_bus_loss_while_off(self):
        self.panel(auto=True)
        # Never stop the session/system bus. Own an isolated disposable bus
        # for this one off -> connection closed -> visibility scenario.
        with subprocess.Popen(["dbus-daemon", "--session", "--nofork", "--print-address=1"],
                              text=True, stdout=subprocess.PIPE) as bus:
            try:
                address = bus.stdout.readline().strip()
                self.assertTrue(address.startswith("unix:"))
                env = dict(self.env, PGS_TEST_BUS_ADDRESS=address)
                self.process = subprocess.Popen([DAEMON, "--supervise"], env=env)
                self.raw(166)
                before = self.main.read_bytes()
                self.clock.write_text("300000")
                self.raw(0)
            finally:
                bus.terminate()
                bus.wait(5)
        self.assertEqual(self.process.wait(6), 0)
        self.process = None
        self.raw(166)
        self.assertEqual(before, self.main.read_bytes())
        self.assertFalse(self.backup.exists())

    def test_guard_recovery(self):
        self.panel(auto=True)
        self.process = subprocess.Popen([DAEMON,"--supervise"],env=self.env)
        self.raw(166)
        self.snapshot(revision=1)
        first=self.epoch
        self.clock.write_text("300000")
        self.raw(0)
        pid=self.process.pid
        children=Path(f"/proc/{pid}/task/{pid}/children").read_text().split()
        self.assertEqual(len(children),1)
        os.kill(int(children[0]),9)
        self.raw(144)
        self.raw(166)
        self.snapshot(revision=1)
        self.assertNotEqual(self.epoch,first)

    def test_panel_tool(self):
        self.panel()
        tool=DAEMON.parent / "settings-panel-check"
        # The optional tool is built by the isolated host test target only.
        subprocess.run([tool,"--exercise-191"],env=self.env,check=True,timeout=5)
        self.raw(1)
        for mode in ("--low-191", "--blank-191"):
            self.assertNotEqual(subprocess.run([tool,mode],env=self.env,timeout=5).returncode,0)
        self.brightness.write_text("128\n")
        for mode in ("--low-191","--blank-191"):
            subprocess.run([tool,mode],env=self.env,check=True,timeout=5)
            self.raw(128)
        with subprocess.Popen([tool,"--blank-191"],env=self.env,stdout=subprocess.PIPE) as exercise:
            self.raw(0)
            exercise.kill()
            exercise.wait(3)
        self.raw(128)
        self.start()
        self.assertNotEqual(subprocess.run([tool,"--exercise-191"],env=self.env,timeout=5).returncode,0)
        self.raw(166)
        self.stop()
        self.model.write_text("PhageStudio EScreen 2.29\0")
        self.assertNotEqual(subprocess.run([tool,"--exercise-191"],env=self.env,timeout=5).returncode,0)
        self.raw(166)

    def test_firmware_profile(self):
        self.panel()
        shutil.copyfile(HARDWARE, self.hardware)
        r = self.start(supervise=True)
        self.assertIn("'driver': <'dcs'>", r)
        self.assertIn("'readback': <'cached'>", r)
        self.assertIn("'can_off': <true>", r)
        self.raw(166)
        before = self.main.read_bytes()
        self.clock.write_text("30000")
        self.raw(64)
        self.clock.write_text("299999")
        time.sleep(.08)
        self.assertIn("'Dimmed'", self.snapshot(revision=1))
        self.clock.write_text("300000")
        self.raw(0)
        self.assertIn("'Off'", self.snapshot(revision=1))
        with socket.socket(socket.AF_UNIX, socket.SOCK_DGRAM) as reports:
            reports.sendto(bytes([15, 4, 1, 2, 0, 0, 1, 1]), str(self.root / "run/monitor.sock"))
        self.raw(166)
        self.assertIn("'Active'", self.snapshot(revision=1))
        self.assertEqual(before, self.main.read_bytes())
        self.assertFalse(self.backup.exists())
        # Firmware permission must not override the user's Never setting.
        self.apply({"display.off_timeout": 0})
        self.clock.write_text("600000")
        self.raw(64)
        self.assertIn("'Dimmed'", self.snapshot(revision=2))
        self.apply({"display.off_timeout": 300})
        self.raw(0)
        self.stop()
        self.raw(166)
        # The profile is not portable to a different board or to a
        # malformed DT model. Never use display size as a fallback.
        for model in ("PhageStudio EScreen 2.29\0", "PhageStudio EScreen 1.91", "PhageStudio EScreen 1.91\0X\0"):
            self.model.write_text(model)
            self.assertIn("UnsupportedPanel", self.start())
            self.stop()
            self.raw(166)

    def test_transient_blank_preserves_deadline(self):
        self.panel(auto=True)
        self.start(supervise=True)
        self.power.write_text("4")
        self.clock.write_text("29000")
        self.wait_display("Waiting",1)
        self.power.write_text("0")
        self.clock.write_text("30000")
        self.raw(51)
        self.assertIn("Dimmed",self.snapshot(revision=1))
        self.clock.write_text("300000")
        self.raw(0)
        self.assertFalse(self.backup.exists())

    def test_off_requires_foreground(self):
        self.panel(auto=True)
        legacy = self.root / "legacy"
        legacy.touch()
        self.assertIn("NoForeground", self.start(supervise=True))
        self.clock.write_text("300000")
        self.raw(51)
        self.assertIn("'can_off': <false>", self.snapshot())
        legacy.unlink()
        self.raw(0)
        legacy.touch()
        self.raw(166)
        self.assertIn("NoForeground", self.snapshot(revision=1))
        self.assertFalse(self.backup.exists())

    def test_zero_never_verified(self):
        self.panel(auto=True, readback="hardware")
        self.assertIn("Verified", self.start(supervise=True))
        self.clock.write_text("300000")
        self.raw(0)
        reply = self.wait_display("Accepted", 1)
        self.assertIn("'Off'", reply)
        self.assertNotIn("observed_raw",reply)
        (self.root / "held").touch()
        self.raw(166)
        self.wait_display("Verified", 1)

    def test_no_guard(self):
        # The test daemon must obey the production interlock as well.
        self.panel(auto=True)
        self.assertIn("NoGuard", self.start())
        self.clock.write_text("301000")
        self.raw(51)
        self.assertIn("'can_off': <false>", self.snapshot(revision=1))
        self.assertFalse(self.backup.exists())

    def test_pwm_same_step(self):
        self.panel("pwm", auto=True)
        self.start(supervise=True)
        self.apply({"display.brightness": 10, "display.dim_brightness": 3})
        self.raw(1)
        self.clock.write_text("30000")
        reply = self.snapshot(revision=2)
        self.assertIn("'can_dim': <false>", reply)
        self.assertIn("SameLevel", reply)
        self.clock.write_text("300000")
        self.raw(0)
        self.apply({"display.off_timeout": 0})
        self.raw(1)
        self.assertIn("'Active'", self.snapshot(revision=3))

    def test_no_trusted_brightness(self):
        self.panel()
        self.system.mkdir(parents=True)
        self.marker.write_text("1")
        self.brightness.write_text("190\n")
        self.assertIn("NoTrustedPreferences", self.start("NeedsReset", 0))
        self.raw(190)
        self.clock.write_text("5000")
        time.sleep(.1)
        self.raw(190)
        self.assertFalse(self.main.exists())
        self.call("Reset", self.epoch, 0)
        self.raw(166)
        self.snapshot(revision=1)

    def test_no_wake_source(self):
        self.panel(auto=True)
        (self.root/"input").unlink()
        self.assertIn("NoWakeSource",self.start(supervise=True))
        self.clock.write_text("330000")
        time.sleep(.12)
        self.raw(166)
        (self.root/"input").touch()
        (self.root/"busy").touch()
        time.sleep(.12)
        self.clock.write_text("700000")
        self.raw(51)
        self.assertIn("'can_off': <false>",self.snapshot())
        self.assertFalse(self.backup.exists())

    def test_migrate(self):
        self.legacy.parent.mkdir(parents=True)
        self.legacy.write_text('{"display":{"brightness":50},"sound":{"volume":30},"battery":{"saver":true}}')
        self.start(revision=1)
        p = json.loads(self.main.read_text())
        self.assertEqual(p["display"], json.loads(FACTORY.read_text())["display"])
        self.assertEqual(p["sound"]["volume"], 30)
        self.assertTrue(p["battery"]["saver"])
        self.assertEqual(self.marker.read_text(), "1")
        old = self.main.stat().st_ino
        self.legacy.write_text('{"sound":{"volume":70}}')
        self.marker.unlink()
        self.start(revision=1)
        self.assertEqual(self.marker.read_text(), "1")
        self.legacy.unlink()
        self.start(revision=1)
        self.assertEqual(self.main.stat().st_ino, old)
        self.assertEqual(json.loads(self.main.read_text()), p)

    def test_invalid_legacy(self):
        self.legacy.parent.mkdir(parents=True)
        self.legacy.write_text('{"sound":{"volume":30,"volume":10}}')
        self.assertIn("InvalidLegacy", self.start())
        self.assertEqual(json.loads(self.main.read_text())["sound"]["volume"], 45)
        self.stop()
        self.main.unlink()
        self.marker.unlink()
        self.legacy.write_text('{"display":{"brightness":5,"dim_brightness":2},"sound":{"volume":20}}')
        self.start()
        self.assertEqual(json.loads(self.main.read_text())["display"]["brightness"], 5)

    def test_contract(self):
        self.start(revision=1)
        initial = self.main.stat().st_ino
        self.apply({"sound.volume":45})
        for change in ["{}", "{'sound.muted': <uint32 1>}", "{'sound.volume': <45>}",
                       "{'sound.muted': <false>, 'sound.muted': <true>}", {"revision":2},
                       {"display.brightness":50}, {"display.brightness":0, "display.dim_brightness":1},
                       {"display.brightness":101,"display.dim_brightness":20}, {"display.dim_brightness":40},
                       {"display.dim_timeout":180,"display.off_timeout":180}, {"display.off_timeout":60},
                       {"display.dim_timeout":26}, {"sound.volume":101}, {"sound.volume":44,"sound.muted":True}]:
            self.apply(change, error="InvalidChange")
        self.apply({"battery.saver":True}, error="AccessDenied")
        self.assertEqual(self.main.stat().st_ino, initial)
        self.assertFalse(self.backup.exists())
        self.apply({"display.off_timeout":0,"display.dim_timeout":0,"sound.volume":100})
        self.snapshot(revision=2)
        self.apply({"display.off_timeout":1800,"display.dim_timeout":180,"display.dim_brightness":60,
                    "display.brightness":100,"sound.prompt_tones":False})
        self.snapshot(revision=3)
        self.assertEqual(json.loads(self.main.read_text())["display"]["off_timeout"], 1800)
        self.assertEqual(self.main.stat().st_mode & 0o777, 0o600)
        self.assertEqual(self.system.stat().st_mode & 0o777, 0o700)

    def test_signal_and_noop(self):
        self.start()
        # Wait for monitor subscription before editing; output contains keys, not values.
        with subprocess.Popen(["stdbuf", "-oL", "gdbus", "monitor", "--address", ADDRESS,
                               "--dest", BUS, "--object-path", "/com/pgs/Settings1"],
                              stdout=subprocess.PIPE, text=True, env=self.env) as monitor:
            try:
                self.assertIn(BUS, monitor.stdout.readline())
                self.assertIn(BUS, monitor.stdout.readline())
                self.apply({"sound.volume":45})
                self.apply({"sound.muted":True, "sound.volume":46}, error="InvalidChange")
                self.apply({"display.brightness":50, "display.dim_brightness":15, "sound.muted":False})
                self.apply({"sound.volume":45}, error="Conflict")
                self.snapshot(revision=2)
                self.apply({"sound.muted":True})
                self.snapshot(revision=3)
                time.sleep(0.1)
            finally:
                monitor.terminate()
            lines = monitor.stdout.read().splitlines()
            self.assertEqual(len(lines), 2, lines)
            self.assertIn("uint32 2, ['display.brightness', 'display.dim_brightness']", lines[0])
            self.assertIn("uint32 3, ['sound.muted']", lines[1])

    def test_hardware_and_reset_template(self):
        self.hardware.write_text('{"battery":{"type":"internal","type":"shared"}}')
        reply=self.start()
        self.assertIn("'battery.internal': <false>",reply)
        self.assertIn("'microphone.policy_valid': <false>",reply)
        self.apply({"sound.volume":25})
        self.snapshot(revision=2)
        before=self.main.read_bytes(),self.backup.read_bytes()
        self.factory.write_text("{}")
        self.call("Reset",self.epoch,2,error="ReadOnly")
        self.assertIn("InvalidDefaults",self.snapshot("ReadOnly",2))
        self.assertEqual(before,(self.main.read_bytes(),self.backup.read_bytes()))

    def test_mount_replacement(self):
        self.start()
        old=self.epoch
        self.system.rename(self.root / "prior")
        self.system.mkdir()
        self.apply({"sound.volume":15},error="ReadOnly")
        time.sleep(2)
        self.snapshot(revision=1)
        self.assertNotEqual(old,self.epoch)
        self.call("Reset",old,1,error="Conflict")
        self.assertEqual((self.root / "prior/settings.json").read_bytes(),self.main.read_bytes())

    def test_permissions_and_versions(self):
        self.start()
        self.assertNotEqual(subprocess.run([DAEMON], env=self.env, timeout=3).returncode, 0)
        for i in range(1,7):
            self.apply({"sound.volume":5*i})
            self.snapshot(revision=i+1)
        self.apply({"display.brightness":50,"display.dim_brightness":15})
        self.apply({"sound.volume":40}, error="Conflict")
        self.apply({"sound.volume":30}, error="Conflict")
        self.snapshot(revision=8)
        self.apply({"sound.volume":40})
        self.assertIn("'display.brightness': <uint32 50>", self.snapshot(revision=9))
        stale = self.epoch
        self.start(revision=9)
        self.call("Reset", stale, 9, error="Conflict")
        (self.root / "deny-apply").touch()
        self.assertIn("@as [], true", self.snapshot())
        self.apply({"sound.volume":0}, error="AccessDenied")
        (self.root / "deny-reset").touch()
        self.assertIn("@as [], false", self.snapshot())
        self.call("Reset", self.epoch, 9, error="AccessDenied")

    def test_recovery(self):
        self.start()
        sentinels = [self.root / "userdata/pgs/apps/nes/save", self.system / "private/credentials",
                     self.root / "userdata/pgs/apps/menu/config.json", self.legacy]
        for path in sentinels:
            path.parent.mkdir(parents=True, exist_ok=True)
            path.write_bytes(b"unchanged")
        self.apply({"sound.volume":10})
        self.snapshot(revision=2)
        self.apply({"sound.muted":True})
        self.stop()
        self.main.write_text("{")
        self.assertIn("'backup'", self.start("Recovered", 2))
        self.assertEqual(self.main.read_text(), "{")
        self.call("Reset", self.epoch, 2)
        self.snapshot(revision=3)
        self.assertFalse(self.backup.exists())
        for path in sentinels:
            self.assertEqual(path.read_bytes(), b"unchanged")
        self.stop()
        self.main.write_text('{"schema_version":1}')
        self.start("NeedsReset",0)
        self.apply({"sound.volume":45},error="ReadOnly")
        self.call("Reset",self.epoch,0)
        self.snapshot(revision=1)
        self.stop()
        shutil.copyfile(self.main,self.backup)
        self.start()
        self.call("Reset",self.epoch,1)
        self.snapshot(revision=1)
        self.assertFalse(self.backup.exists())
        self.stop()
        self.main.unlink()
        self.start("NeedsReset",0)

    def test_protection(self):
        self.start()
        self.stop()
        original = self.main.read_text()
        self.backup.write_text(original)
        for bad in [original.replace('"schema_version":1','"schema_version":2'),
                    original.replace('"display":{','"display":{"future":true,')]:
            self.main.write_text(bad)
            self.assertIn("UnsupportedSchema", self.start("ReadOnly"))
            self.call("Reset",self.epoch,self.rev,error="ReadOnly")
            self.stop()
            self.assertEqual(self.main.read_text(),bad)
        self.main.write_text(original)
        self.backup.write_text(bad)
        self.assertIn("UnsupportedSchema", self.start("ReadOnly"))
        self.stop()
        self.backup.unlink()
        self.main.write_text(original.replace('"revision":1','"revision":4294967294'))
        self.start(revision=4294967294)
        self.apply({"sound.volume":35})
        self.snapshot("ReadOnly",4294967295)
        self.start("ReadOnly",4294967295)
        self.stop()
        self.main.write_text(original)
        self.factory.write_text(original)
        self.assertIn("InvalidDefaults", self.start("ReadOnly",1))
        self.stop()
        self.factory.write_text("{")
        self.main.unlink()
        self.backup.unlink()
        self.assertIn("'none'",self.start("ReadOnly",0))

    def test_malformed(self):
        self.start()
        self.stop()
        p = self.main.read_bytes()
        for invalid in [b'{', p+b'garbage', p+b'\0', p+b' '*65536,
                        p.replace(b'"muted":false', b'"muted":true,"muted":false'),
                        p.replace(b'"volume"',br'"volume\u0000"'), p.replace(b':45',b':045'),
                        p.replace(b':45',b':45.0000000000000000001'),p.replace(b':45',b':40.5'),
                        p.replace(b':45',b':"45"'),p.replace(b'"revision":1',b'"revision":4294967296')]:
            self.main.write_bytes(invalid)
            self.start("NeedsReset",0)
            self.stop()

    def test_paths(self):
        self.fault.write_text("nomount")
        self.assertIn("NoMount", self.start("ReadOnly"))
        self.assertFalse(self.system.exists())
        self.fault.unlink()
        time.sleep(2)
        self.snapshot(revision=1)
        self.stop()
        self.fault.write_text("readonly")
        self.start("ReadOnly",1)
        self.stop()
        self.fault.unlink()
        self.marker.write_text("0")
        self.assertIn("InvalidMarker", self.start("ReadOnly"))
        self.stop()
        self.marker.write_text("1")
        self.main.rename(self.root / "sentinel")
        for link in (os.symlink, os.link):
            link(self.root / "sentinel", self.main)
            self.start("ReadOnly")
            self.stop()
            self.main.unlink()
        self.marker.unlink()
        self.legacy.parent.mkdir(parents=True)
        self.legacy.symlink_to(self.root / "sentinel")
        self.assertIn("LegacyError", self.start("ReadOnly"))
        self.assertFalse(self.main.exists())

    def test_io(self):
        self.start()
        first = self.main.read_bytes()
        for failure in ("full","file-sync","close","settings.bak","aux-sync","settings.json"):
            self.fault.write_text(failure)
            self.apply({"sound.volume":10},error="WriteFailed")
            self.assertEqual(self.main.read_bytes(),first)
            self.snapshot(revision=1)
        self.fault.write_text("short")
        self.apply({"sound.volume":10})
        self.snapshot(revision=2)
        self.assertEqual(self.backup.read_bytes(),first)
        old = self.epoch
        self.fault.write_text("main-sync")
        self.apply({"sound.volume":20},error="CommitUncertain")
        self.snapshot("Uncertain",2)
        self.call("Reset",self.epoch,2,error="CommitUncertain")
        self.fault.unlink()
        time.sleep(2)
        self.snapshot(revision=3)
        self.assertNotEqual(self.epoch,old)

    def test_crash(self):
        for step in ("settings.bak","aux-sync","settings.json","main-sync"):
            self.start(revision=1)
            self.fault.write_text(step)
            (self.root / "crash").touch()
            self.apply({"sound.volume":15},error="NoReply")
            self.assertEqual(self.process.wait(3),77)
            self.process=None
            self.fault.unlink()
            self.start(revision=2 if step=="main-sync" else 1)
            self.stop()

    def test_device(self):
        hw=json.loads(self.hardware.read_text())
        hw["battery"]={"type":"internal","models":["another model"]}
        self.hardware.write_text(json.dumps(hw))
        self.assertIn("'battery.internal': <false>",self.start())
        self.stop()
        hw["battery"]["models"]=[self.model.read_text().rstrip("\0")]
        self.hardware.write_text(json.dumps(hw))
        self.start()
        self.apply({"battery.warning_percent":40},error="InvalidChange")
        subprocess.run([CLIENT],env=self.env,check=True,timeout=15)
        self.assertFalse(self.backup.exists())
        self.assertFalse(self.legacy.exists())
        with subprocess.Popen([CLIENT,"restart"],env=self.env,stdout=subprocess.PIPE,text=True) as client:
            self.assertEqual(client.stdout.readline().strip(),"watching")
            self.stop()
            self.assertEqual(client.stdout.readline().strip(),"offline")
            self.start()
            self.assertEqual(client.wait(5),0)
        rev=self.rev
        (self.root / "drop-reply").touch()
        subprocess.run([CLIENT,"timeout"],env=self.env,check=True,timeout=10)
        self.snapshot(revision=rev+1)


if __name__ == "__main__":
    unittest.main(argv=[sys.argv[0]],verbosity=2)
