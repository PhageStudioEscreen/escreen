"""Real CLI interleavings on disposable devices. No real trust, network or timing races."""
import fcntl
import json
import os
from pathlib import Path
import shutil
import subprocess
from types import SimpleNamespace
import unittest
from unittest.mock import patch

from tools.tests import test_deployment, test_development
from pgs_pkg import deployment, formats, install, install_plan, local

CLI = test_deployment.TOOLS/"pgs-pkg"


class InstallPlan(unittest.TestCase):
    def setUp(self):
        self.device = d = test_deployment.Deployment()
        self.addCleanup(d.doCleanups)
        d.setUp()
        self.root = d.root
        self.inbox = d.root/"userdata/pgs/inbox"
        self.inbox.mkdir(parents=True)
        self.file = self.inbox/"Clock package.pgsapp"
        self.live = d.apps/"clock"
        self.previous = d.apps/".previous-clock"
        self.original = d.apps/".original-clock"
        self.library = d.apps.parent/"libs/pgs_core/0.1.1"/test_deployment.SONAME
        self.service = d.root/"usr/share/dbus-1/services/com.pgsapp.clock.service"
        self.cache = d.root/"userdata/pgs/cache"
        self.feed = d.work/"index.json"
        config = formats.load(d.config)
        config["sources"][0]["url"] = str(self.feed)
        d.config.write_text(json.dumps(dict(config, official_enabled=False)))
        data = self.root/"userdata/pgs/apps/clock"
        data.mkdir(parents=True)
        (data/"config.json").write_text('{"keep":1}')
        (data/"save").write_bytes(b"progress")
        self.revision = 0

    def snapshot(self):
        # Include replaced-but-byte-identical files, service links, all slots,
        # installed libraries and personal data. Cache/inbox are not live state.
        state = {}
        for root in (self.root/"usr", self.root/"userdata/pgs/apps", self.root/"etc"):
            for p in root.rglob("*"):
                st = p.lstat()
                state[p] = (st.st_ino, st.st_mode, os.readlink(p) if p.is_symlink() else
                            formats.sha256(p) if p.is_file() else None)
        return state

    def cli(self, *args, status=0):
        result = subprocess.run([CLI, "--root", self.root, *args], capture_output=True, text=True, timeout=20)
        self.assertEqual(result.returncode, status, (result.stdout, result.stderr))
        return result.stdout

    def request(self, args, *flags, error=None):
        before = self.snapshot()
        command = list(args)
        i = command.index("--") if "--" in command else len(command)
        command[i:i] = flags
        reply = json.loads(self.cli(*command, status=2 if error else 0))
        self.assertEqual(reply["v"], 1)
        if error or "--plan" in flags:
            self.assertEqual(self.snapshot(), before)
        if error:
            self.assertEqual(reply, dict(v=1, ok=False, code=error))
        else:
            self.assertTrue(reply["ok"])
            return reply["result"]

    def plan(self, args):
        result = self.request(args, "--plan")
        self.assertRegex(result["state_token"], r"^[0-9a-f]{64}$")
        return result

    def apply(self, args, plan, error=None, *extra):
        result = self.request(args, "--expect-state", plan["state_token"], "--allow-unofficial", *extra, error=error)
        if not error:
            self.assertEqual(result, dict(plan, verified="backed_up" if plan["backup_only"] else "installed"))

    def other(self, version):
        pick = version if ":" in version else self.device.package(version)
        return self.device.apply(self.device.plan(pick))["verified"]

    def package(self, version, extra=b""):
        return self.device.inbox/(self.device.package(version, extra)[8:]+".pgsapp")

    def offline(self, version, extra=b""):
        shutil.copyfile(self.package(version, extra), self.file)
        shutil.copy(self.device.runtime, self.inbox)
        row, = json.loads(self.cli("scan-local"))
        self.assertEqual(row["status"], "ready")
        return ["install-local", "--expect", row["sha256"], "--inbox", "--", self.file.name]

    def publish(self, version, command="upgrade", extra=b""):
        self.revision += 1
        archive = self.device.work/"clock.pgsapp"
        shutil.copyfile(self.package(version, extra), archive)
        shutil.copy(self.device.runtime, self.device.work)
        record, digest, size = local.read_package(archive)
        asset = dict(file=archive.name, url=archive.name, sha256=digest, bytes=size, unpacked_bytes=record["unpacked_bytes"])
        index = dict(format=formats.FORMAT, target=formats.TARGET, source="lab", revision=self.revision,
                     apps=[dict(manifest=record["manifest"], asset=asset)], libraries=[self.device.lib])
        formats.sign(index, self.device.key)
        self.feed.write_text(json.dumps(index))
        self.cli("refresh")
        return [command, "clock", "--source", "lab", "--version", version, "--expect", digest]

    def test_first_backup_cannot_replace_an_intervening_release(self):
        self.other("0.9.0-dev")
        args = self.offline("0.1.3")
        plan = self.plan(args)
        self.assertEqual((plan["installed"], plan["backup_only"], plan["backup_current"], plan["original"]),
                         ("0.9.0-dev", True, "", None))
        self.assertNotIn("original", deployment.execute(self.root, dict(action="inventory"))["items"][0])
        self.assertEqual(self.other("0.1.0"), "backed_up")
        self.apply(args, plan, "PLAN_CHANGED")
        self.assertEqual(self.device.plan("restore:clock")["version"], "0.1.0")

    def test_backup_update_and_restore_invalidate_catalog_confirmation(self):
        self.other("0.1.0")
        self.other("0.9.0-dev")
        args = self.publish("0.1.4")
        plan = self.plan(args)
        self.assertEqual(plan["original"], dict(version="0.1.0", source="lab"))
        self.assertIn("replace_release", plan["risks"])
        self.cli("download", *args[1:])
        self.assertEqual(self.other("0.1.2"), "backed_up")
        self.apply(args, plan, "PLAN_CHANGED", "--offline")
        new = self.plan(args)
        self.assertEqual(self.other("restore:clock"), "restored")
        self.apply(args, new, "PLAN_CHANGED")
        self.assertEqual(formats.load(self.live/"info.json")["version"], "0.1.2")

    def test_install_same_target_then_uninstall_invalidates_upgrade(self):
        args = self.publish("1.0.0", "install")
        plan = self.plan(args)
        self.other("1.0.0")
        self.apply(args, plan, "PLAN_CHANGED")
        args = self.publish("1.0.1")
        plan = self.plan(args)
        self.assertEqual(self.other("uninstall:clock"), "removed")
        self.apply(args, plan, "PLAN_CHANGED")
        self.assertFalse(os.path.lexists(self.service))

    def test_rollback_and_replaced_previous(self):
        self.other("0.1.0")
        self.other("0.2.0")
        args = self.offline("0.3.0")
        plan = self.plan(args)
        self.assertIn("replace_previous", plan["risks"])
        self.other("rollback:clock")
        self.apply(args, plan, "PLAN_CHANGED")
        self.other("rollback:clock")
        (self.previous/"pgs_clock").write_bytes(test_deployment.elf(False)+b"rebuilt")
        self.apply(args, plan, "PLAN_CHANGED")

    def test_same_version_dev_bytes_and_overwritten_slot(self):
        self.other("1.0.0-dev")
        args = self.offline("1.0.0-dev", b"second")
        plan = self.plan(args)
        self.apply(args, plan)
        self.assertTrue((self.live/"pgs_clock").read_bytes().endswith(b"second"))
        args = self.offline("1.0.0-dev", b"third")
        plan = self.plan(args)
        self.other("rollback:clock")
        self.apply(args, plan, "PLAN_CHANGED")

    def test_first_and_successive_backups_leave_dev_history_and_service_untouched(self):
        self.other("0.8.0-dev")
        self.other("0.9.0-dev")
        def active():
            return install.tree_id(self.live), install.tree_id(self.previous), self.service.lstat().st_ino
        before = active()
        for select, number in ((self.offline, "0.1.0"), (self.publish, "0.1.3"), (self.offline, "0.1.4")):
            args = select(number)
            plan = self.plan(args)
            self.apply(args, plan)
            self.assertEqual(self.device.plan("restore:clock")["version"], plan["version"])
            self.assertEqual(active(), before)

    def test_download_and_unrelated_changes_keep_confirmation(self):
        args = self.publish("1.2.0", "install")
        plan = self.plan(args)
        self.assertTrue(plan["install_runtime"])
        self.cli("download", *args[1:])
        self.feed.unlink()
        self.assertEqual(self.plan(args), plan)
        self.apply(args, plan, None, "--offline")
        self.assertEqual(formats.load(self.live/".pgs-origin.json")["sha256"], plan["sha256"])
        self.assertEqual(formats.load(self.live/".pgs-origin.json")["publisher"], plan["publisher"])
        self.assertTrue(self.service.is_symlink() and self.library.is_file())
        downgrade = self.publish("1.1.0")
        plan = self.plan(downgrade)
        self.assertTrue(plan["older"])
        self.apply(downgrade, plan, "CONFIRM_REQUIRED")
        self.apply(downgrade, plan, None, "--allow-downgrade")

    def test_unrelated_signed_deployment_and_catalog_refresh_keep_confirmation(self):
        self.other("0.9.0-dev")
        args = self.publish("0.1.3")
        plan = self.plan(args)
        # A second app actually installs using the same runtime. No new slot
        # or approved target changes, even as the source list is extended.
        peer = test_development.Grants()
        self.addCleanup(peer.doCleanups)
        peer.setUp()
        peer.root, peer.apps, peer.inbox = self.root, self.device.apps, self.device.inbox
        other = peer.build("template", "0.1.0")
        peer.grant(other)
        peer.install(peer.stage(other))
        self.assertTrue((peer.apps/"template/pgs_template").is_file())
        index = formats.load(self.feed)
        index["revision"] += 1
        formats.sign(index, self.device.key)
        self.feed.write_text(json.dumps(index))
        self.cli("refresh")
        self.assertEqual(self.plan(args), plan)
        self.apply(args, plan)

    def test_invalid_selection_and_offline_cache_fail_closed(self):
        args = self.publish("0.1.0", "install")
        plan = self.plan(args)
        self.request(args[:-2], "--expect-state", plan["state_token"], error="BAD_SELECTION")
        self.request(args[0:2]+args[4:], "--plan", error="BAD_SELECTION")
        self.apply(args, plan, "MISSING_RUNTIME", "--offline")
        self.cli("download", *args[1:])
        (self.cache/"packages"/(plan["sha256"]+".pgsapp")).write_bytes(b"wrong")
        self.apply(args, plan, "BAD_PACKAGE", "--offline")
        self.apply(["upgrade", *args[1:]], plan, "PLAN_CHANGED")
        offline = self.offline("0.1.0")
        self.apply(offline, plan, "PLAN_CHANGED")
        self.request(offline, "--plan", "--key", "unused", error="BAD_SELECTION")

    def test_local_file_substitution_and_bad_signature(self):
        args = self.offline("0.1.0")
        plan = self.plan(args)
        shutil.copyfile(self.package("0.1.0", b"rebuilt"), self.file)
        self.apply(args, plan, "PLAN_CHANGED")
        damaged = bytearray(self.file.read_bytes())
        offset = damaged.index(b'"signature":"') + len(b'"signature":"')
        damaged[offset] = ord("A") if damaged[offset] != ord("A") else ord("B")
        self.file.write_bytes(damaged)
        self.request(["install-local", str(self.file), "--expect", formats.sha256(self.file)],
                     "--plan", error="UNTRUSTED_SOURCE")

    def test_first_backup_binds_live_content_not_untouched_dev_history(self):
        self.other("0.8.0-dev")
        self.other("0.9.0-dev")
        args = self.offline("0.1.0")
        plan = self.plan(args)
        (self.previous/"pgs_clock").write_bytes(test_deployment.elf(False)+b"old")
        self.assertEqual(self.plan(args), plan)
        (self.live/"pgs_clock").write_bytes(test_deployment.elf(False)+b"new")
        self.apply(args, plan, "PLAN_CHANGED")

    def test_publisher_switch_at_same_version_uses_exact_selected_source(self):
        self.other("1.0.0")
        # A separately approved publisher, same ID and version; changing the
        # selector, manifest or actual key after confirmation is not allowed.
        studio = self.device.work/"studio"
        studio.mkdir()
        key = studio/"publisher.key"
        subprocess.run(["openssl", "genpkey", "-algorithm", "Ed25519", "-out", key], check=True)
        public = studio/"studio.pub"
        public.write_bytes(formats.openssl("pkey", "-in", key, "-pubout"))
        info = formats.load(self.device.work/"clock/info.json")
        asset = test_deployment.archive(studio/"clock.pgsapp", test_deployment.members(self.device.work/"clock", info),
                                       "", offline=dict(info=info, source="studio", library=self.device.lib, key=key))
        index = dict(format=formats.FORMAT, target=formats.TARGET, source="studio", revision=1,
                     apps=[dict(manifest=info, asset=asset)], libraries=[self.device.lib])
        formats.sign(index, key)
        (studio/"index.json").write_text(json.dumps(index))
        self.cli("source", "add", "studio", studio/"index.json", "--key", public)
        args = self.publish("1.0.0", extra=b"other")
        self.request(args, "--plan", error="VERSION_CONFLICT")
        switch = ["upgrade", "clock", "--source", "studio", "--version", "1.0.0", "--expect", asset["sha256"]]
        plan = self.plan(switch)
        self.assertEqual((plan["installed_source"], plan["source"]), ("lab", "studio"))
        self.apply(args, plan, "PLAN_CHANGED")
        self.apply(switch, plan)
        self.assertEqual(formats.load(self.live/".pgs-origin.json")["source"], "studio")
        self.assertEqual(formats.load(self.live/".pgs-origin.json")["publisher"], plan["publisher"])

    def test_selected_package_source_and_runtime_changes(self):
        self.other("0.1.0")
        args = self.publish("0.1.1")
        plan = self.plan(args)
        self.library.write_bytes(test_deployment.elf(True)+b"same SONAME")
        self.apply(args, plan, "PLAN_CHANGED")
        plan = self.plan(args)
        self.service.unlink()
        self.apply(args, plan, "PLAN_CHANGED")
        new = self.publish("0.1.1", extra=b"new build")
        self.apply(args, plan, "PLAN_CHANGED")
        self.apply(new, plan, "PLAN_CHANGED")
        self.cli("source", "disable", "lab")
        self.apply(new, plan, "UNTRUSTED_SOURCE")

    def test_malformed_token_busy_and_missing_consent(self):
        args = self.offline("0.1.0")
        plan = self.plan(args)
        for token in ("", "bad", "0"*64, plan["state_token"]+"0"):
            self.apply(args, dict(plan, state_token=token), "PLAN_CHANGED")
        self.request(args, "--expect-state", plan["state_token"], error="CONFIRM_REQUIRED")
        with (self.cache/".lock").open("rb") as lock:
            fcntl.flock(lock, fcntl.LOCK_EX)
            self.apply(args, plan, "DEVICE_BUSY")
            self.request(args, "--plan", error="DEVICE_BUSY")
        self.apply(args, plan)
        self.apply(args, plan, "PLAN_CHANGED")

    def test_missing_runtime_damaged_package_and_bad_original(self):
        args = self.offline("0.1.0")
        plan = self.plan(args)
        (self.inbox/self.device.runtime.name).unlink()
        self.apply(args, plan, "MISSING_RUNTIME")
        self.file.write_bytes(b"bad")
        self.apply(args, plan, "BAD_PACKAGE")
        self.other("0.9.0-dev")
        self.other("0.1.0")
        args = self.offline("0.1.2")
        plan = self.plan(args)
        (self.original/"pgs_clock").write_bytes(test_deployment.elf(False)+b"changed")
        self.apply(args, plan, "BAD_ORIGINAL")

    def test_lock_is_held_through_check_and_write_and_lost_result_is_unknown(self):
        args = self.offline("0.1.0")
        plan = self.plan(args)
        request = SimpleNamespace(root=self.root, command=args[0], id=self.file.name, expect=args[2],
                                  plan=False, expect_state=plan["state_token"], inbox=True, key=None,
                                  allow_unofficial=True, allow_downgrade=False)
        before = self.snapshot()
        with patch.object(shutil, "disk_usage", return_value=SimpleNamespace(free=0)), \
                self.assertRaisesRegex(deployment.Refused, "NO_SPACE"):
            install_plan.execute(request)
        self.assertEqual(self.snapshot(), before)
        checkpoints = []
        def locked(fn):
            def check(*a, **kw):
                with (self.cache/".lock").open("rb") as lock, self.assertRaises(BlockingIOError):
                    fcntl.flock(lock, fcntl.LOCK_EX | fcntl.LOCK_NB)
                checkpoints.append(fn.__name__)
                return fn(*a, **kw)
            return check
        with patch.object(install_plan, "state", locked(install_plan.state)), \
                patch.object(install.Packages, "install", locked(install.Packages.install)), \
                patch.object(install_plan, "verify_install", side_effect=OSError("lost readback")), \
                self.assertRaisesRegex(deployment.Refused, "RESULT_UNKNOWN"):
            install_plan.execute(request)
        self.assertEqual(checkpoints, ["state", "install"])
        self.assertTrue(self.service.is_symlink())
        self.assertEqual(formats.load(self.live/"info.json")["version"], "0.1.0")
