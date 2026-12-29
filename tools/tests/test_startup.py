"""Run the actual LVGL startup and black-fade tests against a PC settings build."""
import json
import os
from pathlib import Path
import shlex
import shutil
import subprocess
import tempfile
import unittest

ROOT = Path(__file__).resolve().parents[2]


@unittest.skipUnless(os.getenv("PGS_TEST_SIM_BUILD"), "set PGS_TEST_SIM_BUILD to a PC build with setting")
class Startup(unittest.TestCase):
    def test_startup_and_handover(self):
        build = Path(os.environ["PGS_TEST_SIM_BUILD"]).resolve()
        core = json.loads((build/"apps/setting/info.json").read_text())["dependencies"]["pgs_core"]
        lib = build/"libs/pgs_core"/core["version"]/core["soname"]
        flags = subprocess.check_output(["pkg-config", "--cflags", "sdl2", "freetype2", "dbus-1"], text=True)
        with tempfile.TemporaryDirectory() as tmp:
            work = Path(tmp)
            cc = ["cc", "-DPC_SIM=1", "-I.", "-Iutils", "-Imodules", "-Imodules/cjson", "-Iapps/setting/src",
                  *shlex.split(flags)]
            for name, extra in (("transition", []), ("startup", ["utils/pgs_startup.c"]), ("preview", ["-ljpeg"])):
                subprocess.run([*cc, f"sim/tools/test_{name}.c", *extra, lib, "-pthread", "-Wl,-rpath,"+str(lib.parent),
                                "-o", work/name], cwd=ROOT, check=True, timeout=30)
            subprocess.run([work/"transition"], cwd=ROOT, check=True, timeout=6)
            subprocess.run([work/"preview"], cwd=ROOT, check=True, timeout=8)
            # Simulate a damaged icon without modifying the source bundle.
            dst = work/"apps/setting"
            (dst/"base").mkdir(parents=True)
            (dst/"resources").mkdir()
            for file in ("base/info.json", "resources/defaults.json"):
                shutil.copyfile(ROOT/"apps/setting"/file, dst/file)
            (dst/"base/icon.png").write_bytes(b"invalid")
            for mode, share in (("icon", ROOT), ("fallback", work)):
                env = dict(PATH=os.defpath, HOME=tmp, PGS_SHARE_DIR=str(share), PGS_DATA_DIR=str(work/"data"),
                           PGS_FONT_PATH=str(ROOT/"apps/menu/resources/OPPOSans-M.ttf"), SDL_VIDEODRIVER="x11",
                           SDL_AUDIODRIVER="dummy")
                subprocess.run(["xvfb-run", "-a", "-s", "-screen 0 1024x600x24 -nolisten tcp", work/"startup", mode],
                               env=env, cwd=work, check=True, timeout=12)


if __name__ == "__main__":
    unittest.main()
