"""Pinned software sources, verified local snapshots and content-addressed package cache."""
import contextlib
import errno
import fcntl
import http.client
import json
import os
import re
import shutil
import socket
import ssl
import subprocess
import sys
import tempfile
import time
import urllib.error
import urllib.parse
import urllib.request
from pathlib import Path

from . import developer
from .formats import (BLOCK, INDEX_LIMIT, check_index, core_key, identifier, load,
                      openssl, parse, require, sha256, signing_bytes, source_id, verify, version)
from .install import Packages, directory, sync_dir
from .sources import custom_label, fingerprint, github_assets, github_project, label, official


def write_json(path, obj):
    directory(path.parent, 0o700)
    with tempfile.NamedTemporaryFile(dir=path.parent, delete=False) as f:
        tmp = Path(f.name)
        try:
            f.write((json.dumps(obj, ensure_ascii=False, indent=2) + "\n").encode())
            f.flush()
            os.fsync(f.fileno())
            os.replace(tmp, path)
            sync_dir(path.parent)
        finally:
            tmp.unlink(missing_ok=True)


def https(url):
    u = urllib.parse.urlsplit(url)
    require(u.scheme == "https" and u.hostname and not u.username and not u.fragment, "HTTPS required")
    return url


class SecureRedirect(urllib.request.HTTPRedirectHandler):
    def redirect_request(self, req, fp, code, msg, headers, newurl):
        return super().redirect_request(req, fp, code, msg, headers, https(newurl))


@contextlib.contextmanager
def reader(location, asset=None, *, offset=0, etag="", timeout=15):
    # Only a locally configured directory may supply local paths. The signed
    # catalog cannot request arbitrary files from a device.
    if location.startswith("/"):
        if not asset or asset["url"] == asset["file"]:
            path = Path(location)
            if asset:
                path = path.parent / asset["file"]
            require(path.is_file() and not path.is_symlink(), "missing local release file")
            with path.open("rb") as f:
                yield f
            return
    url = urllib.parse.urljoin(location, asset["url"]) if asset else location
    headers = {"User-Agent": "EScreen-PGS/1", "Accept-Encoding": "identity"}
    if offset:
        headers.update({"Range": f"bytes={offset}-", "If-Range": etag})
    request = urllib.request.Request(https(url), headers=headers)
    opener = urllib.request.build_opener(SecureRedirect(), urllib.request.HTTPSHandler(context=ssl.create_default_context()))
    with opener.open(request, timeout=timeout) as response:
        require(response.headers.get("Content-Encoding", "identity") == "identity", "unexpected encoding")
        if offset and response.status == 206:
            total = asset["bytes"]
            require(response.headers.get("ETag") == etag
                    and response.headers.get("Content-Range") == f"bytes {offset}-{total - 1}/{total}"
                    and response.headers.get("Content-Length") == str(total - offset),
                    "mismatched download range")
        else:
            require(response.status == 200 and "Content-Range" not in response.headers,
                    "unexpected HTTP response")
        yield response


def transient(exc):
    if isinstance(exc, urllib.error.HTTPError):
        return False
    if isinstance(exc, urllib.error.URLError):
        exc = exc.reason
    return (isinstance(exc, (TimeoutError, ConnectionError, socket.gaierror, http.client.IncompleteRead))
            or getattr(exc, "errno", None) in (errno.ENETDOWN, errno.ENETUNREACH, errno.EHOSTUNREACH))


def fetch_asset(location, asset, output):
    # Only retry the GET into this request's private .part file. The caller
    # still verifies the signed digest before publishing anything to cache.
    limit = asset["bytes"]
    deadline = time.monotonic() + 180
    waits = iter((2, 5, 10, 20, 30))
    etag = ""
    while True:
        offset = output.tell() if etag else 0
        remaining = deadline - time.monotonic()
        require(remaining > 0, "download timeout")
        try:
            with reader(location, asset, offset=offset, etag=etag, timeout=min(15, remaining)) as fp:
                if fp.status == 200:
                    output.seek(0)
                    output.truncate()
                    tag = fp.headers.get("ETag", "")
                    etag = tag if re.fullmatch(r'"[!#-~]{1,160}"', tag) else ""
                while True:
                    data = fp.read(BLOCK)
                    require(time.monotonic() <= deadline, "download timeout")
                    if not data:
                        if output.tell() == limit:
                            return
                        raise http.client.IncompleteRead(b"", limit - output.tell())
                    require(output.tell() + len(data) <= limit, "response larger than expected")
                    output.write(data)
        except (OSError, http.client.IncompleteRead) as exc:
            delay = next(waits, None)
            if not transient(exc) or not delay or time.monotonic() + delay >= deadline:
                raise
            if output.tell() == limit:
                etag = ""
            time.sleep(delay)


def fetch(location, asset=None, output=None):
    if asset and output and not (location.startswith("/") and asset["url"] == asset["file"]):
        fetch_asset(location, asset, output)
        return bytearray()
    limit = asset["bytes"] if asset else INDEX_LIMIT
    total = 0
    body = bytearray()
    deadline = time.monotonic() + (180 if asset else 30)
    with reader(location, asset) as fp:
        while True:
            block = fp.read(BLOCK)
            if not block:
                break
            total += len(block)
            require(total <= limit, "response larger than expected")
            require(time.monotonic() <= deadline, "download timeout")
            if output:
                output.write(block)
            else:
                body.extend(block)
    if asset:
        require(total == limit, "incomplete download")
    return body


class Client:
    def __init__(self, root, *, read_only=False):
        self.root = root.resolve()
        if self.root == Path("/"):
            require(os.path.ismount("/userdata") and (self.root / "usr/lib/pgs/apps").is_dir(),
                    "expected an EScreen device with mounted userdata; for testing use --root")
        self.packages = Packages(self.root)
        self.config = self.root / "etc/pgs/sources.json"
        self.read_only = read_only
        self.cache = self.root / "userdata/pgs/cache"
        self.indexes = self.cache / "indexes"
        self.objects = self.cache / "packages"
        self.records = self.cache / "records"
        for path in (self.cache, self.indexes, self.objects, self.records):
            if not read_only or path.exists():
                directory(path, 0o700)
        self.sources = [official()]
        self.catalogs = {}

    @contextlib.contextmanager
    def locked(self):
        path = self.cache / ".lock"
        # A first, read-only preview must not create a cache or a lock. Apply
        # always takes the normal exclusive lock and recomputes the plan.
        with contextlib.ExitStack() as stack:
            if not self.read_only or path.exists():
                lock = stack.enter_context(path.open("rb" if self.read_only else "a"))
                fcntl.flock(lock.fileno(), (fcntl.LOCK_SH if self.read_only else fcntl.LOCK_EX) | fcntl.LOCK_NB)
            if self.config.exists():
                cfg = load(self.config)
                entries = cfg["sources"]
                require(isinstance(entries, list) and len(entries) <= 16, "invalid source count")
                enabled = cfg.get("official_enabled", True)
                require(type(enabled) is bool, "invalid official switch")
                self.sources[0]["enabled"] = enabled
                ids = set()
                for src in entries:
                    name = source_id(src["id"])
                    require(name not in ids and type(src["priority"]) is int and type(src["enabled"]) is bool,
                            "invalid or duplicate source")
                    ids.add(name)
                    if name == "official":
                        # Migrate only the switch, never the old URL or a different signing key.
                        self.sources[0]["enabled"] = src["enabled"]
                        continue
                    if src["url"] == "":
                        require(developer.reserved(name) and "developer" in src, "missing catalog address")
                    elif not src["url"].startswith("/"):
                        https(src["url"])
                    developer.validate(src)
                    self.sources.append(src)
            yield

    def github(self, args):
        project = github_project(args.project)
        base = github_assets(project)
        url = base + "index.json"
        index = parse(fetch(url))
        name = source_id(index["source"])
        old = next((s for s in self.sources if s["id"] == args.replace), None)
        require(not args.replace or (old and old["id"] != "official"), "cannot edit this source")
        require(not developer.reserved(name) and not (old and developer.reserved(old["id"])),
                "development identities require source trust-dev")
        require(not any(s is not old and (s["id"] == name or s["url"].lower() == url.lower())
                        for s in self.sources), "reserved or duplicate source")
        if getattr(args, "key", None):
            key = openssl("pkey", "-pubin", "-in", args.key, "-pubout").decode("ascii")
        else:
            raw = fetch(base + name + ".pub")
            require(len(raw) < 1024 and raw.startswith(b"-----BEGIN PUBLIC KEY-----"), "invalid publisher key")
            key = raw.decode("ascii")
        digest = fingerprint(key)
        verify(index, key)
        apps, _ = check_index(index, name)
        if args.action == "inspect-github":
            # A valid self-signature is not trust. Only display identity until confirmed.
            view = {"id": name, "project": project, "fingerprint": digest, "count": len(apps)}
            if args.ui:
                write_json(self.cache / "github.json", view)
            print(json.dumps(view))
            return
        require(old or len(self.sources) < 16, "too many sources")
        require(args.key or args.fingerprint == digest, "publisher key changed or not verified")
        require(not args.id or name == args.id, "source ID changed, verify again")
        src = dict(old or {"enabled": True, "priority": 100, "apps": []})
        src.update(id=name, url=url, public_key=key)
        if args.priority is not None:
            src["priority"] = args.priority
        if args.app:
            src["apps"] = [identifier(a) for a in args.app]
        if args.name:
            src["label"] = custom_label(args.name)
        dest = self.indexes / (name + ".json")
        if old:
            if old["id"] == name and dest.exists() and old["public_key"] == key:
                previous = load(dest)
                verify(previous, key)
                require(index["revision"] > previous["revision"] or signing_bytes(index) == signing_bytes(previous),
                        "catalog replay or reused revision")
            self.sources[self.sources.index(old)] = src
        else:
            self.sources.append(src)
        self.save_sources()
        write_json(dest, index)
        if old and old["id"] != name:
            (self.indexes / (old["id"] + ".json")).unlink(missing_ok=True)
        self.snapshot()

    def save_sources(self):
        write_json(self.config, {"official_enabled": self.sources[0]["enabled"], "sources": self.sources[1:]})

    def source(self, args):
        if args.action == "trust-dev":
            return developer.approve(self, args)
        if args.action in ("inspect-github", "add-github"):
            return self.github(args)
        if args.action == "list":
            for src in self.sources:
                description = src.get("label", "")
                if developer.reserved(src["id"]):
                    policy = src.get("developer", {})
                    description += " apps=" + ",".join(src["apps"])
                    if policy.get("allow_new"):
                        description += " allow-new"
                    if policy.get("system_apps"):
                        description += " system=" + ",".join(policy["system_apps"])
                print(src["id"], "enabled" if src["enabled"] else "disabled", src["priority"], src["url"], description)
            return
        name = source_id(args.id)
        old = next((s for s in self.sources if s["id"] == name), None)
        if args.action == "add":
            require(not developer.reserved(name), "development identities require source trust-dev")
            require(not old and len(self.sources) < 16, "duplicate source or too many sources")
            if args.github:
                url = github_assets(args.url) + "index.json"
            else:
                url = https(args.url) if "://" in args.url else str(Path(args.url).resolve(strict=True))
            key = openssl("pkey", "-pubin", "-in", args.key, "-pubout").decode("ascii")
            self.sources.append({"id": name, "url": url, "public_key": key, "priority": args.priority,
                                 "enabled": True, "apps": [identifier(app) for app in args.app or []]})
        else:
            require(old, "no such source")
            if args.action in ("remove", "rename", "priority"):
                require(name != "official", "the official source can only be enabled or disabled")
                if args.action == "remove":
                    self.sources.remove(old)
                elif args.action == "rename":
                    old["label"] = custom_label(args.name)
                else:
                    old["priority"] = args.value
            else:
                old["enabled"] = args.action == "enable"
        self.save_sources()
        if args.action == "remove":
            (self.indexes / (name + ".json")).unlink(missing_ok=True)
        self.snapshot()

    def catalog(self, src, refresh=False):
        name = src["id"]
        if not refresh and name in self.catalogs:
            return self.catalogs[name]
        dest = self.indexes / (name + ".json")
        old = None
        if dest.exists():
            try:
                old = load(dest)
                verify(old, src["public_key"])
            except (ValueError, OSError, TypeError, KeyError):
                if not refresh:
                    raise
                old = None  # Allow a fresh, signed copy to repair a corrupt local cache.
        if refresh:
            index = parse(fetch(src["url"]))
            verify(index, src["public_key"])
            entries = check_index(index, name)
            if old:
                require(index["revision"] > old["revision"] or signing_bytes(index) == signing_bytes(old),
                        "catalog replay or reused revision")
            write_json(dest, index)
        else:
            require(old is not None, "refresh this source first")
            entries = check_index(old, name)
        self.catalogs[name] = entries
        return entries

    def refresh(self):
        successes = failed = 0
        for src in self.sources:
            if not src["enabled"] or not src["url"]:
                continue
            try:
                apps, _ = self.catalog(src, refresh=True)
                successes += 1
                print(f"{src['id']}: {len(apps)} apps", flush=True)
            except (OSError, ValueError, KeyError, TypeError, subprocess.SubprocessError, http.client.HTTPException) as exc:
                failed += 1
                print(f"{src['id']}: {exc}; keeping previous verified catalog", file=sys.stderr)
        self.snapshot(failed)
        require(successes, "no enabled source refreshed")

    def choices(self, only=None, number=None):
        # Keep each signed (app, version, publisher) combination. Priority
        # orders suggestions, never removes choices from the picker.
        choices = []
        for src in self.sources:
            if not src["enabled"] or not src["url"] or (only and src["id"] != only):
                continue
            if not (self.indexes / (src["id"] + ".json")).is_file():
                continue
            try:
                apps, libs = self.catalog(src)
            except (OSError, ValueError, KeyError, TypeError, subprocess.SubprocessError) as exc:
                print(f"{src['id']}: cached index rejected: {exc}", file=sys.stderr)
                continue
            for (name, release), entry in apps.items():
                if number and release != number:
                    continue
                lib = libs[core_key(entry["manifest"]["dependencies"]["pgs_core"])]
                if not developer.permitted(src, self.packages, name, lib):
                    continue
                choices.append((src, entry, lib))
        return sorted(choices, key=lambda c: (c[0]["priority"], version(c[1]["manifest"]["version"])), reverse=True)

    def candidates(self, only=None, number=None):
        chosen = {}
        for item in self.choices(only, number):
            chosen.setdefault(item[1]["manifest"]["id"], item)
        return chosen

    def snapshot(self, failed=0):
        # Display hints only. Both worker commands revalidate source, version
        # and digest against signed catalogs, including on offline installs.
        result = {"sources": [{"id": s["id"], "name": label(s), "enabled": s["enabled"]} for s in self.sources],
                  "failed_sources": failed, "offers": []}
        for src, entry, lib in self.choices():
            info = entry["manifest"]
            name = info["id"]
            try:
                target = self.packages.install_target(name, info["version"])
            except (ValueError, KeyError, OSError, TypeError) as exc:
                print(f"{name}: unreadable installation: {exc}", file=sys.stderr)
                continue
            asset = entry["asset"]
            total = asset["bytes"]
            cached = self.present(asset)
            if not self.packages.runtime(lib).is_file():
                total += lib["asset"]["bytes"]
                cached = cached and self.present(lib["asset"])
            current = target.version
            result["offers"].append({
                "id": name, "name": info["name"]["zh-cn"], "version": info["version"], "source": src["id"],
                "sha256": asset["sha256"], "installed": target.active, "cached": cached,
                **target.backup_fields(),
                "current": target.matches(info["version"], src["id"], asset["sha256"]),
                "update": bool(current and version(info["version"]) > version(current)),
                "older": bool(current and version(info["version"]) < version(current)),
                "size": asset["unpacked_bytes"], "bytes": total,
            })
        write_json(self.cache / "updates.json", result)

    def present(self, asset):
        path = self.objects / (asset["sha256"] + Path(asset["file"]).suffix)
        return path.is_file() and not path.is_symlink() and path.stat().st_size == asset["bytes"]

    def authorize(self, source, args, downgrade=False):
        if source != "official":
            print(f"Warning: non-official publisher {source}; this application can run native code.", file=sys.stderr)
            require(args.allow_unofficial, "confirm with --allow-unofficial")
        if downgrade:
            require(args.allow_downgrade, "older version; confirm with --allow-downgrade")

    def cached(self, src, asset, offline, *, quiet=False):
        dest = self.objects / (asset["sha256"] + Path(asset["file"]).suffix)
        if dest.is_file() and not dest.is_symlink() and dest.stat().st_size == asset["bytes"] and sha256(dest) == asset["sha256"]:
            return dest
        require(not offline, f"{asset['file']}: missing or corrupt cached file")
        require(shutil.disk_usage(self.objects).free > asset["bytes"] + (1 << 20), "insufficient cache space")
        if not quiet:
            print("Downloading", asset["file"], flush=True)
        with tempfile.NamedTemporaryFile(dir=self.objects, suffix=".part", delete=False) as fp:
            tmp = Path(fp.name)
            try:
                fetch(src["url"], asset, fp)
                fp.flush()
                os.fsync(fp.fileno())
                require(sha256(tmp) == asset["sha256"], f"{asset['file']}: SHA-256 mismatch")
                os.replace(tmp, dest)
                sync_dir(self.objects)
            finally:
                tmp.unlink(missing_ok=True)
        return dest

    def run(self, args):
        if args.command in ("install-local", "scan-local"):
            from .local import run_local
            return run_local(self, args)
        if args.command == "source":
            return self.source(args)
        if args.command == "refresh":
            return self.refresh()
        if args.command in ("cache", "clean"):
            from .cache import manage
            print(json.dumps(manage(self, args)))
            return
        if args.command == "rollback":
            restored = self.packages.rollback(args.id, expected=os.getenv("PGS_ROLLBACK_EXPECT"))
            print("Restored", args.id, restored)
            return self.after_commit()
        if args.version is not None:
            version(args.version)
        chosen = self.candidates(args.source, args.version)
        if args.command == "list":
            records = []
            entries = self.choices(args.source, args.version) if args.all_versions else chosen.values()
            for src, entry, _ in entries:
                name = entry["manifest"]["id"]
                info = entry["manifest"]
                target = self.packages.install_target(name, info["version"])
                current = target.version
                update = bool(current and version(info["version"]) > version(current))
                if args.updates and not update:
                    continue
                records.append({"id": name, "name": info["name"], "source": src["id"], "installed": target.active,
                                **target.backup_fields(),
                                "source_name": label(src), "installed_source": self.packages.origin(name).get("source"),
                                "available": info["version"], "update": update, "cached": self.present(entry["asset"]),
                                "bytes": entry["asset"]["bytes"]})
            print(json.dumps(records, ensure_ascii=False, indent=2))
            return
        name = identifier(args.id)
        require(name in chosen, f"{name}: not in enabled sources; run refresh")
        src, entry, lib = chosen[name]
        require(not args.expect or entry["asset"]["sha256"] == args.expect, "selection changed; refresh and reconfirm")
        info = entry["manifest"]
        target = self.packages.install_target(name, info["version"])
        if args.command == "upgrade":
            require(target.active, "not installed")
        if args.command != "download":
            older = target.version and version(info["version"]) < version(target.version)
            self.authorize(src["id"], args, older)
            if target.version and version(info["version"]) <= version(target.version):
                require(args.version and args.source, "choose --source and --version for a switch or downgrade")
                require(not target.matches(info["version"], src["id"], entry["asset"]["sha256"]),
                        "already installed")
        runtime = None
        if not self.packages.has_runtime(lib):
            runtime = self.cached(src, lib["asset"], args.offline)
        archive = self.cached(src, entry["asset"], args.offline)
        write_json(self.records / (entry["asset"]["sha256"] + ".json"),
                   {"id": name, "version": info["version"], "source": src["id"], "runtime": lib["asset"]["sha256"]})
        if args.command == "download":
            print("Verified", archive)
            self.snapshot()
            return
        origin = {"source": src["id"], "label": label(src), "method": "repository",
                  "publisher": fingerprint(src["public_key"])}
        if src["url"].startswith("https://github.com/"):
            origin["url"] = src["url"].split("?", 1)[0]
        self.packages.install(entry, archive, lib, runtime, origin)
        print("Saved release backup" if target.backup_only else "Installed", name, info["version"])
        self.after_commit()

    def after_commit(self):
        # A failure rebuilding the display cache cannot undo a published bundle.
        try:
            self.snapshot()
        except (OSError, ValueError, TypeError, KeyError, subprocess.SubprocessError) as exc:
            print(f"Installed; run refresh to rebuild display cache: {exc}", file=sys.stderr)
