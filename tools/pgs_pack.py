#!/usr/bin/env python3
"""Build deterministic PGS packages and a signed release index from an installed ARM tree."""
import argparse
import json
import os
import re
import shutil
import stat
import struct
import subprocess
import sys
import tempfile
import time
import zipfile
from pathlib import Path

from pgs_pkg.formats import (BLOCK, FILE_LIMIT, FORMAT, INDEX_LIMIT, TARGET, check_bundle, development_version,
                             check_index, check_library, core_key, identifier, load, openssl,
                             relative, require, sha256, sign, source_id, verify, version)
from pgs_pkg.local import seal
from pgs_pkg.sources import OFFICIAL_REPO, github_assets, github_project, official


def archive(path, files, base_url, *, offline=None):
    """Use normalized names, timestamps and attributes, never host owners or mtimes."""
    require(0 < len(files) <= FILE_LIMIT, "unexpected file count")
    size = 0
    with zipfile.ZipFile(path, "x", compression=zipfile.ZIP_DEFLATED) as output:
        for name, src in sorted(files.items()):
            require(src.is_file() and not src.is_symlink(), f"not a regular file: {src}")
            size += src.stat().st_size
            entry = zipfile.ZipInfo(relative(name))
            entry.create_system = 3
            entry.external_attr = (stat.S_IFREG | 0o644) << 16
            entry.compress_type = zipfile.ZIP_DEFLATED
            with src.open("rb") as fp, output.open(entry, "w") as dest:
                shutil.copyfileobj(fp, dest, BLOCK)
    if offline:
        seal(path, unpacked=size, **offline)
    return {"file": path.name, "url": base_url + path.name, "bytes": path.stat().st_size,
            "unpacked_bytes": size, "sha256": sha256(path)}


def members(bundle, info):
    files = {}
    allowed = {"info.json", "icon.png", info["paths"]["executable"], info["package"]}
    for path in bundle.rglob("*"):
        name = path.relative_to(bundle).as_posix()
        require(not path.is_symlink(), f"link inside package: {path}")
        if path.is_dir():
            continue
        if name == ".pgs-origin.json":
            continue  # device-owned provenance is not part of a release
        require(name in allowed or name.startswith("resources/"), f"unexpected private file: {path}")
        files[name] = path
    return files


def build(args, out):
    share = args.root / "usr/lib/pgs"
    runtime = (args.runtime_root or args.root) / "usr/lib/pgs/libs/pgs_core"
    source = source_id(args.source)
    base_url = ""
    if args.repo or args.tag:
        require(args.repo and re.fullmatch(r"[A-Za-z0-9][A-Za-z0-9._-]*", args.tag or ""),
                "use --repo OWNER/REPO and --tag TAG")
        base_url = github_assets(args.repo, args.tag)
    pub = openssl("pkey", "-in", args.key, "-pubout").decode()
    if source == "official":
        require(not args.repo or github_project(args.repo).lower() == github_project(OFFICIAL_REPO).lower(),
                "the official source is reserved for the built-in repository")
        require(pub == official()["public_key"], "signing key differs from the firmware's official key")
    apps, libs = {}, {}
    checked = set()
    if args.previous:
        previous = load(args.previous)
        verify(previous, pub)
        apps, libs = check_index(previous, source)
        require(args.revision > previous["revision"], "revision must increase")
        require(base_url and all(x["asset"]["url"].startswith("https://") for x in [*apps.values(), *libs.values()]),
                "incremental catalogs need immutable HTTPS release URLs")

    names = args.app or [p.name for p in (share / "apps").iterdir() if p.is_dir() and not p.name.startswith(".")]
    require(names, "no applications selected")
    if args.full:
        # Only the current build determines which apps are offered. Keep the
        # signed version history of those apps, not previously removed apps.
        apps = {k: v for k, v in apps.items() if k[0] in names}
    for app in sorted(set(names)):
        bundle = share / "apps" / identifier(app)
        require(bundle.is_dir() and not bundle.is_symlink(), f"missing bundle {app}")
        info = load(bundle / "info.json", 65536)
        require(info.get("id") == app, f"{app}: rebuild installed manifest before packaging")
        files = members(bundle, info)
        require(not any(path.samefile(args.key) for path in files.values()), "signing key inside app payload")
        check_bundle(bundle, info)
        core = info["dependencies"]["pgs_core"]
        if source == "official":
            require(not info["version"].endswith("-dev") and not core["version"].endswith("-dev"),
                    "development builds cannot be published as official releases")
        soname = core_key(core)
        library = runtime / core["version"] / soname
        if soname not in checked and (args.full or soname not in libs or library.exists()):
            check_library(library, core)
            candidate = out / f"{soname}-{TARGET}.pgslib"
            asset = archive(candidate, {soname: library}, base_url)
            if soname in libs:
                # A published SONAME is immutable, even when re-uploaded.
                require(asset["sha256"] == libs[soname]["asset"]["sha256"], f"{soname} changed: bump core version")
            if soname in libs and not args.full:
                candidate.unlink()
            else:
                libs[soname] = {"id": "pgs_core", **core, "asset": asset}
        checked.add(soname)
        # Mark the signed payload, never edit the checkout or input staging tree.
        with tempfile.TemporaryDirectory(dir=out) as tmp:
            if getattr(args, "dev_version", False):
                require(re.fullmatch("dev-[0-9a-f]{24}", source), "expected a development publisher")
                info["version"] = development_version(info["version"])
                files["info.json"] = Path(tmp)/"info.json"
                files["info.json"].write_text(json.dumps(info, ensure_ascii=False, indent=2)+"\n", encoding="utf8")
            file = out / f"{app}-{info['version']}-{TARGET}.pgsapp"
            asset = archive(file, files, base_url, offline=dict(info=info, source=source,
                                                                library=libs[soname], key=args.key))
        prior = [v for name, v in apps if name == app]
        if prior:
            old = apps[app, max(prior, key=version)]
            require(version(info["version"]) >= version(old["manifest"]["version"]), f"{app}: version regression")
            if info["version"] == old["manifest"]["version"]:
                require(asset["sha256"] == old["asset"]["sha256"], f"{app} changed: bump app version")
                if not args.full:
                    file.unlink()
                    continue
        apps[app, info["version"]] = {"manifest": info, "asset": asset}

    needed = {core_key(a["manifest"]["dependencies"]["pgs_core"]) for a in apps.values()}
    # Keep the latest entry in apps for v1 readers. Earlier immutable URLs
    # and all their exact runtime slots stay covered by the same signature.
    latest, history = {}, []
    for name, number in sorted(apps, key=lambda k: version(k[1]), reverse=True):
        if name in latest:
            history.append(apps[name, number])
        else:
            latest[name] = apps[name, number]
    index = {"format": FORMAT, "source": source, "revision": args.revision, "target": TARGET,
             "apps": [latest[k] for k in sorted(latest)], "history": history,
             "libraries": [libs[k] for k in sorted(needed)]}
    check_index(index, source)
    sign(index, args.key)
    verify(index, pub)
    (out / "index.json").write_text(json.dumps(index, ensure_ascii=False, indent=2) + "\n", encoding="utf-8")
    require((out / "index.json").stat().st_size <= INDEX_LIMIT, "index too large")
    (out / f"{source}.pub").write_text(pub)
    return index


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--root", type=Path, required=True, help="installed rootfs or staged DESTDIR")
    parser.add_argument("--runtime-root", type=Path, help="separate shared-library DESTDIR")
    parser.add_argument("--app", action="append", help="application ID; repeatable, default: all")
    parser.add_argument("--dev-version", action="store_true", help="label the signed application as a development build")
    parser.add_argument("--source", required=True, help="stable source ID")
    parser.add_argument("--key", type=Path, required=True, help="private Ed25519 key, outside the project")
    parser.add_argument("--out", type=Path, required=True, help="new or empty release directory")
    parser.add_argument("--revision", type=int, default=int(os.environ.get("SOURCE_DATE_EPOCH", time.time())))
    parser.add_argument("--repo", help="GitHub OWNER/REPO or project URL")
    parser.add_argument("--tag", help="immutable release tag")
    parser.add_argument("--previous", type=Path, help="previous signed release index to extend")
    parser.add_argument("--full", action="store_true",
                        help="publish all selected apps and runtimes again, retaining their signed history")
    args = parser.parse_args()
    out = args.out.absolute()
    require(not out.exists() or (out.is_dir() and not any(out.iterdir())), "use a new/empty --out directory")
    out.parent.mkdir(parents=True, exist_ok=True)
    with tempfile.TemporaryDirectory(dir=out.parent) as tmp:
        release = Path(tmp) / "release"
        release.mkdir()
        index = build(args, release)
        os.replace(release, out)
    print(f"{out}/index.json: {len(index['apps'])} apps, {len(index['libraries'])} runtimes, revision {index['revision']}")


if __name__ == "__main__":
    try:
        main()
    except (ValueError, OSError, KeyError, TypeError, struct.error, subprocess.SubprocessError, zipfile.LargeZipFile) as exc:
        sys.exit(f"pgs-pack: {exc}")
