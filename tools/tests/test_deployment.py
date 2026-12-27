"""Run real signed upgrades against private temporary EScreen roots, never a live board."""
import json
from pathlib import Path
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
