"""Explicit application lists: the firmware preload is a subset of the official channel."""
import argparse
from pathlib import Path
import sys

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / "tools"))
from pgs_pkg.formats import check_metadata, identifier, load, require


def checklists(root):
    # Directory discovery enforces completeness; it never opts a missing ID in.
    apps = {path.name for path in (root / "apps").iterdir()
            if path.is_dir() and not path.name.startswith(".") and path.name != "menu"}
    for name in sorted(apps):
        identifier(name)
        folder = root / "apps" / name
        require(not folder.is_symlink() and (folder / "CMakeLists.txt").is_file()
                and (folder / "base/info.json").is_file(), f"{name}: invalid application directory")
    manifests = []
    for file in ("release.json", "preinstall.json"):
        require(not (root / file).is_symlink(), f"{file}: expected a regular file")
        try:
            entries = load(root / file)
        except (ValueError, OSError) as exc:
            raise ValueError(f"{file}: {exc}") from exc
        manifests.append(entries)
        require("menu" not in entries, f"{file}: menu is a fixed system component, not an application switch")
        require(not apps - entries.keys(), f"{file}: missing explicit entries: {sorted(apps - entries.keys())}")
        require(not entries.keys() - apps, f"{file}: unknown entries: {sorted(entries.keys() - apps)}")
        for name, enabled in entries.items():
            require(type(enabled) is bool, f"{file}: {name} must be true or false")
    release, preinstall = manifests
    for name, enabled in release.items():
        require(not enabled or name not in ("benchmark", "template"), f"release.json: {name} is development-only")
        require(not preinstall[name] or enabled, f"preinstall.json: {name} is disabled in release.json")
    return release, preinstall


def selection(root=ROOT, *, stable=True):
    raw, _ = checklists(root)
    selected = {}
    for name, enabled in raw.items():
        if not enabled:
            continue
        folder = root / "apps" / name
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
        parser.add_argument("--preinstall", action="store_true", help="print the firmware selection in the current checkout")
        parser.add_argument("--lint", action="store_true", help="structural checks for development CI")
    else:
        for option in ("--source", "--key", "--out", "--repo", "--tag", "--revision", "--previous", "--runtime-root"):
            parser.add_argument(option)
        parser.add_argument("--full", action="store_true")
        parser.add_argument("--dev-version", action="store_true")
    args = parser.parse_args()
    if getattr(args, "preinstall", False):
        _, preinstall = checklists(Path.cwd())
        print(";".join(name for name, enabled in preinstall.items() if enabled))
        return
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
