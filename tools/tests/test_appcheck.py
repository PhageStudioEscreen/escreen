"""Exercise the public CLI in a private source checkout, without SDK or devices."""
import json
from pathlib import Path
import shutil
import subprocess
import tempfile
import unittest

from PIL import Image

ROOT = Path(__file__).resolve().parents[2]


class SourceChecks(unittest.TestCase):
    def setUp(self):
        temp = tempfile.TemporaryDirectory(prefix="app check ")
        self.addCleanup(temp.cleanup)
        self.root = Path(temp.name)
        self.app = self.root/"apps/template"
        shutil.copytree(ROOT/"apps/template", self.app)
        shutil.copy2(ROOT/"apps/icon.png", self.app.parent)
        for name in ("pgs_pkg", "escreen_cli"):
            shutil.copytree(ROOT/"tools"/name, self.root/"tools"/name)
        self.cli = self.root/"tools/escreen"
        shutil.copy2(ROOT/"tools/escreen", self.cli)
        shutil.copy2(ROOT/".clang-format", self.root)
        self.info = self.app/"base/info.json"
        self.icon = self.app/"base/icon.png"
        self.defaults = self.app/"resources/defaults.json"

    def invoke(self, *args, code=None):
        p = subprocess.run([self.cli, *args, "--json"], cwd=self.root.parent, text=True,
                           capture_output=True, timeout=25)
        self.assertEqual(p.returncode, 2 if code else 0, (p.stdout, p.stderr))
        result = json.loads(p.stdout)
        self.assertEqual(result["status"], "error" if code else "ok")
        self.assertNotIn(str(self.root), p.stdout)
        if code:
            self.assertIn(code, [e["code"] for e in result["errors"]], result)
        return result

    def test_template_and_discovery(self):
        self.assertIn("check", self.invoke("capabilities")["result"]["commands"])
        self.assertEqual(self.invoke("check")["result"]["apps"], ["template"])
        self.invoke("check", "template")
        self.invoke("check", "../template", code="APP-01")
        self.invoke("check", "missing", code="APP-01")
        self.invoke("check", "--all", "template", code="BAD_ARGUMENTS")
        self.invoke("check", "--root", self.root/"empty", code="APP-11")
        (self.app/"src/lv_conf_self.h").unlink()
        self.invoke("check", "--all", code="APP-01")

    def test_build_identity(self):
        (self.app/"CMakeLists.txt").write_text("# pgs_app(template)\npgs_app(other)\n")
        self.invoke("check", code="APP-02")
        (self.app/"main.c").write_text('pgs_startup_begin("old");')
        self.assertEqual(len(self.invoke("check", code="APP-02")["errors"]), 2)

    def test_manifest_fields(self):
        data = json.loads(self.info.read_bytes())
        for key, value in [
            ("id", "mismatch"), ("author", " "), ("name", {"en": "Clock"}),
            ("description", {}), ("version", "1.2"), ("index", True),
            ("dependencies", {"pgs_core": {"version": "0.1.1", "soname": "manual"}}),
            ("paths", dict(data["paths"], config="../outside.json")),
            ("paths", dict(data["paths"], defaults="assets/defaults.json")),
            ("paths", dict(data["paths"], hardware=data["paths"]["defaults"])),
            ("package", "wrong.service"),
        ]:
            with self.subTest(key=key, value=value):
                self.info.write_text(json.dumps({**data, key: value}))
                error = self.invoke("check", code="APP-03")["errors"][0]
                self.assertEqual(error["path"], "apps/template/base/info.json")

    def test_json_and_resource_boundary(self):
        for data in (b"[]", b"{", b'{"a":1,"a":2}', b'{"x":NaN}', b'{"x":1e998}', b'{"x":"\xff"}'):
            self.defaults.write_bytes(data)
            self.invoke("check", code="APP-05")
        self.defaults.write_text('{"path":"assets/only.png"}')
        self.invoke("check", code="APP-06")
        self.defaults.write_text('{}')
        main = self.app/"main.c"
        with main.open("a") as file:
            file.write('\n#include "assets/icons.h"\n// "assets/unused.png"\n')
        self.invoke("check")
        with main.open("a") as file:
            file.write('const char *bad = "assets/title.png";\n')
        self.invoke("check", code="APP-06")

    def test_selection_and_symlinks(self):
        data = json.loads(self.info.read_bytes())
        data["paths"].update(config="current", defaults="resources/default.current")
        self.info.write_text(json.dumps(data))
        link = self.app/"resources/default.current"
        link.write_text("app:resources/unknown\n")
        self.invoke("check", code="APP-06")
        link.write_text("app:resources/defaults.json\n")
        self.invoke("check")
        self.defaults.unlink()
        self.defaults.symlink_to(self.info)
        self.invoke("check", code="APP-06")

    def test_invalid_png(self):
        original = self.icon.read_bytes()
        for content in (b"not png", original[:48], original[:-30]):
            self.icon.write_bytes(content)
            self.invoke("check", code="APP-04")
        # A standalone transparent foreground is not a launcher icon.
        shutil.copy2(ROOT/"apps/pomodoro/assets/foreground.png", self.icon)
        self.invoke("check", code="APP-04")
        for size, mode in ((95, "RGBA"), (96, "RGB"), (96, "RGBA")):
            Image.new(mode, (size, size), "red").save(self.icon)
            self.invoke("check", code="APP-04")

    def test_schema_and_current_runtime(self):
        (self.root/"cmake").mkdir()
        (self.root/"cmake/pgs-runtime.cmake").write_text('set(PGS_CORE_VERSION "9.9.9")')
        self.invoke("check", code="APP-03")
        (self.root/"cmake/pgs-runtime.cmake").unlink()
        shutil.copytree(ROOT/"apps/setting", self.root/"apps/setting")
        defaults = self.root/"apps/setting/resources/defaults.json"
        data = json.loads(defaults.read_bytes())
        data["display"]["dim_brightness"] = data["display"]["brightness"]
        defaults.write_text(json.dumps(data))
        self.invoke("check", "setting", code="APP-07")
        shutil.copytree(ROOT/"apps/pomodoro", self.root/"apps/pomodoro")
        defaults = self.root/"apps/pomodoro/resources/defaults.json"
        data = json.loads(defaults.read_bytes())
        data.update(rounds=False, tone="missing.wav")
        defaults.write_text(json.dumps(data))
        self.assertEqual(len(self.invoke("check", "pomodoro", code="APP-07")["errors"]), 2)

    def test_formatter_is_explicit_and_repeatable(self):
        self.assertIn("format", self.invoke("capabilities")["result"]["commands"])
        main = self.app/"main.c"
        main.write_text("int main( ){return 0;}")
        self.defaults.write_bytes('{"名字":"时钟","items":[1,2]}'.encode())
        original = main.read_bytes(), self.defaults.read_bytes()
        untouched = self.app/"assets/example.c"
        untouched.parent.mkdir(exist_ok=True)
        untouched.write_text("/* generated */ int   x;")
        conf = self.app/"src/lv_conf_self.h"
        original_header = conf.read_bytes()
        result = self.invoke("format", "template", code="APP-10")
        self.assertIn("APP-09", [e["code"] for e in result["errors"]])
        self.assertEqual(original, (main.read_bytes(), self.defaults.read_bytes()))
        result = self.invoke("format", "--write", "template")
        self.assertEqual(len(result["result"]["written"]), 2)
        self.assertEqual(json.loads(self.defaults.read_bytes()), json.loads(original[1]))
        self.assertEqual(untouched.read_text(), "/* generated */ int   x;")
        self.assertEqual(conf.read_bytes(), original_header)
        self.invoke("format", "--check", "--all")
        self.assertFalse(self.invoke("format", "--write")["result"]["written"])

    def test_formatter_does_not_rewrite_on_bad_input(self):
        main = self.app/"main.c"
        main.write_text("int  x;")
        self.defaults.write_text('{"x":1,"x":2}')
        self.invoke("format", "--write", code="APP-05")
        self.assertEqual(main.read_text(), "int  x;")
        self.defaults.unlink()
        self.defaults.symlink_to(self.info)
        self.invoke("format", "--write", code="APP-01")
        self.assertTrue(self.defaults.is_symlink())
        self.invoke("format", "--write", "--check", code="BAD_ARGUMENTS")

    def test_reference_and_index(self):
        other = self.root/"apps/keyboard"
        for directory in ("base", "src"):
            (other/directory).mkdir(parents=True)
        for name in ("base/info.json", "base/icon.png", "src/lv_conf_self.h", "CMakeLists.txt", "main.c"):
            shutil.copy2(ROOT/"apps/keyboard"/name, other/name)
        theme = other/"resources/themes/default"
        theme.mkdir(parents=True)
        (other/"resources/default.current").write_text("app:resources/themes/default/config.json")
        (theme/"config.json").write_text('{"videos":[{"paths":[]}],"gifs":[{"enable":false,"path":"bad.gif"}]}')
        self.assertEqual(len(self.invoke("check", "keyboard", code="APP-07")["errors"]), 2)
        (theme/"config.json").write_text("{}")
        info = json.loads(self.info.read_bytes())
        info["index"] = json.loads((other/"base/info.json").read_bytes())["index"]
        self.info.write_text(json.dumps(info))
        self.invoke("check", "--all", code="APP-08")
        self.invoke("check", "template")


if __name__ == "__main__":
    unittest.main()
