"""Setting against real pgs-pkg workers, signed fixtures and a disposable device root."""
import fcntl
import json
import os
from pathlib import Path
import select
import shutil
import subprocess
import sys
import unittest

ROOT = Path(__file__).resolve().parents[3]
sys.path.insert(0, str(ROOT))
from tools.tests import test_deployment, test_development
from pgs_pkg import deployment, formats, install, local


def environment(root):
    (root / ".setting-package-test").touch()
    return dict(os.environ, HOME=str(root.parent), PGS_PKG_ROOT=str(root),
                PGS_DATA_DIR=str(root / "userdata/pgs"), PGS_SHARE_DIR=str(root / "usr/lib/pgs"),
                PGS_PKG_BIN=str(ROOT / "tools/pgs-pkg"))


class PackageFlow(unittest.TestCase):
    def setUp(self):
        # Reuse the CLI tests' private lab publisher, synthetic ARM objects and package builder.
        self.dev = test_deployment.Deployment()
        self.addCleanup(self.dev.doCleanups)
        self.dev.setUp()
        self.env = environment(self.dev.root)
        self.inbox = self.dev.root / "userdata/pgs/inbox"
        self.inbox.mkdir(parents=True)
        self.local = self.inbox / "Clock package.pgsapp"
        self.feed = self.dev.work / "index.json"
        config = formats.load(self.dev.config)
        config["official_enabled"] = False  # never contact any network source
        config["sources"][0]["url"] = str(self.feed)
        self.dev.config.write_text(json.dumps(config))
        self.revision = 0
        self.app = self.dev.apps / "clock"
        self.previous = self.dev.apps / ".previous-clock"
        self.library = self.dev.apps.parent / "libs/pgs_core/0.1.1" / test_deployment.SONAME
        self.service = self.dev.root / "usr/share/dbus-1/services/com.pgsapp.clock.service"
        self.save = self.dev.root / "userdata/pgs/apps/clock/config.json"
        self.save.parent.mkdir(parents=True)
        self.save.write_text('{"keep":true}')

    def driver(self, action, version="", previous="-"):
        result = subprocess.run([DRIVER, "clock", action, version, previous], env=self.env,
                                capture_output=True, text=True, timeout=30)
        self.assertEqual(result.returncode, 0, (action, result.stdout, result.stderr))

    def send(self, version, extra=b""):
        pick = self.dev.package(version, extra)
        return self.dev.inbox / (pick.removeprefix("install:") + ".pgsapp")

    def publish(self, version):
        package = self.dev.work / "clock.pgsapp"
        shutil.copyfile(self.send(version), package)
        shutil.copy(self.dev.runtime, self.dev.work)
        record, digest, size = local.read_package(package)
        asset = dict(file=package.name, url=package.name, bytes=size, sha256=digest,
                     unpacked_bytes=record["unpacked_bytes"])
        self.revision += 1
        index = dict(format=formats.FORMAT, target=formats.TARGET, revision=self.revision, source="lab",
                     apps=[dict(manifest=record["manifest"], asset=asset)], libraries=[self.dev.lib])
        formats.sign(index, self.dev.key)
        self.feed.write_text(json.dumps(index))

    def board_install(self, version, verified="installed"):
        # This is the same locked deploy workflow used by the other endpoint.
        result = self.dev.apply(self.dev.plan(self.dev.package(version)))
        self.assertEqual(result["verified"], verified)

    def interleave(self, action, version, previous, incoming, verified):
        # Interleave a real second writer between Setting's plan and apply.
        with subprocess.Popen([DRIVER, "clock", action, version, previous], env=self.env,
                              stdin=subprocess.PIPE, stdout=subprocess.PIPE, text=True) as proc:
            try:
                self.assertTrue(select.select([proc.stdout], [], [], 15)[0])
                self.assertEqual(proc.stdout.readline().strip(), "planned")
                self.board_install(incoming, verified)
                proc.communicate("y", timeout=15)
                self.assertEqual(proc.returncode, 0)
            finally:
                if proc.poll() is None:
                    proc.kill()

    def test_local_install_stale_plan_rollback_and_uninstall(self):
        package = self.send("0.1.0")
        shutil.copyfile(package, self.local)
        self.driver("no-lib")
        shutil.copy(self.dev.runtime, self.inbox)
        # Change only the signature. Keep a recognizable publisher and valid ZIP.
        damaged = bytearray(package.read_bytes())
        sig = damaged.index(b'"signature":"') + len(b'"signature":"')
        damaged[sig] = ord("B") if damaged[sig] == ord("A") else ord("A")
        self.local.write_bytes(damaged)
        self.driver("invalid")
        self.assertFalse(self.app.exists())
        shutil.copyfile(package, self.local)
        self.driver("local", "0.1.0")
        before = deployment.tree_id(self.app)
        self.driver("cancel", "0.1.0")
        self.assertEqual(deployment.tree_id(self.app), before)
        with (self.dev.root / "userdata/pgs/cache/.lock").open("rb") as lock:
            fcntl.flock(lock, fcntl.LOCK_EX)
            self.driver("busy")

        self.interleave("stale", "0.1.0", "-", "0.2.0", "installed")
        self.assertEqual(formats.load(self.app / "info.json")["version"], "0.2.0")
        # A valid directory name and rollback choice cannot authorize a different manifest ID.
        info = self.previous / "info.json"
        saved, mode = info.read_bytes(), info.stat().st_mode
        info.chmod(0o644)
        info.write_text(json.dumps(dict(formats.load(info), id="unrelated")))
        self.driver("wrong-id", "0.1.0")
        info.write_bytes(saved)
        info.chmod(mode)
        runtime = self.library.read_bytes()
        self.library.unlink()
        self.driver("bad-runtime", "0.1.0")
        self.library.write_bytes(runtime)
        self.driver("rollback", "0.1.0")
        self.assertEqual(deployment.tree_id(self.app), before)
        self.driver("uninstall", "0.1.0")
        self.assertFalse(self.app.exists() or self.previous.exists() or self.service.is_symlink())
        self.assertEqual(self.save.read_text(), '{"keep":true}')
        self.assertEqual(self.library.read_bytes(), runtime)

    def test_catalog_signature_and_ordinary_install(self):
        self.publish("0.1.0")
        signed = self.feed.read_bytes()
        bad = formats.load(self.feed)
        bad["revision"] += 1
        self.feed.write_text(json.dumps(bad))
        self.driver("signature")
        self.assertFalse(self.app.exists())
        self.feed.write_bytes(signed)
        self.driver("catalog", "0.1.0")
        self.assertEqual(formats.load(self.app / ".pgs-origin.json")["method"], "repository")
        shutil.copyfile(self.send("0.1.0", b"distinct"), self.local)
        self.driver("conflict", "0.1.0")

    def test_backup_only_offline_restore(self):
        self.board_install("0.8.0-dev")
        self.board_install("0.9.0-dev")
        before = deployment.tree_id(self.app), deployment.tree_id(self.previous), self.service.lstat().st_ino
        self.publish("0.1.0")
        self.driver("download", "0.1.0", "")
        self.assertNotIn("original", deployment.execute(self.dev.root, dict(action="inventory"))["items"][0])
        self.driver("catalog", "0.1.0", "")
        shutil.copyfile(self.send("0.1.0", b"distinct"), self.local)
        self.driver("conflict", "0.1.0", "0.1.0")
        self.publish("0.1.3")
        self.driver("catalog", "0.1.3", "0.1.0")
        shutil.copyfile(self.send("0.1.1"), self.local)
        self.driver("downgrade", "0.1.1", "0.1.3")
        self.assertEqual((deployment.tree_id(self.app), deployment.tree_id(self.previous),
                          self.service.lstat().st_ino), before)
        self.feed.unlink()
        self.local.unlink()
        shutil.rmtree(self.dev.root / "userdata/pgs/cache/packages")
        original = self.dev.apps / ".original-clock/resources/defaults.json"
        defaults, mode = original.read_bytes(), original.stat().st_mode
        original.chmod(0o644)
        original.write_text('{"altered":true}')
        original.chmod(mode)
        self.driver("bad-original", "0.1.1")
        self.assertEqual(deployment.tree_id(self.app), before[0])
        original.chmod(0o644)
        original.write_bytes(defaults)
        original.chmod(mode)
        self.driver("restore", "0.1.1")
        self.assertEqual(self.save.read_text(), '{"keep":true}')
        self.assertEqual(deployment.tree_id(self.previous), before[0])

    def test_backup_changed_after_download(self):
        self.board_install("0.9.0-dev")
        self.publish("0.1.3")
        self.interleave("stale-offer", "0.1.3", "", "0.1.0", "backed_up")
        active, = deployment.execute(self.dev.root, dict(action="inventory"))["items"]
        self.assertEqual((active["version"], active["original"]["version"]), ("0.9.0-dev", "0.1.0"))

    def test_writers_between_last_inventory_and_install_lock(self):
        self.board_install("0.8.0-dev")
        self.board_install("0.9.0-dev")
        before = deployment.tree_id(self.app), deployment.tree_id(self.previous), self.service.lstat().st_ino
        shutil.copyfile(self.send("0.1.3"), self.local)
        self.interleave("race-local", "0.1.3", "", "0.1.0", "backed_up")
        self.assertEqual(self.dev.plan("restore:clock")["version"], "0.1.0")
        self.publish("0.1.4")
        self.interleave("race-source", "0.1.4", "0.1.0", "0.1.2", "backed_up")
        self.assertEqual(self.dev.plan("restore:clock")["version"], "0.1.2")
        self.assertEqual((deployment.tree_id(self.app), deployment.tree_id(self.previous),
                          self.service.lstat().st_ino), before)
        self.assertEqual(self.save.read_text(), '{"keep":true}')

    def test_local_first_backup_and_protected_slot(self):
        self.board_install("0.9.0-dev")
        shutil.copyfile(self.send("0.1.0"), self.local)
        self.driver("local", "0.1.0", "")
        self.driver("restore", "0.1.0")
        self.board_install("0.9.1-dev")
        # The generic list can include .previous even when it is the protected release.
        self.driver("restore", "0.1.0", "protected")


class DevIteration(unittest.TestCase):
    def test_same_label_different_content(self):
        from escreen_cli import development
        from types import SimpleNamespace
        from unittest.mock import patch

        dev = test_development.Grants()
        self.addCleanup(dev.doCleanups)
        dev.setUp()
        first = dev.build("template", "0.1.1-dev")
        dev.grant(first)
        shutil.copy(next(first.glob("*.pgslib")), dev.inbox)
        dev.install(dev.stage(first))
        old = deployment.tree_id(dev.apps / "template")
        (dev.share / "apps/template/resources/defaults.json").write_text('{"next":true}')
        second = dev.home / "second"
        with patch.dict(os.environ, HOME=str(dev.home)):
            development.dev_package(SimpleNamespace(app="template", out=second, root=dev.home / "stage",
                                                    legacy_app_key=False, revision=None))
        dev.install(dev.stage(second))
        self.assertNotEqual(deployment.tree_id(dev.apps / "template"), old)
        subprocess.run([DRIVER, "template", "rollback", "0.1.1-dev", "-"], env=environment(dev.root),
                       timeout=30, check=True)
        self.assertEqual(deployment.tree_id(dev.apps / "template"), old)


if __name__ == "__main__":
    if not hasattr(install.Packages, "install_target"):
        print("Skipped: pgs-pkg lacks backup-only support (EScreen #24)")
        sys.exit(77)
    DRIVER = Path(sys.argv.pop(1)).resolve(strict=True)
    unittest.main()
