"""Source-side edits operate on exactly one manifest, never the actual checkout."""
import json
from pathlib import Path
import sys
import tempfile
import unittest
from unittest.mock import patch

TOOLS = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(TOOLS))
from escreen_cli import CommandError, workspace


class Workspace(unittest.TestCase):
    def setUp(self):
        folder = tempfile.TemporaryDirectory()
        self.addCleanup(folder.cleanup)
        root = Path(folder.name)
        change = patch.object(workspace, "ROOT", root)
        change.start()
        self.addCleanup(change.stop)
        self.path = root/"apps/template/base/info.json"
        self.path.parent.mkdir(parents=True)
        self.info = json.loads((TOOLS.parent/"apps/template/base/info.json").read_bytes())
        self.info.update(extra={"unchanged": True})
        self.path.write_text(json.dumps(self.info))
        self.path.chmod(0o640)
        self.view = workspace.app_info("template")
        self.fields = dict(self.view)
        del self.fields["app"]

    def save(self, **overrides):
        return workspace.app_info("template", json.dumps(dict(self.fields, **overrides)).encode())

    def test_edit_compare_and_swap(self):
        result = self.save(version="1.2.3", author="Lin", name_zh="时钟", description_en="Time")
        self.assertNotEqual(result["revision"], self.view["revision"])
        self.assertEqual(result, workspace.app_info("template"))
        self.assertEqual(self.path.stat().st_mode & 0o777, 0o640)
        self.info.update(version="1.2.3", author="Lin")
        self.info["name"]["zh-cn"] = "时钟"
        self.info["description"]["en"] = "Time"
        self.assertEqual(json.loads(self.path.read_bytes()), self.info)
        with self.assertRaises(CommandError) as changed:
            self.save(author="old")
        self.assertEqual(changed.exception.code, "MANIFEST_CHANGED")
        self.assertEqual(json.loads(self.path.read_bytes()), self.info)

    def test_dev_version_does_not_change_runtime_dependency(self):
        for bad in ("v0.1.1-dev", "0.1.1-dev-dev", "0.1.1-DEV", "0.1.1-beta", "0.1-dev",
                    "0.01.1-dev", "0.1.1-dev/other", "999999999.999999999.999999999-dev"):
            with self.assertRaises(CommandError, msg=bad):
                self.save(version=bad)
        saved = self.save(version="0.1.1-dev")
        self.assertEqual(saved["version"], "0.1.1-dev")
        self.assertEqual(json.loads(self.path.read_bytes())["dependencies"], self.info["dependencies"])

    def test_no_path_or_manifest_escape(self):
        before = self.path.read_bytes()
        for invalid in (dict(version="1.2"), dict(version="01.2.3"), dict(author=" "), dict(name_zh="bad\nname"),
                        dict(description_en=""), dict(package="system"), dict(id="other"), dict(index=42)):
            with self.assertRaises(CommandError):
                self.save(**invalid)
        for app in ("..", "template/../template", "/tmp", "other"):
            with self.assertRaises(CommandError):
                workspace.app_info(app)
        self.assertEqual(self.path.read_bytes(), before)
        actual = self.path.rename(self.path.parent/"elsewhere")
        self.path.symlink_to(actual)
        with self.assertRaises(CommandError):
            self.save(version="2.0.0")
        self.assertEqual(actual.read_bytes(), before)
