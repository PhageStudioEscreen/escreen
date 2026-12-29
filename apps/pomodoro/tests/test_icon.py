"""Check launcher compositing without modifying any source image."""
from pathlib import Path
import shutil
import subprocess
from tempfile import TemporaryDirectory

from PIL import Image

APP = Path(__file__).resolve().parents[1]
MASTER = APP.parent / "icon.png"
OUTPUTS = ["base/icon.png", "assets/foreground.png", "resources/focus.png",
           "resources/short.png", "resources/long.png"]


def pixels(path):
    with Image.open(path) as image:
        assert image.size == (96, 96) and image.mode == "RGBA", path
        assert image.getchannel("A").getextrema() == (0, 255), path
        return list(image.getdata())


def check_layers():
    result, front, *logos = [pixels(APP / name) for name in OUTPUTS]
    raw = subprocess.check_output(["ffmpeg", "-v", "error", "-nostdin", "-i", MASTER,
                                   "-vf", "scale=96:96:flags=area,format=rgba", "-f", "rawvideo", "-"])
    assert len(raw) == 96 * 96 * 4
    for i, (output, mark) in enumerate(zip(result, front)):
        x, y = i % 96, i // 96
        if mark[3] == 0:
            assert bytes(output) == raw[i * 4:i * 4 + 4], (x, y, "changed outside mark")
        else:
            assert 12 <= x < 84 and 11 <= y < 85, (x, y, "insufficient margin")
            if mark[3] == 255:
                assert output == mark, (x, y, "foreground changed")
    with Image.open(APP / OUTPUTS[1]) as image:
        x0, y0, x1, y1 = image.getbbox()
        assert 64 <= x1 - x0 <= 72 and 66 <= y1 - y0 <= 74
        assert abs(x1 + x0 - 96) <= 2 and abs(y1 + y0 - 96) <= 2
    for logo in logos:
        assert all(pixel[3] == 0 for pixel in logo[:96] + logo[-96:] + logo[::96] + logo[95::96])
    assert len({logo[48 * 96 + 32] for logo in logos}) == 3


def check_renderer():
    with TemporaryDirectory() as tmp:
        root = Path(tmp)
        app = root / "pomodoro"
        for folder in ("assets", "base", "resources"):
            (app / folder).mkdir(parents=True)
        for file in ("icon.svg", "render-logos.sh"):
            shutil.copy2(APP / "assets" / file, app / "assets")
        script = app / "assets/render-logos.sh"
        master = root / MASTER.name
        shutil.copyfile(MASTER, master)
        for _ in range(2):
            subprocess.run([script], check=True)
            assert MASTER.read_bytes() == master.read_bytes()
            for file in OUTPUTS:
                assert pixels(app / file) == pixels(APP / file), file
        master.unlink()
        before = [(app / file).read_bytes() for file in OUTPUTS]
        for invalid in (None, b"bad PNG"):
            if invalid:
                master.write_bytes(invalid)
            assert subprocess.run([script], capture_output=True).returncode != 0
            assert before == [(app / file).read_bytes() for file in OUTPUTS]


if __name__ == "__main__":
    check_layers()
    check_renderer()
    print("PASS: alpha, frame, margins, centering, phase logos, repeatability and failed input")
