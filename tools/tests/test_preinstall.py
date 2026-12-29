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
        for name in ("menu", "sample", "alarm", "unlisted"):
            app = self.source / "apps" / name
            (app / "base").mkdir(parents=True)
            (app / "base/info.json").write_text("{}")
            (app / "CMakeLists.txt").touch()

    def configure(self, selection):
        self.manifest.write_text(json.dumps(selection))
        return subprocess.run(["cmake", "-S", self.source, "-B", self.build],
                              stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True)

    def test_reconfigure_same_tree(self):
        result = self.configure({"menu": True, "sample": True, "alarm": False})
        self.assertEqual(result.returncode, 0, result.stdout)
        targets = self.build / "selected"
        self.assertEqual(targets.read_text(), "menu;sample")
        self.manifest.write_text('{"menu":true,"sample":false,"alarm":true}')
        subprocess.run(["cmake", "--build", self.build], check=True, stdout=subprocess.PIPE)
        self.assertEqual(targets.read_text(), "menu;alarm")

    def test_invalid_firmware(self):
        for selection in ([], {}, {"menu": False}, {"sample": True},
                          {"menu": True, "alarm": "false"}, {"menu": True, "alarm": 1},
                          {"menu": True, "../sample": True}, {"menu": True, "missing": True}):
            with self.subTest(selection=selection):
                result = self.configure(selection)
                self.assertNotEqual(result.returncode, 0, result.stdout)
                self.assertIn("preinstall.json", result.stdout)

    def test_repository_checklist(self):
        # A new application stays opt-in. Never use directory discovery as a
        # fallback when the manifest is missing or contains a misspelled ID.
        entries = json.loads((ROOT / "preinstall.json").read_text())
        self.assertIs(entries["menu"], True)
        for app, enabled in entries.items():
            self.assertIs(type(enabled), bool)
            self.assertTrue((ROOT / "apps" / app / "base/info.json").is_file(), app)


if __name__ == "__main__":
    unittest.main()
