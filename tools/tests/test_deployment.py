"""Run real signed upgrades against private temporary EScreen roots, never a live board."""
import json
import os
from pathlib import Path
import shutil
import signal
import struct
import subprocess
import sys
import tempfile
import unittest
from unittest.mock import patch

TOOLS = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(TOOLS))
from pgs_pack import archive, members
from pgs_pkg import deployment, formats, launch

SONAME = "libpgs_core_0123456789abcdef.so.0.1.1"


def elf(library):
    """Minimal test-only ARM ELF with a dynamic string table. Never executable."""
    strings = (SONAME+"\0$ORIGIN/../../libs/pgs_core/0.1.1\0").encode()
    data = bytearray(256)
    struct.pack_into("<16sHHIIIIIHHHHHH", data, 0, b"\x7fELF\x01\x01\x01", 3, 40, 1, 0, 52, 0, 0x400,
                     52, 32, 2, 0, 0, 0)
    struct.pack_into("<8I", data, 52, 1, 0, 0, 0, 256+len(strings), 0, 0, 0)
    struct.pack_into("<8I", data, 84, 2, 128, 0, 0, 40, 0, 0, 0)
    struct.pack_into("<8I", data, 128, 5, 256, 10, len(strings), 14 if library else 1, 0,
                     0 if library else 29, len(SONAME)+1)
    return data + strings


class Deployment(unittest.TestCase):
    def setUp(self):
        tmp = tempfile.TemporaryDirectory()
        self.addCleanup(tmp.cleanup)
        self.work = Path(tmp.name)
        self.root = self.work/"device"
        self.inbox = self.root/"tmp/boardduet"
        self.inbox.mkdir(parents=True, mode=0o700)
        self.apps = self.root/"usr/lib/pgs/apps"
        self.apps.mkdir(parents=True)
        self.key = self.work/"test.key"
        subprocess.run(["openssl", "genpkey", "-algorithm", "Ed25519", "-out", self.key], check=True)
        pub = formats.openssl("pkey", "-in", self.key, "-pubout").decode()
        self.config = self.root/"etc/pgs/sources.json"
        self.config.parent.mkdir(parents=True)
        self.config.write_text(json.dumps(dict(sources=[dict(id="lab", public_key=pub, enabled=True,
                                                     apps=["clock"], priority=1, url="/test/index.json")])))
        library = self.work/SONAME
        library.write_bytes(elf(True))
        self.runtime = self.inbox/"core.pgslib"
        asset = archive(self.runtime, {SONAME: library}, "")
        self.lib = dict(id="pgs_core", version="0.1.1", soname=SONAME, asset=asset)

    def package(self, version, extra=b"", replace=None):
        base = self.work/"clock"
        (base/"resources").mkdir(parents=True, exist_ok=True)
        info = dict(id="clock", name={"en":"Clock","zh-cn":"时钟"}, version=version, index=2, author="test",
                    paths=dict(executable="pgs_clock", config="config.json", defaults="resources/defaults.json"),
                    package="com.pgsapp.clock.service", dependencies=dict(pgs_core=dict(version="0.1.1", soname=SONAME)))
        (base/"info.json").write_text(json.dumps(info))
        (base/"pgs_clock").write_bytes(elf(False)+extra)
        (base/"icon.png").write_bytes(b"\x89PNG\r\n\x1a\n\0\0\0\rIHDR"+struct.pack(">II",96,96))
        (base/"resources/defaults.json").write_text("{}")
        (base/info["package"]).write_text("[D-BUS Service]\nName=com.pgsapp.clock\nExec=/usr/lib/pgs/apps/clock/pgs_clock\n")
        if replace:
            for name, data in replace.items():
                (base/name).write_bytes(data)
        path = self.work/"test.pgsapp"
        result = archive(path, members(base, info), "", offline=dict(info=info, source="lab", library=self.lib, key=self.key))
        path.rename(self.inbox/(result["sha256"]+".pgsapp"))
        return "install:"+result["sha256"]

    def plan(self, pick):
        return deployment.execute(self.root, dict(action="plan", pick=pick))

    def apply(self, plan, accept=None):
        return deployment.execute(self.root, dict(action="apply", pick=plan["pick"], token=plan["token"],
                                                 accept=plan["risks"] if accept is None else accept))

    def official_fixture(self):
        # Disposable test root and publisher only, no firmware key or external network.
        self.package("1.1.0")
        folder = self.work/"clock"
        info = formats.load(folder/"info.json")
        asset = archive(self.work/"clock.pgsapp", members(folder, info), "",
                        offline=dict(info=info, source="official", library=self.lib, key=self.key))
        lib = dict(self.lib, asset=dict(self.lib["asset"], url="https://release.invalid/core.pgslib"))
        index = dict(format=formats.FORMAT, target=formats.TARGET, source="official", revision=1,
                     apps=[dict(manifest=info, asset=asset)], libraries=[lib])
        formats.sign(index, self.key)
        self.index = self.work/"index.json"
        self.index.write_text(json.dumps(index))
        self.source = dict(id="official", enabled=True, priority=200, apps=[], url=str(self.index),
                           public_key=formats.openssl("pkey", "-in", self.key, "-pubout").decode())
        patcher = patch("pgs_pkg.client.official", side_effect=lambda: self.source.copy())
        patcher.start()
        self.addCleanup(patcher.stop)
        return "install:"+asset["sha256"]

    def test_official_catalog_download_and_backup(self):
        self.apply(self.plan(self.package("3.0.0-dev")))
        before = deployment.tree_id(self.apps)
        pick = self.official_fixture()
        def run(action, **fields):
            return deployment.execute(self.root, dict(action="official-"+action, **fields))
        row, = run("list")["items"]
        self.assertEqual((row["app"], row["version"], row["current"], row["backup_current"]),
                         ("clock", "1.1.0", "3.0.0-dev", ""))
        self.assertTrue(row["backup_only"])
        self.assertFalse(row["update"] or row["older"])
        plan = run("prepare", pick=pick)
        self.assertEqual(deployment.tree_id(self.apps), before)
        self.assertTrue(plan["backup_only"])
        self.assertEqual(plan["source"], "official")
        with self.assertRaisesRegex(deployment.Refused, "PLAN_CHANGED"):
            run("apply", pick=pick, token="0"*64, accept=[])
        self.index.unlink()
        with patch("pgs_pkg.client.fetch", side_effect=AssertionError("apply must be offline")):
            result = run("apply", pick=pick, token=plan["token"], accept=plan["risks"])
        self.assertEqual(result["verified"], "backed_up")
        self.assertEqual(self.plan("restore:clock")["version"], "1.1.0")
        self.assertEqual(self.apply(self.plan("restore:clock"))["verified"], "restored")

    def test_official_update_compares_release_and_handles_missing_catalog(self):
        from urllib.error import HTTPError
        self.apply(self.plan(self.package("1.0.0")))
        self.apply(self.plan(self.package("9.0.0-dev")))
        self.official_fixture()
        query = dict(action="official-list")
        row, = deployment.execute(self.root, query)["items"]
        self.assertEqual((row["backup_current"], row["update"], row["older"]), ("1.0.0", True, False))
        for error, code in [(HTTPError("https://example.invalid", 404, "", {}, None), "NO_CATALOG"),
                            (TimeoutError(), "CATALOG_NETWORK")]:
            with patch("pgs_pkg.client.fetch", side_effect=error), self.assertRaisesRegex(deployment.Refused, code):
                deployment.execute(self.root, query)
        self.assertEqual(self.plan("restore:clock")["version"], "1.0.0")

    def test_official_first_install_rechecks_catalog_and_cached_bytes(self):
        pick = self.official_fixture()
        deployment.execute(self.root, dict(action="official-list"))
        request = dict(action="official-prepare", pick=pick)
        from pgs_pkg.client import fetch
        def download(url, asset, output):
            if asset["file"] == "core.pgslib":
                output.write(self.runtime.read_bytes())
            else:
                fetch(url, asset, output)
        with patch("pgs_pkg.client.fetch", side_effect=download):
            plan = deployment.execute(self.root, request)
        self.assertTrue(plan["install_runtime"])
        commit = dict(action="official-apply", pick=pick, token=plan["token"], accept=plan["risks"])
        cache = self.root/"userdata/pgs/cache"
        (cache/"packages"/(pick[8:]+".pgsapp")).write_bytes(b"damaged")
        with self.assertRaisesRegex(deployment.Refused, "PLAN_CHANGED"):
            deployment.execute(self.root, commit)
        self.assertFalse((self.apps/"clock").exists())
        self.assertEqual(deployment.execute(self.root, request), plan)
        cfg = formats.load(self.config)
        self.config.write_text(json.dumps(dict(cfg, official_enabled=False)))
        with self.assertRaisesRegex(deployment.Refused, "SOURCE_DISABLED"):
            deployment.execute(self.root, commit)
        self.config.write_text(json.dumps(cfg))
        self.assertEqual(deployment.execute(self.root, commit)["verified"], "installed")
        self.assertEqual(deployment.execute(self.root, dict(action="inventory"))["items"][0]["source"], "official")

    def test_official_rejects_untrusted_catalog_and_arbitrary_input(self):
        self.official_fixture()
        self.index.write_text(self.index.read_text().replace("1.1.0", "1.2.0"))
        with self.assertRaisesRegex(deployment.Refused, "BAD_CATALOG"):
            deployment.execute(self.root, dict(action="official-list"))
        for fields in (dict(action="official-list", url="https://other.invalid"),
                       dict(action="official-prepare", pick="uninstall:clock")):
            with self.assertRaisesRegex(deployment.Refused, "BAD_SELECTION"):
                deployment.execute(self.root, fields)

    def test_release_survives_development_iterations_and_restores_offline(self):
        self.apply(self.plan(self.package("2.0.0")))
        live = self.apps/"clock"
        previous = self.apps/".previous-clock"
        original = self.apps/".original-clock"
        digest = deployment.tree_id(live)
        data = self.root/"userdata/preferences"
        data.write_text("user data")
        saved = dict(version="2.0.0", source="lab")
        for release in ("2.0.0-dev", "2.0.1-dev", "2.0.2-dev"):
            plan = self.plan(self.package(release))
            self.assertEqual(plan["original"], saved)
            if release != "2.0.2-dev":
                self.assertNotIn("replace_previous", plan["risks"])
            self.apply(plan)
            row, = deployment.execute(self.root, dict(action="inventory"))["items"]
            self.assertEqual(row["original"], saved)
            self.assertNotIn("uninstall", row)
            self.assertEqual(deployment.tree_id(original if original.exists() else previous), digest)
            with self.assertRaisesRegex(deployment.Refused, "HAS_ORIGINAL"):
                self.plan("uninstall:clock")
        self.assertEqual(self.plan("rollback:clock")["version"], "2.0.1-dev")
        stale = self.plan("restore:clock")
        self.apply(self.plan("rollback:clock"))
        with self.assertRaisesRegex(deployment.Refused, "PLAN_CHANGED"):
            self.apply(stale)
        self.assertEqual(deployment.tree_id(original), digest)
        # Neither the server nor a cached package is involved in recovery.
        self.config.unlink()
        shutil.rmtree(self.inbox)
        plan = self.plan("restore:clock")
        self.assertEqual((plan["version"], plan["current"]), ("2.0.0","2.0.1-dev"))
        self.assertEqual(self.apply(plan)["verified"], "restored")
        self.assertEqual(deployment.tree_id(live), digest)
        self.assertEqual(self.plan("rollback:clock")["version"], "2.0.1-dev")
        self.assertFalse(original.exists())
        self.assertEqual(data.read_text(), "user data")
        with self.assertRaisesRegex(deployment.Refused, "NO_ORIGINAL"):
            self.plan("restore:clock")

    def test_original_integrity_and_legacy_slot(self):
        self.apply(self.plan(self.package("1.0.0")))
        (self.apps/"clock/.pgs-origin.json").unlink()  # factory
        self.apply(self.plan(self.package("1.1.0-dev")))
        live = self.apps/"clock"
        backup = self.apps/".previous-clock"
        self.assertEqual(self.plan("restore:clock")["source"], "builtin")
        original = backup/"resources/defaults.json"
        original.chmod(0o644)
        original.write_text('{"changed": true}')
        original.chmod(0o444)
        with self.assertRaisesRegex(deployment.Refused, "BAD_ORIGINAL"):
            self.plan("restore:clock")
        pick = self.package("1.2.0-dev")
        with self.assertRaisesRegex(deployment.Refused, "BAD_ORIGINAL"):
            self.plan(pick)
        original.chmod(0o644)
        original.write_text("{}")
        original.chmod(0o444)
        record = live/".pgs-origin.json"
        meta = json.loads(record.read_bytes())
        del meta["original"]  # legacy package manager did not pin a digest
        record.write_text(json.dumps(meta))
        self.apply(self.plan(pick))
        self.assertEqual(self.apply(self.plan("restore:clock"))["version"], "1.0.0")
        self.assertFalse(record.exists())

    def test_dev_only_and_release_handoff(self):
        plan = self.plan(self.package("0.1.0-dev"))
        self.apply(plan)
        self.assertEqual(formats.load(self.apps/"clock/.pgs-origin.json")["publisher"], plan["publisher"])
        self.apply(self.plan(self.package("0.1.1-dev")))
        with self.assertRaisesRegex(deployment.Refused, "NO_ORIGINAL"):
            self.plan("restore:clock")
        self.assertEqual(self.plan("uninstall:clock")["version"], "0.1.1-dev")
        first = self.plan(self.package("1.0.0"))
        self.assertEqual((first["backup_only"], first["backup_current"], first["risks"]), (True, "", ["unofficial"]))
        self.assertEqual(self.apply(first)["verified"], "backed_up")
        self.assertEqual(self.plan("rollback:clock")["version"], "0.1.0-dev")
        self.apply(self.plan("rollback:clock"))
        self.assertEqual(self.plan("restore:clock")["version"], "1.0.0")
        self.apply(self.plan(self.package("1.1.0-dev")))
        self.apply(self.plan(self.package("1.2.0")))
        self.assertEqual(self.plan("rollback:clock")["version"], "0.1.0-dev")
        self.assertEqual(self.plan("restore:clock")["version"], "1.2.0")

    def test_release_updates_do_not_replace_foreground_or_dev_history(self):
        self.apply(self.plan(self.package("1.0.0")))
        self.apply(self.plan(self.package("9.0.0-dev")))
        live = self.apps/"clock"
        previous = self.apps/".previous-clock"
        link = self.root/"usr/share/dbus-1/services/com.pgsapp.clock.service"
        data = self.root/"userdata/preferences"
        data.write_text("unchanged")
        before = (deployment.tree_id(live), live.stat().st_ino, link.lstat().st_ino)
        stale = self.plan("restore:clock")
        pick = self.package("1.1.0")
        with patch.object(launch, "processes", side_effect=AssertionError("must not probe foreground")), \
                patch.object(launch, "return_to_menu", side_effect=AssertionError("must not stop app")):
            plan = self.plan(pick)
            self.assertEqual((plan["current"], plan["backup_current"]), ("9.0.0-dev", "1.0.0"))
            self.assertEqual(plan["risks"], ["unofficial", "replace_release"])
            self.assertEqual(self.apply(plan), dict(token=plan["token"], version="1.1.0", verified="backed_up"))
        self.assertEqual((deployment.tree_id(live), live.stat().st_ino, link.lstat().st_ino), before)
        self.assertEqual(json.loads((previous/"info.json").read_text())["version"], "1.1.0")
        with self.assertRaisesRegex(deployment.Refused, "PLAN_CHANGED"):
            self.apply(stale)
        with self.assertRaisesRegex(deployment.Refused, "ALREADY_INSTALLED"):
            self.plan(pick)
        with self.assertRaisesRegex(deployment.Refused, "VERSION_CONFLICT"):
            self.plan(self.package("1.1.0", b"other"))
        self.assertIn("downgrade", self.plan(self.package("1.0.1"))["risks"])
        # Once .previous holds a developer iteration the release lives independently.
        self.apply(self.plan(self.package("9.1.0-dev")))
        old_dev = deployment.tree_id(previous)
        stale = self.plan(self.package("1.3.0"))
        self.apply(self.plan(self.package("1.2.0")))
        with self.assertRaisesRegex(deployment.Refused, "PLAN_CHANGED"):
            self.apply(stale)
        self.assertEqual(deployment.tree_id(previous), old_dev)
        self.apply(self.plan("rollback:clock"))
        row, = deployment.execute(self.root, dict(action="inventory"))["items"]
        self.assertEqual((row["version"], row["original"]["version"]), ("9.0.0-dev", "1.2.0"))
        self.apply(self.plan(self.package("9.2.0-dev")))
        self.config.unlink()
        shutil.rmtree(self.inbox)
        self.assertEqual(self.apply(self.plan("restore:clock"))["version"], "1.2.0")
        self.assertEqual(self.plan("rollback:clock")["version"], "9.2.0-dev")
        self.assertEqual(data.read_text(), "unchanged")

    def test_saved_release_failure_and_tampering_preserve_other_slots(self):
        self.apply(self.plan(self.package("1.0.0")))
        self.apply(self.plan(self.package("1.0.0-dev")))
        plan = self.plan(self.package("1.1.0"))
        before = deployment.tree_id(self.apps)
        for failure in (patch.object(deployment.install, "exchange", side_effect=OSError("no space")),
                        patch.object(deployment.install, "release_pin", side_effect=["a"*64, "b"*64])):
            with failure, self.assertRaisesRegex(deployment.Refused, "RESULT_UNKNOWN"):
                self.apply(plan)
            self.assertEqual(deployment.tree_id(self.apps), before)
        self.apply(plan)
        file = self.apps/".previous-clock/resources/defaults.json"
        file.chmod(0o644)
        file.write_text('{"modified":true}')
        file.chmod(0o444)
        before = deployment.tree_id(self.apps)
        for pick in ("restore:clock", "rollback:clock", self.package("1.2.0"), self.package("1.2.0-dev")):
            with self.assertRaisesRegex(deployment.Refused, "BAD_ORIGINAL"):
                self.plan(pick)
        self.assertEqual(deployment.tree_id(self.apps), before)

    @unittest.skipUnless(hasattr(os, "fork"), "requires a separate Linux writer")
    def test_release_process_exit_at_publish_boundaries(self):
        # Exit the isolated writer without cleanup. Reopen through fresh clients,
        # rather than trusting its in-memory plan or simulating a normal exception.
        self.apply(self.plan(self.package("1.0.0")))
        for version in ("2.0.0-dev", "2.0.1-dev"):
            self.apply(self.plan(self.package(version)))
        live, previous = self.apps/"clock", self.apps/".previous-clock"
        before = deployment.tree_id(live), deployment.tree_id(previous)
        pending = self.plan(self.package("1.1.0"))
        swap = deployment.install.exchange
        for after, expected in ((False, "1.0.0"), (True, "1.1.0")):
            pid = os.fork()
            if not pid:
                def stop(left, right):
                    if after:
                        swap(left, right)
                    os._exit(71)
                try:
                    with patch.object(deployment.install, "exchange", stop):
                        self.apply(pending)
                finally:
                    os._exit(72)
            self.assertEqual(os.waitstatus_to_exitcode(os.waitpid(pid, 0)[1]), 71)
            self.assertEqual((deployment.tree_id(live), deployment.tree_id(previous)), before)
            self.assertEqual(self.plan("rollback:clock")["version"], "2.0.0-dev")
            self.assertEqual(self.plan("restore:clock")["version"], expected)
        with self.assertRaisesRegex(deployment.Refused, "ALREADY_INSTALLED"):
            self.apply(pending)
        self.assertEqual(self.apply(self.plan("restore:clock"))["verified"], "restored")
        self.assertEqual(self.plan("rollback:clock")["version"], "2.0.1-dev")

    def test_failure_promoting_original_keeps_live_and_backup(self):
        self.apply(self.plan(self.package("1.0.0")))
        self.apply(self.plan(self.package("1.0.0-dev")))
        second = self.plan(self.package("1.0.1-dev"))
        before = deployment.tree_id(self.apps)
        with patch.object(deployment.install, "exchange", side_effect=OSError("no space")):
            with self.assertRaisesRegex(deployment.Refused, "RESULT_UNKNOWN"):
                self.apply(second)
        self.assertEqual(deployment.tree_id(self.apps), before)
        self.assertEqual(self.plan("restore:clock")["version"], "1.0.0")
        self.apply(second)
        before = deployment.tree_id(self.apps)
        restore = self.plan("restore:clock")
        with patch.object(deployment.install, "exchange", side_effect=OSError("busy")):
            with self.assertRaisesRegex(deployment.Refused, "RESULT_UNKNOWN"):
                self.apply(restore)
        self.assertEqual(deployment.tree_id(self.apps), before)
        self.assertEqual(self.apply(restore)["verified"], "restored")

    def test_device_inventory_is_read_only_and_independent_from_uploads(self):
        self.apply(self.plan(self.package("1.0.0")))
        self.apply(self.plan(self.package("1.0.1")))
        live = self.apps/"clock/info.json"
        info = json.loads(live.read_bytes())
        info.update(description={"zh-cn":"查看时间", "en":"Time"}, private="SECRET")
        live.write_text(json.dumps(info))
        (self.apps/"broken").mkdir()
        (self.apps/"menu").mkdir()
        (self.apps/".incoming-test").mkdir()
        for i in range(25):
            (self.inbox/(f"{i:064x}"+".pgsapp")).write_bytes(b"bad upload")
        with self.assertRaisesRegex(deployment.Refused, "TOO_MANY_PACKAGES"):
            deployment.execute(self.root, {"action":"list"})
        before = deployment.tree_id(self.apps)
        result = deployment.execute(self.root, {"action":"inventory"})
        self.assertEqual(deployment.tree_id(self.apps), before)
        self.assertEqual(result["skipped"], 1)
        self.assertEqual(result["items"], [dict(app="clock", name="时钟", name_en="Clock", author="test",
                         version="1.0.1", core="0.1.1", description="查看时间", description_en="Time",
                         pick="launch:clock", source="lab",
                         system=False, uninstall="uninstall:clock")])
        with self.assertRaisesRegex(deployment.Refused, "BAD_SELECTION"):
            deployment.execute(self.root, {"action":"inventory", "folder":"/other"})

    def test_bad_staged_package_does_not_hide_absence_from_installed_list(self):
        (self.inbox/("a"*64+".pgsapp")).write_bytes(b"invalid")
        result = deployment.execute(self.root, {"action":"list"})
        self.assertEqual(result, dict(items=[], skipped=1, installed_complete=True))
        (self.apps/"broken").mkdir()
        self.assertFalse(deployment.execute(self.root, {"action":"list"})["installed_complete"])

    def test_uninstall_checks_review_and_keeps_runtime_and_preferences(self):
        pick = self.package("1.0.0")
        self.assertFalse(any("uninstall" in i for i in deployment.execute(self.root, {"action":"list"})["items"]))
        self.apply(self.plan(pick))
        self.apply(self.plan(self.package("1.1.0")))
        rows = deployment.execute(self.root, {"action":"list"})["items"]
        self.assertEqual([r["uninstall"] for r in rows if "uninstall" in r], ["uninstall:clock"])
        data = self.root/"userdata/clock.json"
        data.write_text("keep")
        original = deployment.tree_id(self.apps)
        plan = self.plan("uninstall:clock")
        self.assertIn("remove_app", plan["risks"])
        with self.assertRaisesRegex(deployment.Refused, "PLAN_CHANGED"):
            self.apply(plan, [])
        self.assertEqual(deployment.tree_id(self.apps), original)
        (self.apps/".previous-clock/icon.png").write_bytes(b"different")
        with self.assertRaisesRegex(deployment.Refused, "PLAN_CHANGED"):
            self.apply(plan)
        plan = self.plan("uninstall:clock")
        result = self.apply(plan)
        self.assertEqual(result["verified"], "removed")
        self.assertFalse(any(os.path.lexists(p) for p in (self.apps/"clock", self.apps/".previous-clock",
                         self.root/"usr/share/dbus-1/services/com.pgsapp.clock.service")))
        self.assertTrue((self.apps.parent/"libs/pgs_core/0.1.1"/SONAME).is_file())
        self.assertEqual(data.read_text(), "keep")
        with self.assertRaisesRegex(deployment.Refused, "NOT_INSTALLED"):
            self.plan("uninstall:clock")
        with self.assertRaisesRegex(deployment.Refused, "BAD_SELECTION"):
            self.plan("uninstall:menu")

    def test_uninstall_protects_system_identity_and_foreign_links(self):
        self.apply(self.plan(self.package("1.0.0")))
        (self.apps/"clock/.pgs-origin.json").unlink()
        link = self.root/"usr/share/dbus-1/services/com.pgsapp.clock.service"
        target = os.readlink(link)
        link.unlink()
        link.symlink_to("unrelated")
        with self.assertRaisesRegex(deployment.Refused, "BAD_SERVICE"):
            self.plan("uninstall:clock")
        link.unlink()
        link.symlink_to(target)
        plan = self.plan("uninstall:clock")
        self.assertEqual(plan["risks"], ["remove_system"])
        self.apply(plan)
        client = deployment.Client(self.root, read_only=True)
        self.assertTrue(client.packages.is_system("clock"))
        self.assertFalse(client.packages.installed("clock"))

    def test_workspace_package_consumed_after_success_only(self):
        pick = self.package("1.0.0")
        plan = self.plan(pick)
        file = self.inbox/(plan["sha256"]+".pgsapp")
        with self.assertRaisesRegex(deployment.Refused, "PLAN_CHANGED"):
            deployment.execute(self.root, dict(action="apply", pick=pick, token="f"*64, accept=plan["risks"], consume=True))
        self.assertTrue(file.exists())
        result = deployment.execute(self.root, dict(action="apply", pick=pick, token=plan["token"],
                                                   accept=plan["risks"], consume=True))
        self.assertEqual(result["verified"], "installed")
        self.assertFalse(file.exists())
        with patch.object(launch, "processes", return_value=iter([123])), patch.object(launch, "switch_source", return_value=None):
            with self.assertRaisesRegex(deployment.Refused, "APP_RUNNING"):
                self.plan("uninstall:clock")

    def test_no_mutation_before_consent_and_exact_version(self):
        pick = self.package("1.0.0")
        before = deployment.tree_id(self.root)
        p = self.plan(pick)
        self.assertEqual(deployment.tree_id(self.root), before)
        self.assertTrue(p["install_runtime"])
        with self.assertRaisesRegex(deployment.Refused, "PLAN_CHANGED"):
            self.apply(p, [])
        self.assertFalse(list(self.apps.iterdir()))
        self.assertEqual(self.apply(p)["verified"], "installed")
        with self.assertRaisesRegex(deployment.Refused, "ALREADY_INSTALLED"):
            self.plan(pick)
        with self.assertRaisesRegex(deployment.Refused, "VERSION_CONFLICT"):
            self.plan(self.package("1.0.0", b"other"))
        self.assertFalse((self.apps/".previous-clock").exists())

    def test_preflight_rejects_signed_but_invalid_payload_before_approval(self):
        for name, data in (("pgs_clock", b"not an ARM application"),
                           ("pgs_clock", elf(False).replace(b"pgs_core", b"bad_core")),
                           ("com.pgsapp.clock.service", b"wrong activation entry"),
                           ("info.json", b"{}"), ("resources/defaults.json", b"not json")):
            with self.subTest(file=name):
                pick = self.package("1.0.0", replace={name:data})
                before = deployment.tree_id(self.root)
                with self.assertRaisesRegex(deployment.Refused, "BAD_PACKAGE"):
                    self.plan(pick)
                self.assertEqual(deployment.tree_id(self.root), before)
                self.assertFalse((self.root/"userdata").exists())

    def test_preflight_checks_the_actual_runtime_in_the_signed_archive(self):
        library = self.work/SONAME
        library.write_bytes(elf(True).replace(b"pgs_core", b"bad_core"))
        self.runtime.unlink()
        self.lib["asset"] = archive(self.runtime, {SONAME:library}, "")
        pick = self.package("1.0.0")
        with self.assertRaisesRegex(deployment.Refused, "MISSING_RUNTIME"):
            self.plan(pick)
        self.assertFalse((self.root/"userdata").exists())

    def test_stale_slot_rollback_and_downgrade(self):
        self.apply(self.plan(self.package("1.0.0")))
        self.apply(self.plan(self.package("2.0.0")))
        plan = self.plan("rollback:clock")
        self.assertEqual(plan["risks"], ["unofficial","downgrade"])
        with self.assertRaisesRegex(deployment.Refused, "PLAN_CHANGED"):
            self.apply(plan, ["unofficial"])
        resource = self.apps/".previous-clock/resources/defaults.json"
        resource.chmod(0o644)
        resource.write_text('{"changed":true}')
        with self.assertRaisesRegex(deployment.Refused, "PLAN_CHANGED"):
            self.apply(plan)
        resource.write_text("{}")
        resource.chmod(0o444)
        self.assertEqual(self.apply(plan)["version"], "1.0.0")
        self.assertEqual(self.plan("rollback:clock")["version"], "2.0.0")
        older = self.plan(self.package("0.5.0"))
        self.assertEqual(older["risks"], ["unofficial", "downgrade", "replace_previous"])
        self.assertEqual(self.apply(older)["version"], "0.5.0")

    def test_no_trust_fallback_bad_signature_space_or_missing_core(self):
        pick = self.package("1.0.0")
        plan = self.plan(pick)
        with patch.object(deployment.shutil, "disk_usage") as usage:
            usage.return_value.free = 1
            with self.assertRaisesRegex(deployment.Refused, "NO_SPACE"):
                self.plan(pick)
        self.runtime.unlink()
        with self.assertRaisesRegex(deployment.Refused, "MISSING_RUNTIME"):
            self.plan(pick)
        cfg = self.config.read_bytes()
        self.config.unlink()
        with self.assertRaisesRegex(deployment.Refused, "UNTRUSTED_SOURCE"):
            self.apply(plan)
        self.assertFalse(self.config.exists())
        self.config.write_bytes(cfg)
        path = next(self.inbox.glob("*.pgsapp"))
        path.write_bytes(b"X"+path.read_bytes()[1:])
        with self.assertRaises(formats.PackageError):
            self.plan(pick)
        self.assertFalse(list(self.apps.iterdir()))

    def test_no_live_launch_on_staged_root_and_no_arbitrary_paths(self):
        self.apply(self.plan(self.package("1.0.0")))
        for pick in ("launch:menu", "rollback:../clock", "launch:clock;id", "install:demo", "delete:clock"):
            with self.assertRaises((deployment.Refused, formats.PackageError)):
                self.plan(pick)
        with self.assertRaisesRegex(deployment.Refused, "MENU_REQUIRED"):
            self.plan("launch:clock")
        with self.assertRaises(PermissionError):
            launch.start(self.root, "clock")
        with patch.object(launch, "available", return_value=True), patch.object(launch, "start") as start:
            plan = self.plan("launch:clock")
            self.assertEqual(self.apply(plan)["verified"], "running")
            start.assert_called_once_with(self.root, "clock")

    def test_switch_is_read_only_until_approved_and_bound_to_foreground(self):
        self.apply(self.plan(self.package("1.0.0")))
        menu = self.apps/"menu"
        shutil.copytree(self.apps/"clock", menu)
        info = json.loads((menu/"info.json").read_text())
        info.update(id="menu", package="com.pgsapp.menu.service")
        info["paths"]["executable"] = "pgs_menu"
        (menu/"info.json").write_text(json.dumps(info))
        (menu/"pgs_clock").rename(menu/"pgs_menu")
        (menu/info["package"]).write_text("[D-BUS Service]\nName=com.pgsapp.menu\nExec=/usr/lib/pgs/apps/menu/pgs_menu\n")
        link = self.root/"usr/share/dbus-1/services"/info["package"]
        link.symlink_to("../../../lib/pgs/apps/menu/"+link.name)
        original = launch.Foreground("other", 123, 456, 42, 7)
        calls = []
        with patch.object(launch, "switch_source", return_value=original) as foreground, \
                patch.object(launch, "return_to_menu", side_effect=lambda *a: calls.append(a)) as leave, \
                patch.object(launch, "start", side_effect=lambda *a: calls.append(a)):
            plan = self.plan("launch:clock")
            self.assertIn("switch_app", plan["risks"])
            self.assertNotIn("pid", json.dumps(plan))
            with self.assertRaisesRegex(deployment.Refused, "PLAN_CHANGED"):
                self.apply(plan, ["unofficial"])
            for replacement in (original._replace(pid=124), original._replace(started=457), original._replace(inode=8)):
                foreground.return_value = replacement
                with self.assertRaisesRegex(deployment.Refused, "PLAN_CHANGED"):
                    self.apply(plan)
            foreground.return_value = original
            with patch.object(launch, "available", return_value=True):
                with self.assertRaisesRegex(deployment.Refused, "PLAN_CHANGED"):
                    self.apply(plan)
            self.assertFalse(calls)
            leave.side_effect = launch.ForegroundChanged()
            with self.assertRaisesRegex(deployment.Refused, "PLAN_CHANGED"):
                self.apply(plan)
            leave.side_effect = TimeoutError()
            with self.assertRaisesRegex(deployment.Refused, "RESULT_UNKNOWN"):
                self.apply(plan)
            self.assertFalse(calls)
            leave.side_effect = lambda *a: calls.append(a)
            self.assertEqual(self.apply(plan)["verified"], "running")
            self.assertEqual(calls, [(self.root, original), (self.root, "clock")])


@unittest.skipUnless(hasattr(os, "pidfd_open") and hasattr(signal, "pidfd_send_signal"), "Linux pidfd")
class ForegroundSwitch(unittest.TestCase):
    def setUp(self):
        tmp = tempfile.TemporaryDirectory()
        self.addCleanup(tmp.cleanup)
        self.proc = Path(tmp.name)/"proc"
        self.apps = Path(tmp.name)/"apps"
        for key, value in (("PROC", self.proc), ("APPS", self.apps)):
            replace = patch.object(launch, key, value)
            replace.start()
            self.addCleanup(replace.stop)
        uid = patch.object(launch.os, "geteuid", return_value=0)
        uid.start()
        self.addCleanup(uid.stop)

    def process(self, app, pid):
        exe = self.apps/app/("pgs_"+app)
        exe.parent.mkdir(parents=True, exist_ok=True)
        exe.touch()
        proc = self.proc/str(pid)
        (proc/"fd").mkdir(parents=True)
        (proc/"exe").symlink_to(exe)
        (proc/"fd/4").symlink_to("/dev/dri/card0")
        (proc/"status").write_text("Uid:\t0 0 0 0\nSigCgt:\t4000\n")
        (proc/"stat").write_text(f"{pid} (test ) app) R "+"0 "*18+"789 0 0")
        return proc

    def test_unknown_menu_multiple_and_unhandled_processes_are_not_targets(self):
        proc = self.process("game", 10)
        self.assertIsNone(launch.switch_source(self.proc.parent))
        who = launch.switch_source(Path("/"))
        self.assertEqual((who.app, who.pid, who.started), ("game", 10, 789))
        (proc/"status").write_text("Uid:\t0 0 0 0\nSigCgt:\t0\n")
        self.assertIsNone(launch.switch_source(Path("/")))
        (proc/"status").write_text("Uid:\t0 0 0 0\nSigCgt:\t4000\n")
        second = self.process("other", 11)
        self.assertIsNone(launch.switch_source(Path("/")))
        (proc/"fd/4").unlink()
        (second/"fd/4").unlink()
        self.process("menu", 12)
        self.assertIsNone(launch.switch_source(Path("/")))

    def test_pid_reuse_and_wait_for_menu(self):
        proc = self.process("game", 10)
        root = Path("/")
        who = launch.switch_source(root)
        with patch.object(os, "pidfd_open", return_value=123), patch.object(os, "close") as close, \
                patch.object(signal, "pidfd_send_signal") as send, patch.object(launch.select, "poll") as poll, \
                patch.object(launch, "available", side_effect=[False, True]) as ready, patch.object(launch.time, "sleep"):
            with self.assertRaises(launch.ForegroundChanged):
                launch.return_to_menu(root, who._replace(started=790))
            send.assert_not_called()
            close.assert_called_once_with(123)
            poll.return_value.poll.return_value = [(123, 1)]
            launch.return_to_menu(root, who)
            send.assert_called_once_with(123, signal.SIGTERM)
            self.assertEqual(ready.call_count, 2)
            poll.return_value.poll.return_value = []
            with self.assertRaises(TimeoutError):
                launch.return_to_menu(root, who)
            self.assertEqual(ready.call_count, 2)
            (proc/"fd/4").unlink()
            with self.assertRaises(launch.ForegroundChanged):
                launch.return_to_menu(root, who)
            self.assertEqual(send.call_count, 2)

    def test_real_pidfd_only_signals_the_disposable_child(self):
        # Exercise the kernel delivery and exit notification without using a
        # display or ever selecting a real process from the host /proc.
        child_code = """
import os, signal
signal.signal(signal.SIGTERM, lambda *_: os._exit(42))
print("ready", flush=True)
signal.pause()
"""
        with subprocess.Popen([sys.executable, "-I", "-B", "-c", child_code], stdout=subprocess.PIPE) as child:
            try:
                self.assertEqual(child.stdout.readline(), b"ready\n")
                self.process("game", child.pid)
                root = Path("/")
                who = launch.switch_source(root)
                self.assertEqual(who.pid, child.pid)
                with patch.object(launch, "available", side_effect=lambda _: child.poll() == 42):
                    launch.return_to_menu(root, who)
                self.assertEqual(child.returncode, 42)
            finally:
                if child.poll() is None:
                    child.kill()
