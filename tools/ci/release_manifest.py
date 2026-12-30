"""Explicit official channel, independent of developer defaults and firmware preload."""
import argparse
from pathlib import Path
import sys

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / "tools"))
from pgs_pkg.formats import check_metadata, identifier, load, require


def selection(root=ROOT, *, stable=True):
    raw = load(root / "release.json")
    selected = {}
    for name, enabled in raw.items():
        identifier(name)
        require(type(enabled) is bool, f"{name}: expected true or false in release.json")
        folder = root / "apps" / name
        require(not folder.is_symlink() and (folder / "CMakeLists.txt").is_file()
                and (folder / "base/info.json").is_file(), f"{name}: unknown release entry")
        if not enabled:
            continue
        require(name != "menu", "menu is a system component, not an installable app")
        info = load(folder / "base/info.json", 65536)
        check_metadata(info)
        require(info["id"] == name, f"{name}: manifest ID mismatch")
        core = info["dependencies"]["pgs_core"]["version"]
        if stable:
            require(not info["version"].endswith("-dev") and not core.endswith("-dev"),
                    f"{name}: choose a stable app and core version before release")
        selected[name] = (info["version"], core)
    require(selected, "release.json selects no applications")
    return selected


def check_stage(stage, selected):
    apps = stage / "usr/lib/pgs/apps"
    require(not apps.is_symlink() and {p.name for p in apps.iterdir()} == set(selected),
            "staged application set differs from release.json")
    for name, expected in selected.items():
        folder = apps / name
        require(folder.is_dir() and not folder.is_symlink(), f"{name}: invalid staged application")
        info = load(folder / "info.json", 65536)
        require(info["id"] == name and (info["version"], info["dependencies"]["pgs_core"]["version"]) == expected,
                f"{name}: wrong staged ID or version")


def main():
    parser = argparse.ArgumentParser(description=__doc__, allow_abbrev=False)
    parser.add_argument("--stage", type=Path)
    parser.add_argument("--app", action="append")
    parser.add_argument("--wrapper", action="store_true")
    if "--wrapper" not in sys.argv:
        parser.add_argument("--lint", action="store_true", help="structural checks for development CI")
    else:
        for option in ("--source", "--key", "--out", "--repo", "--tag", "--revision", "--previous", "--runtime-root"):
            parser.add_argument(option)
        parser.add_argument("--full", action="store_true")
        parser.add_argument("--dev-version", action="store_true")
    args = parser.parse_args()
    names = [identifier(name) for name in args.app or ()]
    if args.wrapper and args.source != "official":
        print(" ".join(names))
        return
    selected = selection(stable=not getattr(args,"lint",False))
    if names:
        require(set(names) <= selected.keys(), "application not enabled in release.json")
        selected = {name: selected[name] for name in names}
    if args.stage:
        check_stage(args.stage, selected)
    print(" ".join(selected))


if __name__ == "__main__":
    try:
        main()
    except (ValueError, KeyError, TypeError, OSError) as exc:
        sys.exit(f"release preflight: {exc}")
