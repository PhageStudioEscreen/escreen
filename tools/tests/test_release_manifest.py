"""Release selection, not preinstall or the default build, controls official signing."""
import json
from pathlib import Path
import tempfile
import unittest

from tools.ci.release_manifest import selection, check_stage, ROOT


class ReleaseSelection(unittest.TestCase):
    def setUp(self):
        temp = tempfile.TemporaryDirectory()
        self.addCleanup(temp.cleanup)
        self.root = Path(temp.name)
        self.cfg = self.root / "release.json"
        self.cfg.write_text('{"clock":true}')
        self.info = json.loads((ROOT/"apps/template/base/info.json").read_bytes())
        self.info.update(id="clock", package="com.pgsapp.clock.service", version="1.2.3")
        self.info["paths"]["executable"] = "pgs_clock"
        self.file = self.root/"apps/clock/base/info.json"
        self.file.parent.mkdir(parents=True)
        (self.file.parents[1]/"CMakeLists.txt").touch()
        self.file.write_text(json.dumps(self.info))

    def test_independent_and_exact(self):
        (self.root/"preinstall.json").write_text('{"clock":false,"menu":true}')
        chosen = selection(self.root)
        self.assertEqual(set(chosen), {"clock"})
        folder = self.root/"usr/lib/pgs/apps/clock"
        folder.mkdir(parents=True)
        (folder/"info.json").write_bytes(self.file.read_bytes())
        check_stage(self.root, chosen)
        (folder.parent/"unexpected").mkdir()
        with self.assertRaises(ValueError):
            check_stage(self.root, chosen)
        (folder.parent/"unexpected").rmdir()
        (folder/"info.json").write_text(json.dumps(dict(self.info,version="1.2.4")))
        with self.assertRaises(ValueError):
            check_stage(self.root, chosen)

    def test_invalid_selection(self):
        for bad in ['{}','[]','{"clock":1}', '{"clock":true,"clock":false}', '{"missing":true}',
                    '{"../clock":true}', '{"clock":false}']:
            with self.subTest(bad=bad), self.assertRaises(ValueError):
                self.cfg.write_text(bad)
                selection(self.root)
        (self.root/"apps/clock").rename(self.root/"apps/menu")
        self.cfg.write_text('{"menu":true}')
        with self.assertRaisesRegex(ValueError,"system component"):
            selection(self.root)

    def test_no_development_packages(self):
        for field in (self.info, self.info["dependencies"]["pgs_core"]):
            old = field["version"]
            field["version"] += "-dev"
            self.file.write_text(json.dumps(self.info))
            self.assertIn("clock", selection(self.root, stable=False))
            with self.assertRaisesRegex(ValueError,"stable"):
                selection(self.root)
            field["version"] = old
