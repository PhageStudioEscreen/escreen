"""Development signatures must not enroll a publisher or reuse a production key."""
from concurrent.futures import ThreadPoolExecutor
import json
import os
from pathlib import Path
import shutil
import subprocess
import sys
import tempfile
import unittest
from unittest.mock import patch

TOOLS = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(TOOLS))
from escreen_cli import CommandError, development
from escreen_cli.project import snapshot
from pgs_pkg import deployment, formats
from pgs_pkg.sources import custom_label, fingerprint, label, official
from tools.tests.test_deployment import SONAME, elf


class Development(unittest.TestCase):
    def setUp(self):
        folder = tempfile.TemporaryDirectory()
        self.addCleanup(folder.cleanup)
        self.home = Path(folder.name)
        isolated = patch.dict(os.environ, HOME=str(self.home))
        isolated.start()
        self.addCleanup(isolated.stop)

    def test_account_identity_reuse_and_isolation(self):
        key, fp = development.identity("focus")
        self.assertEqual(development.identity("focus"), (key, fp))
        self.assertEqual(development.identity("another"), (key, fp))
        with patch.dict(os.environ, HOME=str(self.home/"someone-else")):
            self.assertNotEqual(development.identity("focus")[1], fp)
        self.assertEqual(key.stat().st_mode & 0o777, 0o600)
        self.assertEqual(key.parent.stat().st_mode & 0o777, 0o700)
        self.assertEqual(len(fp), 64)
        key.chmod(0o644)
        with self.assertRaises(CommandError):
            development.identity("focus")

    def test_no_key_links_or_writable_directory(self):
        key, _ = development.identity("focus")
        alias = key.with_name("alias.key")
        alias.symlink_to(key)
        with self.assertRaises(CommandError):
            development.identity("alias", legacy=True)
        alias.unlink()
        os.link(key, alias)
        with self.assertRaises(CommandError):
            development.identity("focus")
        alias.unlink()
        key.parent.chmod(0o755)
        with self.assertRaises(CommandError):
            development.identity("focus")

    def test_concurrent_first_build_and_no_implicit_migration(self):
        with ThreadPoolExecutor(max_workers=4) as pool:
            keys = list(pool.map(development.identity, ["one", "two", "three", "four"]))
        self.assertEqual(len(set(keys)), 1)
        key, digest = keys[0]
        with self.assertRaises(CommandError):
            development.identity("one", legacy=True)
        old = key.with_name("one.key")
        old.write_bytes(formats.openssl("genpkey", "-algorithm", "Ed25519"))
        old.chmod(0o600)
        before = old.read_bytes()
        self.assertNotEqual(development.identity("one", legacy=True)[1], digest)
        self.assertEqual(development.identity("one"), (key, digest))
        self.assertEqual(before, old.read_bytes())
        key.unlink()
        key.symlink_to(old)
        with self.assertRaises(CommandError):
            development.identity("two")

    def test_never_use_a_copy_of_the_release_key(self):
        key, _ = development.identity("one")
        pub = formats.openssl("pkey", "-in", key, "-pubout").decode()
        with patch.object(development, "official", return_value={"public_key":pub}):
            with self.assertRaises(CommandError):
                development.identity("two")

    def test_official_name_is_not_a_developer_credential(self):
        self.assertIn("Egahp", label(official()))
        for alias in ("Egahp", "egahp", label(official())):
            with self.assertRaises(formats.PackageError):
                custom_label(alias)

    def test_invalid_targets_create_nothing(self):
        for name in ("menu", "../focus", "no_such_example"):
            result = subprocess.run([TOOLS/"escreen", "dev-package", name, "--json", "--out", self.home/"out"],
                                    capture_output=True, text=True, timeout=10)
            self.assertEqual(result.returncode, 2)
            self.assertFalse(json.loads(result.stdout)["artifacts"])
        self.assertFalse(list(self.home.iterdir()))


class Grants(unittest.TestCase):
    """Exercise the real CLI, package installer and deployment policy on a private root."""
    def setUp(self):
        tmp = tempfile.TemporaryDirectory()
        self.addCleanup(tmp.cleanup)
        self.home = Path(tmp.name)
        self.root = self.home/"device"
        self.apps = self.root/"usr/lib/pgs/apps"
        self.apps.mkdir(parents=True)
        self.inbox = self.root/"tmp/boardduet"
        self.inbox.mkdir(mode=0o700, parents=True)
        self.config = self.root/"etc/pgs/sources.json"
        self.share = self.home/"stage/usr/lib/pgs"
        self.library = self.share/"libs/pgs_core/0.1.1"/SONAME
        self.library.parent.mkdir(parents=True)
        self.library.write_bytes(elf(True))
        self.env = dict(os.environ, HOME=str(self.home))

    def pkg(self, *args, ok=True):
        p = subprocess.run([TOOLS/"pgs-pkg", "--root", self.root, *args], env=self.env,
                           capture_output=True, text=True, timeout=15)
        self.assertEqual(p.returncode == 0, ok, (args, p.stdout, p.stderr))
        self.assertNotIn("Traceback", p.stderr)
        return p.stdout if ok else p.stderr

    def build(self, app, version="1.0.0", *flags):
        folder = self.share/"apps"/app
        folder.mkdir(parents=True, exist_ok=True)
        info = formats.load(TOOLS.parent/"apps/template/base/info.json")
        info.update(id=app, author="Egahp", version=version, package=f"com.pgsapp.{app}.service")
        info["paths"]["executable"] = "pgs_"+app
        info["dependencies"]["pgs_core"] = dict(version="0.1.1", soname=SONAME)
        (folder/"info.json").write_text(json.dumps(info))
        (folder/("pgs_"+app)).write_bytes(elf(False))
        (folder/"icon.png").write_bytes((TOOLS.parent/"apps/template/base/icon.png").read_bytes())
        (folder/"resources").mkdir(exist_ok=True)
        (folder/"resources/defaults.json").write_text("{}")
        (folder/info["package"]).write_text(
            f"[D-BUS Service]\nName=com.pgsapp.{app}\nExec=/usr/lib/pgs/apps/{app}/pgs_{app}\n")
        out = self.home/(app+"-"+version)
        cmd = [TOOLS/"escreen", "dev-package", app, "--root", self.home/"stage", "--out", out, "--json", *flags]
        p = subprocess.run(cmd, env=self.env, capture_output=True, text=True, timeout=15)
        self.assertEqual(p.returncode, 0, (p.stdout, p.stderr))
        result = json.loads(p.stdout)["result"]
        self.assertFalse(result["trust_changed"] or result["installed"])
        self.assertEqual(result["scope"], [app])
        self.assertEqual(result["identity"], "legacy-app" if "--legacy-app-key" in flags else "developer")
        pub = out/(result["source"]+".pub")
        self.assertEqual(fingerprint(pub.read_text()), result["fingerprint"])
        return out

    def grant(self, out, *options, ok=True):
        index = out/"index.json"
        app = formats.load(index)["apps"][0]["manifest"]["id"]
        digest = fingerprint(next(out.glob("*.pub")).read_text())
        return self.pkg("source", "trust-dev", app, index, "--fingerprint", digest, *options, ok=ok)

    def stage(self, out):
        archive = next(out.glob("*.pgsapp"))
        with tempfile.TemporaryDirectory(dir=self.home) as tmp:
            copy, app = snapshot(archive, next(out.glob("*.pub")), Path(tmp), 1 << 20)
            shutil.copyfile(copy, self.inbox/(app["sha256"]+".pgsapp"))
        return "install:"+app["sha256"]

    def plan(self, pick):
        return deployment.execute(self.root, dict(action="plan", pick=pick))

    def rejected(self, pick):
        with self.assertRaisesRegex(deployment.Refused, "UNTRUSTED_SOURCE"):
            self.plan(pick)

    def install(self, pick):
        plan = self.plan(pick)
        self.assertIn("unofficial", plan["risks"])  # even a manifest claiming Egahp
        result = deployment.execute(self.root, dict(action="apply", pick=pick, token=plan["token"],
                                                     accept=plan["risks"]))
        self.assertEqual(result["verified"], "installed")

    def test_project_install_marks_the_package_without_editing_the_input(self):
        release = self.build("template", "1.2.3")
        self.grant(release)
        shutil.copy(next(release.glob("*.pgslib")), self.inbox)
        self.install(self.stage(release))
        release.rename(self.home/"released")
        dev = self.build("template", "1.2.3", "--dev-version")
        self.assertEqual(formats.load(self.share/"apps/template/info.json")["version"], "1.2.3")
        self.install(self.stage(dev))
        info, = deployment.execute(self.root, dict(action="inventory"))["items"]
        self.assertEqual(info["version"], "1.2.3-dev")
        self.assertEqual(info["original"]["version"], "1.2.3")
        self.assertEqual(info["source"], info["original"]["source"])
        self.assertEqual(self.plan("restore:template")["version"], "1.2.3")

    def test_same_development_label_requires_changed_bytes_and_same_signer(self):
        from types import SimpleNamespace
        release = self.build("template", "0.1.1")
        self.grant(release, "--allow-new")
        shutil.copy(next(release.glob("*.pgslib")), self.inbox)
        self.install(self.stage(release))
        first = self.build("template", "0.1.1-dev")
        pick = self.stage(first)
        self.assertNotIn("downgrade", self.plan(pick)["risks"])
        self.install(pick)
        with self.assertRaisesRegex(deployment.Refused, "ALREADY_INSTALLED"):
            self.plan(pick)
        # Rebuild with changed content, keeping the same development label.
        (self.share/"apps/template/resources/defaults.json").write_text('{"updated": true}')
        second = self.home/"dev-iteration-2"
        with patch.dict(os.environ, HOME=str(self.home)):
            development.dev_package(SimpleNamespace(app="template", out=second, root=self.home/"stage",
                                                    legacy_app_key=False, revision=None))
        other = self.stage(second)
        self.assertNotEqual(other, pick)
        origin = self.apps/"template/.pgs-origin.json"
        original = origin.read_bytes()
        origin.write_text(json.dumps(dict(formats.load(origin), source="other")))
        with self.assertRaisesRegex(deployment.Refused, "VERSION_CONFLICT"):
            self.plan(other)
        origin.write_bytes(original)
        self.install(other)
        self.assertEqual(formats.load(self.apps/"template/info.json")["version"], "0.1.1-dev")
        self.assertTrue(formats.load(self.apps/"template/resources/defaults.json")["updated"])
        self.assertEqual(self.plan("rollback:template")["version"], "0.1.1-dev")
        self.assertEqual(self.plan("restore:template")["version"], "0.1.1")

    def test_local_and_catalog_updates_compare_with_release_not_live_dev(self):
        first = self.build("template", "1.0.0")
        self.grant(first, "--allow-new")
        shutil.copy(next(first.glob("*.pgslib")), self.inbox)
        self.install(self.stage(first))
        self.install(self.stage(self.build("template", "9.0.0-dev")))
        before = deployment.tree_id(self.apps/"template")
        local = self.build("template", "1.1.0")
        package = next(local.glob("*.pgsapp"))
        self.assertIn("Saved release backup", self.pkg("install-local", package, "--allow-unofficial"))
        self.assertIn("not_newer", self.pkg("install-local", package, "--allow-unofficial", ok=False))
        self.assertIn("allow-downgrade", self.pkg("install-local", next(first.glob("*.pgsapp")),
                                                "--allow-unofficial", ok=False))
        # This developer's local, signed index exercises the repository path without network access.
        update = self.build("template", "1.2.0")
        cache = self.root/"userdata/pgs/cache"
        source = formats.load(update/"index.json")["source"]
        shutil.copy(update/"index.json", cache/f"indexes/{source}.json")
        shutil.copy(next(update.glob("*.pgsapp")), first)
        item, = json.loads(self.pkg("list", "--updates"))
        self.assertEqual((item["installed"], item["backup_current"], item["available"]), ("9.0.0-dev","1.1.0","1.2.0"))
        self.assertIn("Saved release backup", self.pkg("upgrade", "template", "--allow-unofficial"))
        self.assertEqual(json.loads(self.pkg("list", "--updates")), [])
        offer, = formats.load(cache/"updates.json")["offers"]
        self.assertTrue(offer["backup_only"] and offer["current"] and not offer["older"])
        self.assertEqual((offer["installed"], offer["backup_current"]), ("9.0.0-dev","1.2.0"))
        self.assertEqual(json.loads(self.pkg("cache"))["installed"]["count"], 1)
        self.pkg("clean")
        self.assertEqual(deployment.tree_id(self.apps/"template"), before)
        self.assertEqual(self.plan("restore:template")["version"], "1.2.0")
        other = self.build("pomodoro")
        self.install(self.stage(other))
        self.assertEqual(deployment.tree_id(self.apps/"template"), before)

    def test_scoped_grant_extend_disable_and_narrow(self):
        first = self.build("pomodoro")
        other = self.build("template")
        source = formats.load(first/"index.json")["source"]
        self.assertEqual(source, formats.load(other/"index.json")["source"])
        pub = first/(source+".pub")
        pick = self.stage(other)
        self.rejected(pick)
        self.assertFalse(self.config.exists())
        self.pkg("source", "trust-dev", "pomodoro", first/"index.json", "--fingerprint", "0"*64, ok=False)
        self.pkg("source", "add", source, first/"index.json", "--key", pub, ok=False)
        self.grant(first, "--system-app", "menu", ok=False)
        self.assertFalse(self.config.exists())
        self.grant(first)
        self.grant(first, ok=False)
        self.rejected(pick)
        self.pkg("install-local", next(other.glob("*.pgsapp")), "--key", pub, "--allow-unofficial", ok=False)
        self.grant(other)
        sources = formats.load(self.config)["sources"]
        self.assertEqual(len(sources), 1)
        self.assertEqual(sources[0]["apps"], ["pomodoro", "template"])
        self.pkg("source", "disable", source)
        self.rejected(pick)
        self.grant(first, "--replace-grants")
        self.assertFalse(formats.load(self.config)["sources"][0]["enabled"])
        self.pkg("source", "enable", source)
        self.rejected(pick)
        self.grant(first, "--app", "template")
        shutil.copy(next(first.glob("*.pgslib")), self.inbox)
        self.install(pick)

    def test_developer_new_apps_and_system_override(self):
        seed = self.build("pomodoro")
        other = self.build("template")
        system = self.build("setting")
        shutil.copytree(self.share/"apps/setting", self.apps/"setting")
        (self.apps/"setting/info.json").write_text(json.dumps(dict(
            formats.load(self.apps/"setting/info.json"), version="0.1.0")))
        self.grant(system, ok=False)
        self.grant(seed, "--allow-new")
        shutil.copy(next(seed.glob("*.pgslib")), self.inbox)
        self.install(self.stage(other))
        self.install(self.stage(self.build("template", "1.0.1")))
        meta = self.apps/"template/.pgs-origin.json"
        meta.write_text(json.dumps(dict(formats.load(meta), source="someone-else")))
        self.rejected(self.stage(self.build("template", "1.0.2")))
        pick = self.stage(system)
        self.rejected(pick)
        self.grant(seed, "--system-app", "setting")
        self.install(pick)
        self.assertTrue(formats.load(self.apps/"setting/.pgs-origin.json")["system_app"])
        self.grant(seed, "--replace-grants", "--allow-new")
        self.rejected(self.stage(self.build("setting", "1.0.1")))

    def test_legacy_factory_rollback_slot_is_still_protected(self):
        release = self.build("setting")
        shutil.copytree(self.share/"apps/setting", self.apps/"setting")
        shutil.copytree(self.share/"apps/setting", self.apps/".previous-setting")
        (self.apps/"setting/.pgs-origin.json").write_text(json.dumps({"source":"old-lab"}))
        self.grant(release, ok=False)
        self.assertFalse(self.config.exists())
        self.grant(release, "--system-app", "setting")
        self.assertEqual(formats.load(self.config)["sources"][0]["developer"]["system_apps"], ["setting"])

    def test_catalog_and_runtime_obey_same_grants(self):
        seed = self.build("pomodoro")
        self.grant(seed, "--allow-new")
        self.library.write_bytes(elf(True)+b"different")
        other = self.build("template")
        pick = self.stage(other)
        shutil.copy(next(other.glob("*.pgslib")), self.inbox)
        self.rejected(pick)
        source = formats.load(seed/"index.json")["source"]
        shutil.copy(other/"index.json", self.root/f"userdata/pgs/cache/indexes/{source}.json")
        self.assertEqual(json.loads(self.pkg("list")), [])
        self.grant(other)
        self.assertEqual(json.loads(self.pkg("list"))[0]["id"], "template")
        self.install(pick)

    def test_existing_single_app_grant_is_not_silently_expanded(self):
        old = self.home/".config/escreen/development/pomodoro.key"
        old.parent.mkdir(parents=True, mode=0o700)
        old.write_bytes(formats.openssl("genpkey", "-algorithm", "Ed25519"))
        old.chmod(0o600)
        legacy = self.build("pomodoro", "1.0.0", "--legacy-app-key")
        source = formats.load(legacy/"index.json")["source"]
        self.config.parent.mkdir(parents=True)
        self.config.write_text(json.dumps(dict(sources=[dict(id=source, apps=["pomodoro"], enabled=True,
            public_key=(legacy/(source+".pub")).read_text(), priority=1, url=str(legacy/"index.json"))])))
        before = self.config.read_bytes()
        self.grant(legacy, "--allow-new", ok=False)
        shutil.copy(next(legacy.glob("*.pgslib")), self.inbox)
        self.install(self.stage(legacy))
        self.rejected(self.stage(self.build("pomodoro", "1.0.1")))
        self.assertEqual(self.config.read_bytes(), before)
