"""Compare a disposable release against the signed official catalog, without its private key."""
from pathlib import Path
import sys

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
from pgs_pkg.formats import check_index, load, require, verify, version
from pgs_pkg.local import read_package
from pgs_pkg.sources import official


def payload(folder, entry, source, public):
    asset = entry["asset"]
    record, digest, size = read_package(folder / asset["file"])
    require(record and digest == asset["sha256"] and size == asset["bytes"],
            f"Package does not match signed index: {asset['file']}")
    verify(record, public)
    require(record["source"] == source and record["manifest"] == entry["manifest"],
            "Package identity differs from signed index")
    # The offline ZIP digest covers all files including the ELF. Only the
    # rehearsal identity and signature are expected to differ in its comment.
    return {k: v for k, v in record.items() if k not in ("source", "signature")}


def compare(previous, preview, preview_key):
    old_key = official()["public_key"]
    old = load(previous / "index.json")
    verify(old, old_key)
    apps, libs = check_index(old, "official")
    new = load(preview / "index.json")
    verify(new, preview_key)
    current, runtimes = check_index(new, "preview")
    require(new["revision"] > old["revision"], "Catalog revision must increase")
    for name, lib in runtimes.items():
        if name in libs:
            require(lib["asset"]["sha256"] == libs[name]["asset"]["sha256"],
                    f"{name} changed: bump core version")
    changes = []
    for (app, label), entry in current.items():
        last = max((v for name, v in apps if name == app), default=None, key=version)
        if last is not None:
            require(version(label) >= version(last), f"{app}: version regression")
        if label == last:
            before = payload(previous, apps[app, last], "official", old_key)
            after = payload(preview, entry, "preview", preview_key)
            require(before == after, f"{app} {label} changed: check build reproducibility or bump app version")
        else:
            changes.append(f"{app}: {last or 'new'} -> {label}")
    return changes
