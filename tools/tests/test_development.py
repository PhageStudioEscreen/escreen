"""Development signatures must not enroll a publisher or reuse a production key."""
import json
import os
from pathlib import Path
import subprocess
import sys
import tempfile
import unittest
from unittest.mock import patch

TOOLS = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(TOOLS))
from escreen_cli import CommandError, development


class Development(unittest.TestCase):
    def setUp(self):
        folder = tempfile.TemporaryDirectory()
        self.addCleanup(folder.cleanup)
        self.home = Path(folder.name)
        isolated = patch.dict(os.environ, HOME=str(self.home))
        isolated.start()
        self.addCleanup(isolated.stop)

    def test_private_identity_reuse_and_app_isolation(self):
        key, fp = development.identity("focus")
        self.assertEqual(development.identity("focus"), (key, fp))
        self.assertNotEqual(development.identity("another")[1], fp)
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
            development.identity("alias")
        alias.unlink()
        os.link(key, alias)
        with self.assertRaises(CommandError):
            development.identity("focus")
        alias.unlink()
        key.parent.chmod(0o755)
        with self.assertRaises(CommandError):
            development.identity("focus")

    def test_invalid_targets_create_nothing(self):
        for name in ("menu", "../focus", "no_such_example"):
            result = subprocess.run([TOOLS/"escreen", "dev-package", name, "--json", "--out", self.home/"out"],
                                    capture_output=True, text=True, timeout=10)
            self.assertEqual(result.returncode, 2)
            self.assertFalse(json.loads(result.stdout)["artifacts"])
        self.assertFalse(list(self.home.iterdir()))
