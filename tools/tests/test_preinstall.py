"""Test the firmware checklist with CMake, without the SDK, LVGL or a display."""
import json
from pathlib import Path
import subprocess
import tempfile
import unittest

ROOT = Path(__file__).resolve().parents[2]


class Preinstall(unittest.TestCase):
    def setUp(self):
        temp = tempfile.TemporaryDirectory()
        self.addCleanup(temp.cleanup)
        self.source = Path(temp.name)
        self.build = self.source / "out"
        self.manifest = self.source / "preinstall.json"
        (self.source / "CMakeLists.txt").write_text(
            "cmake_minimum_required(VERSION 3.19)\n"
            "project(check NONE)\n"
            f'include("{ROOT}/cmake/pgs-preinstall.cmake")\n'
            "pgs_preinstall_apps(selected)\n"
            'file(WRITE "${CMAKE_BINARY_DIR}/selected" "${selected}")\n'
        )
        self.release = self.source / "release.json"
        self.release.write_text('{"sample":true,"alarm":true}')
        for name in ("menu", "sample", "alarm"):
            app = self.source / "apps" / name
            (app / "base").mkdir(parents=True)
            (app / "base/info.json").write_text("{}")
            (app / "CMakeLists.txt").touch()

    def configure(self, selection):
        self.manifest.write_text(json.dumps(selection))
        return subprocess.run(["cmake", "-S", self.source, "-B", self.build],
                              stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True)

    def test_reconfigure_same_tree(self):
        result = self.configure({"sample": True, "alarm": False})
        self.assertEqual(result.returncode, 0, result.stdout)
        targets = self.build / "selected"
        self.assertEqual(targets.read_text(), "menu;sample")
        self.manifest.write_text('{"sample":false,"alarm":true}')
        subprocess.run(["cmake", "--build", self.build], check=True, stdout=subprocess.PIPE)
        self.assertEqual(targets.read_text(), "menu;alarm")

        self.release.write_text('{"sample":true,"alarm":false}')
        changed = subprocess.run(["cmake", "--build", self.build], text=True,
                                 stdout=subprocess.PIPE, stderr=subprocess.STDOUT)
        self.assertNotEqual(changed.returncode, 0)
        self.assertIn("alarm is disabled in release.json", changed.stdout)

    def test_invalid_firmware(self):
        for selection in ([], {}, {"menu": False}, {"sample": True},
                          {"sample": True, "alarm": "false"}, {"sample": True, "alarm": 1},
                          {"sample": True, "../sample": True}, {"sample": True, "alarm": False, "missing": False}):
            with self.subTest(selection=selection):
                result = self.configure(selection)
                self.assertNotEqual(result.returncode, 0, result.stdout)
                self.assertIn("preinstall.json", result.stdout)

    def test_launcher_always_installed(self):
        result = self.configure({"sample":False, "alarm":False})
        self.assertEqual(result.returncode,0,result.stdout)
        self.assertEqual((self.build/"selected").read_text(),"menu")
        (self.source/"apps/menu/CMakeLists.txt").unlink()
        self.assertNotEqual(self.configure({"sample":False,"alarm":False}).returncode,0)

    def test_repository_checklist(self):
        release = json.loads((ROOT / "release.json").read_text())
        entries = json.loads((ROOT / "preinstall.json").read_text())
        apps = {d.name for d in (ROOT/"apps").iterdir() if d.is_dir() and d.name!="menu" and not d.name.startswith(".")}
        self.assertEqual(set(release), apps)
        self.assertEqual(set(entries), apps)
        for app, enabled in entries.items():
            self.assertIs(type(enabled), bool)
            self.assertIs(type(release[app]), bool)
            self.assertFalse(enabled and not release[app])
        for app in ("benchmark", "template"):
            self.assertFalse(release[app])
        for app in ("nes", "sushi"):
            self.assertTrue(release[app])
            self.assertFalse(entries[app])
        self.assertTrue(entries["quota"])


if __name__ == "__main__":
    unittest.main()
