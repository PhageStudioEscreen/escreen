"""Prepare installable, temporary personal channels without touching a real repository."""
import json
from pathlib import Path
import shutil
import sys
import tempfile
import unittest

TOOLS = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(TOOLS))
from pgs_publish import prepare
from pgs_pkg import formats
from pgs_pkg.client import Client
from pgs_pkg.local import inspect
from tools.tests.test_deployment import SONAME, elf


class PersonalRelease(unittest.TestCase):
    def setUp(self):
        temp = tempfile.TemporaryDirectory()
        self.addCleanup(temp.cleanup)
        self.base = Path(temp.name)
        self.stage = self.base/"stage"
        self.key = self.base/"example.key"
        formats.openssl("genpkey","-algorithm","Ed25519","-out",self.key)
        share = self.stage/"usr/lib/pgs"
        lib = share/"libs/pgs_core/0.1.1"/SONAME
        lib.parent.mkdir(parents=True)
        lib.write_bytes(elf(True))
        folder = share/"apps/template"
        (folder/"resources").mkdir(parents=True)
        self.manifest = folder/"info.json"
        self.info = formats.load(TOOLS.parent/"apps/template/base/info.json")
        self.info["dependencies"]["pgs_core"] = dict(version="0.1.1",soname=SONAME)
        self.set_version("0.1.0")
        (folder/"pgs_template").write_bytes(elf(False))
        shutil.copyfile(TOOLS.parent/"apps/template/base/icon.png",folder/"icon.png")
        (folder/"resources/defaults.json").write_text("{}")
        (folder/self.info["package"]).write_text(
            "[D-BUS Service]\nName=com.pgsapp.template\nExec=/usr/lib/pgs/apps/template/pgs_template\n")
        self.one = self.base/"one"
        self.repo = "sample/escreen-template"

    def set_version(self, number):
        self.info["version"] = number
        self.manifest.write_text(json.dumps(self.info))

    def test_offline_installable_and_no_private_files(self):
        row = prepare(self.stage,"template",self.key,self.one)
        self.assertEqual(set(row["files"]), {p.name for p in self.one.iterdir()})
        self.assertEqual(len(row["files"]),5)
        self.assertFalse(any(b"PRIVATE KEY" in f.read_bytes() for f in self.one.iterdir()))
        item, _, _, _ = inspect(Client(self.base/"dev"),next(self.one.glob("*.pgsapp")),next(self.one.glob("*.pub")))
        self.assertEqual((item["status"],item["source"]),("ready",row["source"]))
        with self.assertRaisesRegex(ValueError,"OUTPUT_EXISTS"):
            prepare(self.stage,"template",self.key,self.one)

    def test_history_retains_previous_immutable_url_and_refuses_rollbacks(self):
        first = prepare(self.stage,"template",self.key,self.one,self.repo)
        prior = self.one/"index.json"
        new = self.base/"next"
        for version in ("0.1.0","0.0.9"):
            self.set_version(version)
            with self.assertRaisesRegex(ValueError,"VERSION_EXISTS"):
                prepare(self.stage,"template",self.key,new,self.repo,prior)
        self.set_version("0.1.1")
        with self.assertRaisesRegex(ValueError,"WRONG_FEED"):
            prepare(self.stage,"template",self.key,new,"other/escreen-template",prior)
        second = prepare(self.stage,"template",self.key,new,self.repo,prior)
        self.assertGreater(second["revision"],first["revision"])
        self.assertEqual(first["source"],second["source"])
        index = formats.load(new/"index.json")
        self.assertIn("/v0.1.0/",index["history"][0]["asset"]["url"])
        self.assertIn("/v0.1.1/",index["apps"][0]["asset"]["url"])
        old = formats.load(prior)
        old["revision"] += 1
        prior.write_text(json.dumps(old))
        with self.assertRaises(ValueError):
            prepare(self.stage,"template",self.key,self.base/"changed",self.repo,prior)

    def test_not_an_official_or_development_build(self):
        with self.assertRaisesRegex(ValueError,"OFFICIAL_REPO"):
            prepare(self.stage,"template",self.key,self.one,"PhageStudioEscreen/escreen")
        with self.assertRaisesRegex(ValueError,"VERSION_CHANGED"):
            prepare(self.stage,"template",self.key,self.one,expected_version="1.0.0")
        self.set_version("1.2.3-dev")
        with self.assertRaisesRegex(ValueError,"DEV_VERSION"):
            prepare(self.stage,"template",self.key,self.one)
        self.assertFalse(self.one.exists())
