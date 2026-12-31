"""Signed, self-contained offline application packages. No network access."""
import hashlib
import json
import os
import stat
import struct
from pathlib import Path

from . import developer
from .sources import official, fingerprint, label
from .formats import (BLOCK, PACKAGE_LIMIT, TARGET, canonical, check_asset, check_index, check_manifest,
                      core_key, load, openssl, parse, require, sign, source_id, verify, version)

LOCAL = "pgs.offline.v1"
EOCD = b"PK\x05\x06"


def seal(path, info, source, library, unpacked, key):
    """Use the standard ZIP comment. Sign the byte-exact ZIP with an empty comment.
    The library is pinned by digest; no release URL or external index is needed.
    """
    with path.open("r+b") as fp:
        fp.seek(-22, os.SEEK_END)
        end = fp.read(22)
        require(end[:4] == EOCD and end[-2:] == b"\0\0", "expected a plain ZIP without a comment")
        fp.seek(0)
        digest = hashlib.sha256()
        for chunk in iter(lambda: fp.read(BLOCK), b""):
            digest.update(chunk)
        lib = {**library, "asset": {**library["asset"], "url": library["asset"]["file"]}}
        record = {"format": LOCAL, "target": TARGET, "source": source, "manifest": info,
                  "runtime": lib, "unpacked_bytes": unpacked, "zip_sha256": digest.hexdigest()}
        sign(record, key)
        comment = canonical(record)
        require(len(comment) <= 65535, "offline manifest too large")
        fp.seek(-2, os.SEEK_END)
        fp.write(struct.pack("<H", len(comment)) + comment)


def read_package(path):
    """Bound and authenticate the raw bytes before parsing any ZIP entries."""
    require(path.suffix == ".pgsapp", "select a .pgsapp file")
    with os.fdopen(os.open(path, os.O_RDONLY | os.O_NOFOLLOW | os.O_NONBLOCK), "rb") as fp:
        st = os.fstat(fp.fileno())
        require(stat.S_ISREG(st.st_mode) and 22 <= st.st_size <= PACKAGE_LIMIT, "invalid package file")
        fp.seek(max(0, st.st_size - 65557))
        tail = fp.read(65557)
        pos = tail.rfind(EOCD)
        require(pos >= 0 and len(tail) >= pos + 22, "invalid ZIP footer")
        length, = struct.unpack_from("<H", tail, pos + 20)
        require(len(tail) == pos + 22 + length, "invalid ZIP comment length")
        comment = tail[pos + 22:]
        fp.seek(0)
        remaining = st.st_size - length - 2
        digest = hashlib.sha256()
        while remaining:
            data = fp.read(min(remaining, BLOCK))
            require(data, "truncated package")
            digest.update(data)
            remaining -= len(data)
        full = digest.copy()
        full.update(tail[pos + 20:])
        digest.update(b"\0\0")
        record = parse(comment) if comment else None
        if record is not None:
            require(record["format"] == LOCAL and record["target"] == TARGET, "wrong offline package target")
            require(record["zip_sha256"] == digest.hexdigest(), "package contents changed")
        return record, full.hexdigest(), st.st_size


def trusted(client, name, explicit, verify_only):
    src = next((s for s in client.sources if s["id"] == name and s["enabled"]), None)
    if explicit:
        key = openssl("pkey", "-pubin", "-in", explicit, "-pubout").decode("ascii")
        if name == "official":
            require(fingerprint(key) == fingerprint(official()["public_key"]), "not signed by the official key")
        if developer.reserved(name):
            require(name == "dev-" + fingerprint(key)[:24], "development key fingerprint mismatch")
            # Host staging checks bytes only. On device --key cannot expand
            # an existing developer grant or re-enable a disabled identity.
            if not verify_only:
                require(src and src["public_key"] == key, "publisher not trusted or disabled")
                return src
        return {"id": name, "public_key": key}
    require(src, "publisher not trusted or disabled")
    return src


def inspect(client, path, key=None, *, embedded_only=False, verify_only=False, receipt=False):
    record, digest, size = read_package(path)
    require(not embedded_only or record is not None, "embedded signature required")
    if record is not None:
        name = source_id(record["source"])
        src = trusted(client, name, key, verify_only)
        verify(record, src["public_key"])
        info = record["manifest"]
        check_manifest(info)
        filename = info["id"] + ".pgsapp"
        asset = {"file": filename, "url": filename, "sha256": digest, "bytes": size,
                 "unpacked_bytes": record["unpacked_bytes"]}
        check_asset(asset, ".pgsapp")
        lib = record["runtime"]
        require(lib["id"] == "pgs_core" and core_key(lib) == core_key(info["dependencies"]["pgs_core"]),
                "mismatched runtime")
        check_asset(lib["asset"], ".pgslib")
        entry = {"manifest": info, "asset": asset}
    elif key or (path.parent / "index.json").exists():
        # Compatibility with v1 archives published before embedded signatures.
        index = load(path.parent / "index.json")
        name = source_id(index["source"])
        src = trusted(client, name, key, verify_only)
        verify(index, src["public_key"])
        apps, libs = check_index(index, name)
        entry = next((e for e in apps.values() if e["asset"]["sha256"] == digest), None)
        require(entry and entry["asset"]["bytes"] == size, "local package not covered by signed index")
        info = entry["manifest"]
        lib = libs[core_key(info["dependencies"]["pgs_core"])]
    else:
        # The file might have been copied out of the package cache. Match
        # exact bytes only, never a filename or an unauthenticated UI hint.
        found = next(((src, entry, lib) for src, entry, lib in client.choices()
                      if entry["asset"]["sha256"] == digest and entry["asset"]["bytes"] == size), None)
        require(found, "legacy archive needs a matching signed index.json")
        src, entry, lib = found
        name = src["id"]
        info = entry["manifest"]
    require(developer.permitted(src, client.packages, info["id"], lib), "application outside source scope")
    target = client.packages.install_target(info["id"], info["version"])
    summary = {"id": info["id"], "name": info["name"]["zh-cn"], "file": path.name, "source": name,
               "sha256": digest, "version": info["version"], "installed": target.active}
    summary.update(target.backup_fields())
    if receipt:
        # Preserve the exact verification key, including one-shot --key.
        # Looking up the source ID later may return a different key.
        summary["publisher"] = fingerprint(src["public_key"])
    runtime = None
    summary["older"] = bool(target.version and version(info["version"]) < version(target.version))
    if target.matches(info["version"], name, digest):
        summary["status"] = "not_newer"
    elif not client.packages.has_runtime(lib):
        asset = lib["asset"]
        runtime = path.parent / asset["file"]
        if not runtime.exists():
            runtime = client.objects / (asset["sha256"] + ".pgslib")
        if runtime.is_symlink() or not runtime.is_file() or runtime.stat().st_size != asset["bytes"]:
            summary["status"] = "missing_runtime"
    summary.setdefault("status", "ready")
    return summary, entry, lib, runtime


def run_local(client, args):
    from .client import write_json
    from .install import directory
    inbox = client.root / "userdata/pgs/inbox"
    if args.command == "scan-local":
        directory(inbox, 0o700)
        entries = []
        for path in sorted(inbox.glob("*.pgsapp")):
            if path.is_symlink() or not path.is_file() or not path.name.isprintable():
                continue
            try:
                item, _, _, _ = inspect(client, path)
            except (OSError, ValueError, TypeError, KeyError, AttributeError):
                item = {"file": path.name, "status": "invalid"}
            entries.append(item)
        write_json(client.cache / "local.json", {"packages": entries})
        print(json.dumps(entries, ensure_ascii=False, indent=2))
        return
    path = Path(args.id)
    if args.inbox:
        require(path.name == args.id and not inbox.is_symlink(), "invalid inbox path")
        path = inbox / path
    summary, entry, lib, runtime = inspect(client, path, args.key, receipt=True)
    require(not args.expect or summary["sha256"] == args.expect, "package changed after confirmation")
    require(summary["status"] == "ready", summary["status"])
    source = summary["source"]
    client.authorize(source, args, summary["older"])
    src = next((s for s in client.sources if s["id"] == source), {"id": source})
    origin = {"source": source, "label": label(src) if not args.key else source, "method": "offline",
              "publisher": summary["publisher"]}
    client.packages.install(entry, path, lib, runtime, origin)
    print("Saved release backup" if summary.get("backup_only") else "Installed", summary["id"], summary["version"])
    client.after_commit()
