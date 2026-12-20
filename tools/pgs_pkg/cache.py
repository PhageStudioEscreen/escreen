"""Classify only managed downloads. Never traverse application or inbox directories."""
import re
import zipfile

from .formats import PACKAGE_LIMIT, load, parse, require, sha256, version

CATEGORIES = ("installed", "pending", "old", "unused", "all")


def legacy(path):
    """Old downloads had no sidecar. Inspect metadata for accounting only."""
    require(path.stat().st_size <= PACKAGE_LIMIT and sha256(path) == path.stem, "bad legacy object")
    with zipfile.ZipFile(path) as archive:
        entry = archive.getinfo("info.json")
        require(entry.file_size <= 65536, "manifest too large")
        info = parse(archive.read(entry))
    return {"id": info["id"], "version": info["version"], "runtime": None}


def inventory(client):
    metadata = {}
    runtimes = {}
    latest = {}
    for src, entry, lib in client.choices():
        info = entry["manifest"]
        name = info["id"]
        latest[name] = max(latest.get(name, ()), version(info["version"]))
        metadata[entry["asset"]["sha256"]] = {"id": name, "version": info["version"],
                                                 "runtime": lib["asset"]["sha256"]}
        runtimes[lib["asset"]["sha256"]] = lib
    groups = {name: [] for name in CATEGORIES}
    deps = {}
    libraries = []
    for path in client.objects.iterdir():
        if path.is_symlink() or not path.is_file() or not (
                re.fullmatch(r"[a-f0-9]{64}\.pgs(app|lib)", path.name) or path.suffix == ".part"):
            continue
        groups["all"].append(path)
        if path.suffix == ".pgslib":
            libraries.append(path)
            continue
        category = "unused"
        if path.suffix == ".pgsapp":
            try:
                record = client.records / (path.stem + ".json")
                item = load(record, 4096) if record.exists() else metadata.get(path.stem)
                if not item:
                    item = legacy(path)
                name = item["id"]
                current = client.packages.installed(name)
                number = version(item["version"])
                deps[path] = item["runtime"]
                origin = client.packages.origin(name) if current else {}
                if current and number == version(current["version"]) and origin.get("sha256", path.stem) == path.stem:
                    category = "installed"
                elif number < max(latest.get(name, ()), version(current["version"]) if current else ()):
                    category = "old"
                else:
                    category = "pending"
            except (OSError, KeyError, TypeError, ValueError, RuntimeError, zipfile.BadZipFile):
                pass
        groups[category].append(path)
    # A runtime needed by another pending package is not reclaimed with
    # the first app. Unreferenced downloads can always be removed.
    for path in libraries:
        lib = runtimes.get(path.stem)
        if lib and client.packages.runtime(lib).is_file():
            groups["installed"].append(path)
            continue
        users = {kind for kind in ("installed", "pending", "old") for app in groups[kind]
                 if deps.get(app) == path.stem}
        if not users:
            groups["unused"].append(path)
        elif len(users) == 1:
            groups[users.pop()].append(path)
    return groups


def manage(client, args):
    from .client import write_json
    groups = inventory(client)
    if args.command == "clean":
        for path in groups[args.category]:
            path.unlink(missing_ok=True)
            if path.suffix == ".pgsapp":
                (client.records / (path.stem + ".json")).unlink(missing_ok=True)
        client.after_commit()
        groups = inventory(client)
    summary = {name: {"count": len(paths), "bytes": sum(p.stat().st_size for p in paths)}
               for name, paths in groups.items()}
    write_json(client.cache / "usage.json", summary)
    return summary
