#!/usr/bin/env python3
"""Check a staged rootfs without executing target binaries or changing the image."""
import argparse
import json
import os
import re
import subprocess
import tempfile
from pathlib import Path


def dynamic_tags(binary: Path) -> dict[str, list[str]]:
    output = subprocess.check_output(
        ["readelf", "-W", "-d", binary], env={**os.environ, "LC_ALL": "C"}, text=True
    )
    tags = {}
    for tag, value in re.findall(r"\((NEEDED|SONAME|RPATH|RUNPATH)\)[^\n]*?\[(.*?)\]", output):
        tags.setdefault(tag, []).append(value)
    return tags


def check_runtime(executable: Path, dependency: dict, root: Path, prefix: Path) -> None:
    version, soname = dependency["version"], dependency["soname"]
    assert re.fullmatch(r"[0-9]+\.[0-9]+\.[0-9]+", version)
    assert re.fullmatch(r"libpgs_core_[0-9a-f]{16}\.so\." + re.escape(version), soname)
    slot = f"libs/pgs_core/{version}"
    library = root / prefix.relative_to("/") / "lib/pgs" / slot / soname
    assert library.is_file() and not library.is_symlink(), library
    assert dynamic_tags(library)["SONAME"] == [soname]
    tags = dynamic_tags(executable)
    assert [t for t in tags["NEEDED"] if t.startswith("libpgs_core")] == [soname]
    # Buildroot's final fix-rpath converts $ORIGIN to an absolute path on the target.
    search = tags.get("RUNPATH", []) + tags.get("RPATH", [])
    assert search in ([f"$ORIGIN/../../{slot}"], [f"{prefix}/lib/pgs/{slot}"]), search


def check_bundles(root: Path, prefix: Path, apps: list[str], runtime_root: Path) -> None:
    install = root / prefix.relative_to("/")
    share = install / "lib/pgs"
    bundles = share / "apps"
    assert bundles.is_dir(), bundles
    if not apps:
        apps = sorted(p.name for p in bundles.iterdir() if not p.name.startswith("."))
    assert apps
    for name in apps:
        bundle = bundles / name
        assert not bundle.is_symlink()
        manifest = json.loads((bundle / "info.json").read_text())
        assert manifest["id"] == name and manifest["description"]["zh-cn"]
        service = "com.pgsapp." + name + ".service"
        assert manifest["package"] == service
        paths = manifest["paths"]
        assert paths["executable"] == "pgs_" + name
        executable = bundle / paths["executable"]
        assert executable.is_file() and not executable.is_symlink() and os.access(executable, os.X_OK)
        check_runtime(executable, manifest["dependencies"]["pgs_core"], runtime_root, prefix)
        assert (bundle / "icon.png").is_file()
        for field in ("config", "defaults", "hardware"):
            if field in paths:
                assert not {"", ".", ".."}.intersection(paths[field].split("/")), paths[field]
        assert paths["config"]
        factory = bundle / paths["defaults"]
        assert paths["defaults"].startswith("resources/") and factory.is_file() and not factory.is_symlink()
        assert not factory.stat().st_mode & 0o222, factory
        if paths["config"].endswith(".json"):
            assert isinstance(json.loads(factory.read_text()), dict)
        if paths["config"] == "current":
            choice = factory.read_text().strip()
            assert choice.startswith("app:resources/") and (bundle / choice[4:]).is_file()
        if "hardware" in paths:
            hardware = bundle / paths["hardware"]
            assert hardware.is_file() and not hardware.samefile(factory)
            assert not hardware.stat().st_mode & 0o222, hardware
        registration = install / "share/dbus-1/services" / service
        assert registration.is_symlink() and not os.path.isabs(os.readlink(registration))
        assert registration.resolve() == (bundle / service).resolve()
        lines = registration.read_text().splitlines()
        assert f"Name=com.pgsapp.{name}" in lines
        assert f"Exec={prefix}/lib/pgs/apps/{name}/pgs_{name}" in lines
        assert not (install / "bin" / executable.name).exists()
        assert not list(bundle.rglob("OPPOSans-*.ttf"))
        assert not (install / "share/pgs" / ("menu" if name == "menu" else "apps/" + name) / "info.json").exists()
    init = root / "etc/init.d/S32escreen"
    if init.is_file():
        assert f"launcher={prefix}/lib/pgs/apps/menu/pgs_menu" in init.read_text()
        assert (share / "fonts/OPPOSans-M.ttf").is_file()
        publisher = share / "tools/pgs_pkg/official.pub"
        assert publisher.read_bytes() == (Path(__file__).resolve().parents[2] / "tools/pgs_pkg/official.pub").read_bytes()
        assert not publisher.stat().st_mode & 0o222
        assert (install / "bin/pgs-pkg").is_file()
    print("Verified:", ", ".join(apps))


def check_migration(root: Path) -> None:
    old = root / "usr/share/pgs"
    original = {
        "menu/resources/config.json": '{"current":"keyboard"}',
        "apps/keyboard/resources/themes/current": "/usr/share/pgs/apps/keyboard/themes/default/config.json",
        "apps/nes/current": "/usr/share/pgs/apps/nes/resources/roms/Mario.nes",
        "apps/nes/resources/roms/Mario.srm": "saved",
        "apps/flappybird/best": "43",
    }
    for path, value in original.items():
        (old / path).parent.mkdir(parents=True, exist_ok=True)
        (old / path).write_text(value)
    (root / "userdata/nes").mkdir(parents=True)
    (root / "userdata/nes/Mario.srm").write_text("external")
    script = Path(__file__).resolve().parents[2] / "tools/migrate-pgs-data.sh"
    command = ["sh", script, root]
    subprocess.run(command, check=True)
    data = root / "userdata/pgs/apps"
    assert (data / "menu/config.json").read_text() == original["menu/resources/config.json"]
    assert (data / "keyboard/current").read_text() == "app:resources/themes/default/config.json"
    assert (data / "nes/current").read_text() == "app:resources/roms/Mario.nes"
    assert (data / "nes/saves/bundle/Mario.srm").read_text() == "saved"
    assert (data / "nes/saves/external/Mario.srm").read_text() == "external"
    assert (data / "flappybird/best").read_text() == "43"
    (data / "flappybird/best").write_text("50")
    subprocess.run(command, check=True)
    assert (data / "flappybird/best").read_text() == "50"
    assert all((old / path).read_text() == value for path, value in original.items())
    print("Migration and repeat without overwrite: PASS")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("root", type=Path, help="Buildroot target or a staged DESTDIR")
    parser.add_argument("apps", nargs="*", help="expected application IDs (default: discover)")
    parser.add_argument("--prefix", type=Path, default=Path("/usr"))
    parser.add_argument("--runtime-root", type=Path, help="separate staged root with the required shared libraries")
    args = parser.parse_args()
    check_bundles(args.root.resolve(), args.prefix, args.apps, (args.runtime_root or args.root).resolve())
    with tempfile.TemporaryDirectory() as tmp:
        check_migration(Path(tmp))
