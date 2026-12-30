#!/usr/bin/env python3
"""Prepare one independent signed app feed or an offline bundle. No GitHub writes."""
import argparse
import hashlib
import json
import os
from pathlib import Path
import subprocess
import sys
import tempfile
import time
from types import SimpleNamespace

TOOLS = Path(__file__).resolve().parent
sys.path.insert(0, str(TOOLS))
from pgs_pack import build
from pgs_pkg import formats as fmt
from pgs_pkg.local import read_package
from pgs_pkg.sources import OFFICIAL_REPO, fingerprint, github_assets, github_project, official


def stable(info, app):
    fmt.require(info["id"] == fmt.identifier(app) and app != "menu", "BAD_APP")
    core = info["dependencies"]["pgs_core"]["version"]
    for value in (info["version"], core):
        fmt.version(value)
        fmt.require(not value.endswith("-dev"), "DEV_VERSION")
    return info["version"]


def prepare(root, app, key, out, repo=None, previous=None, expected_version=None):
    """Sign only the selected installed application, never an arbitrary directory tree."""
    fmt.identifier(app)
    root = root.resolve(strict=True)
    out = out.absolute()
    fmt.require(not out.is_symlink() and not out.exists(), "OUTPUT_EXISTS")
    fmt.require(key.is_file() and not key.is_symlink() and not key.stat().st_mode & 0o077
                and not key.resolve().is_relative_to(root) and
                not key.resolve().is_relative_to(TOOLS.parent), "UNSAFE_KEY")
    public = fmt.openssl("pkey", "-in", key, "-pubout").decode("ascii")
    digest = fingerprint(public)
    fmt.require(digest != fingerprint(official()["public_key"]), "OFFICIAL_KEY")
    # One persistent feed ID per (publisher, application), distinct from device grants.
    source = "app-" + hashlib.sha256(f"{digest}:{app}".encode()).hexdigest()[:24]
    version = stable(fmt.load(root/"usr/lib/pgs/apps"/app/"info.json", 65536), app)
    fmt.require(not expected_version or expected_version == version, "VERSION_CHANGED")
    tag = "v" + version if repo else None
    revision = int(time.time())
    if repo:
        repo = github_project(repo).removeprefix("https://github.com/")
        fmt.require(repo.lower() != OFFICIAL_REPO.lower(), "OFFICIAL_REPO")
    if previous:
        fmt.require(repo, "PREVIOUS_REQUIRES_REPO")
        old = fmt.load(previous)
        fmt.verify(old, public)
        entries, libraries = fmt.check_index(old, source)
        fmt.require(entries and all(name == app for name, _ in entries), "WRONG_FEED")
        for entry in [*entries.values(), *libraries.values()]:
            asset = entry["asset"]
            fmt.require(asset["url"].startswith(github_project(repo)+"/releases/download/"), "WRONG_FEED")
        fmt.require(all(fmt.version(version) > fmt.version(v) for _, v in entries), "VERSION_EXISTS")
        revision = max(revision, old["revision"] + 1)
    args = SimpleNamespace(root=root, runtime_root=None, app=[app], key=key, source=source,
                           repo=repo, tag=tag, previous=previous, revision=revision, full=True)
    out.parent.mkdir(mode=0o700, parents=True, exist_ok=True)
    with tempfile.TemporaryDirectory(dir=out.parent) as tmp:
        stage = Path(tmp)/"release"
        stage.mkdir()
        index = build(args, stage)
        fmt.verify(index, public)
        fmt.check_index(index, source)
        entry, = index["apps"]
        soname = fmt.core_key(entry["manifest"]["dependencies"]["pgs_core"])
        lib, = [v for v in index["libraries"] if v["soname"] == soname]
        for item in (entry, lib):
            asset = item["asset"]
            path = stage/asset["file"]
            expected = (github_assets(repo, tag) if repo else "") + path.name
            fmt.require(asset["url"] == expected and path.stat().st_size == asset["bytes"]
                        and fmt.sha256(path) == asset["sha256"], "BAD_OUTPUT")
        record, _, _ = read_package(stage/entry["asset"]["file"])
        fmt.verify(record, public)
        fmt.require(record["source"] == source and record["manifest"] == entry["manifest"]
                    and record["runtime"]["asset"]["sha256"] == lib["asset"]["sha256"], "BAD_OUTPUT")
        files = {p.name: fmt.sha256(p) for p in sorted(stage.iterdir())}
        (stage/"SHA256SUMS").write_text("".join(f"{sha}  {name}\n" for name, sha in files.items()))
        files["SHA256SUMS"] = fmt.sha256(stage/"SHA256SUMS")
        fmt.require(not os.path.lexists(out), "OUTPUT_EXISTS")
        stage.rename(out)
    return dict(app=app, version=version, source=source, fingerprint=digest, revision=revision,
                tag=tag, repo=repo, files=files)


def main():
    parser = argparse.ArgumentParser(description=__doc__, allow_abbrev=False)
    parser.add_argument("--app", required=True)
    parser.add_argument("--root", type=Path, help="existing ARM stage; otherwise build in a temporary directory")
    parser.add_argument("--out", type=Path, required=True)
    parser.add_argument("--key", type=Path, help="existing personal key; default: this user's EScreen identity")
    parser.add_argument("--repo", help="dedicated public GitHub OWNER/REPO; omit for offline export")
    parser.add_argument("--previous", type=Path, help="previous signed index of this app and publisher")
    parser.add_argument("--expect-version")
    args = parser.parse_args()
    fmt.identifier(args.app)
    if not args.key:
        from escreen_cli.development import identity
        from escreen_cli import CommandError
        try:
            args.key, _ = identity(create=False)
        except CommandError as exc:
            raise ValueError("KEY_MISSING") from exc
    with tempfile.TemporaryDirectory(prefix="pgs-personal-") as tmp:
        if not args.root:
            source = TOOLS.parent/"apps"/args.app
            version = stable(fmt.load(source/"base/info.json"), args.app)
            fmt.require(not args.expect_version or args.expect_version == version, "VERSION_CHANGED")
            args.root = Path(tmp)/"stage"
            subprocess.run(["bash","-ec",'source ./env.sh >/dev/null; pgs install/strip DESTDIR="$1"',
                            "build",str(args.root)], cwd=TOOLS.parent, stdin=subprocess.DEVNULL,
                           env=dict(PATH=os.defpath, HOME=tmp, LC_ALL="C.UTF-8", PGS_APPS=args.app,
                                    BUILD_DIR=tmp+"/build", PGS_BUILD_SETTINGSD="OFF", PGS_PREINSTALL="OFF",
                                    CFLAGS="-ffile-prefix-map="+str(TOOLS.parent)+"=."),
                           stdout=sys.stderr, check=True, timeout=1800)
        print(json.dumps(prepare(args.root, args.app, args.key, args.out, args.repo, args.previous, args.expect_version)))


if __name__ == "__main__":
    try:
        main()
    except (ValueError, OSError, KeyError, TypeError, subprocess.SubprocessError) as exc:
        sys.exit(f"pgs-publish: {exc}")
