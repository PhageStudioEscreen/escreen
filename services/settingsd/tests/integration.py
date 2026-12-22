"""Exercise real GDBus dispatch and the headless device UI on a disposable bus."""
import json
import os
from pathlib import Path
import re
import shutil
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
        shutil.copyfile(HARDWARE, self.hardware)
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

    def start(self, state="Ready", revision=None):
        self.stop()
        self.process = subprocess.Popen([DAEMON], env=self.env)
        subprocess.run(["gdbus", "wait", "--address", ADDRESS, "--timeout", "3", BUS],
                       check=True, timeout=5, env=self.env)
        return self.snapshot(state, revision)

    def apply(self, changes, **kwargs):
        if isinstance(changes, dict):
            changes = "{" + ", ".join(f"'{k}': <{str(v).lower() if type(v) is bool else 'uint32 '+str(v)}>"
                                       for k, v in changes.items()) + "}"
        return self.call("Apply", self.epoch, self.rev, changes, **kwargs)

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
