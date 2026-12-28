"""Offline, device-owned application plans. Never accept a path, key or executable."""
import hashlib
import json
import os
from pathlib import Path
import re
import shutil
import stat
import struct
import sys
from types import SimpleNamespace
import zipfile
import zlib

from . import formats, install, launch, local
from .client import Client
from .sources import fingerprint, label


class Refused(Exception):
    pass


def need(condition, code):
    if not condition:
        raise Refused(code)


def selection(pick):
    kind, sep, key = pick.partition(":")
    need(sep and kind in ("install", "rollback", "launch"), "BAD_SELECTION")
    if kind == "install":
        need(re.fullmatch("[0-9a-f]{64}", key), "BAD_SELECTION")
    else:
        need(formats.identifier(key) != "menu", "BAD_SELECTION")
    return kind, key


def staged(client, digest):
    folder = client.root / "tmp/boardduet"
    need(not folder.is_symlink() and folder.is_dir() and not (folder.stat().st_mode & 0o077)
         and folder.stat().st_uid == os.geteuid(), "NOT_STAGED")
    path = folder / (digest + ".pgsapp")
    need(path.is_file() and not path.is_symlink() and path.stat().st_nlink == 1
         and path.stat().st_uid == os.geteuid(), "NOT_STAGED")
    try:
        summary, entry, lib, runtime = local.inspect(client, path, embedded_only=True)
    except formats.PackageError as exc:
        if "publisher not trusted" in str(exc) or "outside source scope" in str(exc):
            raise Refused("UNTRUSTED_SOURCE") from exc
        raise
    need(summary["sha256"] == digest and summary["id"] != "menu", "BAD_PACKAGE")
    return summary, entry, lib, runtime, path


def origin(folder):
    record = folder / ".pgs-origin.json"
    if not record.exists():
        return "builtin"
    return formats.source_id(formats.load(record, 4096)["source"])


def tree_id(folder):
    """Pin even factory versions without origin metadata, including their assets."""
    if not folder.exists():
        return ""
    need(folder.is_dir() and not folder.is_symlink(), "BAD_PACKAGE")
    digest = hashlib.sha256()
    for file in sorted(folder.rglob("*")):
        mode = file.lstat().st_mode
        if stat.S_ISDIR(mode):
            continue
        need(stat.S_ISREG(mode), "BAD_PACKAGE")
        digest.update(formats.canonical([str(file.relative_to(folder)), mode, formats.sha256(file)]))
    return digest.hexdigest()


def choices(client):
    folder = client.root / "tmp/boardduet"
    picks = []
    skipped = 0
    if folder.is_dir() and not folder.is_symlink():
        for path in sorted(folder.glob("*.pgsapp")):
            if not re.fullmatch("[0-9a-f]{64}", path.stem):
                continue
            if len(picks) + skipped >= 24:
                raise Refused("TOO_MANY_PACKAGES")
            try:
                row = staged(client, path.stem)[0]
                picks.append(dict(pick="install:"+path.stem, app=row["id"], name=row["name"],
                                  version=row["version"], source=row["source"]))
            except (Refused, OSError, ValueError, TypeError, KeyError, AttributeError):
                skipped += 1
    apps = client.packages.apps
    if apps.is_dir():
        for folder in sorted(apps.iterdir()):
            app = folder.name
            if app.startswith(".") or app == "menu" or not folder.is_dir():
                continue
            try:
                current = client.packages.installed(app)
                formats.version(current["version"])
                picks.append(dict(pick="launch:"+app, app=app, name=current["name"]["zh-cn"],
                                  version=current["version"], source=origin(folder)))
                prev = apps / (".previous-" + app)
                if prev.is_dir() and not prev.is_symlink():
                    old = formats.load(prev / "info.json", 65536)
                    formats.version(old["version"])
                    picks.append(dict(pick="rollback:"+app, app=app, name=old["name"]["zh-cn"],
                                      version=old["version"], source=origin(prev)))
            except (OSError, ValueError, TypeError, KeyError, AttributeError):
                skipped += 1
    need(len(picks) <= 96, "TOO_MANY_PACKAGES")
    return dict(items=picks, skipped=skipped)


def plan(client, pick):
    kind, key = selection(pick)
    pkg = client.packages
    size = 0
    extra_runtime = False
    publisher = ""
    builtin = False
    payload = None
    if kind == "install":
        summary, entry, lib, runtime, path = staged(client, key)
        info = entry["manifest"]
        app, source = info["id"], summary["source"]
        need(summary["status"] != "not_newer", "ALREADY_INSTALLED")
        need(summary["installed"] != info["version"], "VERSION_CONFLICT")
        need(summary["status"] != "missing_runtime", "MISSING_RUNTIME")
        src = next(s for s in client.sources if s["id"] == source and s["enabled"])
        publisher = fingerprint(src["public_key"])
        size = entry["asset"]["unpacked_bytes"] + (1 << 20)
        extra_runtime = runtime is not None
        if extra_runtime:
            size += lib["asset"]["unpacked_bytes"]
        need(shutil.disk_usage(pkg.apps).free >= size, "NO_SPACE")
        # The signed comment authenticates bytes, not whether those bytes
        # contain the claimed executable, service entry or runtime SONAME.
        errors = (OSError, ValueError, TypeError, KeyError, AttributeError, RuntimeError,
                  struct.error, zipfile.BadZipFile, zlib.error, EOFError)
        try:
            install.preflight(path, entry["asset"], info=info)
        except errors as exc:
            raise Refused("BAD_PACKAGE") from exc
        if extra_runtime:
            try:
                install.preflight(runtime, lib["asset"], core=lib)
            except errors as exc:
                raise Refused("MISSING_RUNTIME") from exc
        payload = (entry, path, lib, runtime, dict(source=source, label=label(src), method="offline"))
        sha = key
    else:
        app = key
        need(pkg.installed(app), "NOT_INSTALLED")
        folder = pkg.apps / ((".previous-" if kind == "rollback" else "") + app)
        need(folder.is_dir() and not folder.is_symlink(), "NO_ROLLBACK")
        sha = tree_id(folder)
        info = formats.load(folder/"info.json", 65536)
        info.setdefault("id", app)
        need(info["id"] == app, "BAD_PACKAGE")
        formats.check_bundle(folder, info, legacy_id=app)
        need(pkg.has_runtime(info["dependencies"]["pgs_core"]), "MISSING_RUNTIME")
        source = origin(folder)
        builtin = not (folder/".pgs-origin.json").exists()
        if kind == "launch":
            need(not next(launch.processes(folder / info["paths"]["executable"]), None), "APP_RUNNING")
            if not launch.available(client.root):
                payload = launch.switch_source(client.root)
                need(payload is not None, "MENU_REQUIRED")
                need(payload.app != app, "APP_RUNNING")
                menu = pkg.installed("menu")
                need(menu and pkg.has_runtime(menu["dependencies"]["pgs_core"]), "MENU_REQUIRED")
                formats.check_bundle(pkg.apps/"menu", dict(menu, id="menu"), legacy_id="menu")
                service = pkg.services/"com.pgsapp.menu.service"
                need(service.is_symlink() and os.readlink(service) == f"../../../lib/pgs/apps/menu/{service.name}",
                     "BAD_SERVICE")
    current = pkg.installed(app)
    before = current["version"] if current else ""
    previous = pkg.apps / (".previous-" + app)
    live = pkg.apps / app
    need(not previous.is_symlink(), "BAD_PACKAGE")
    link = pkg.services / info["package"]
    if os.path.lexists(link) or kind == "launch":
        need(link.is_symlink() and os.readlink(link) == f"../../../lib/pgs/apps/{app}/{link.name}", "BAD_SERVICE")
    risks = []
    if source != "official" and not builtin:
        risks.append("unofficial")
    if before and formats.version(before) > formats.version(info["version"]):
        risks.append("downgrade")
    if kind == "install" and previous.exists():
        risks.append("replace_previous")
    if kind == "launch" and payload:
        risks.append("switch_app")
    core = info["dependencies"]["pgs_core"]
    result = dict(pick=pick, app=app, name=info["name"]["zh-cn"], version=info["version"], current=before, source=source,
                  publisher=publisher, sha256=sha, core=formats.core_key(core), install_runtime=extra_runtime,
                  required=size, risks=risks)
    binding = dict(plan=result, live=tree_id(live), previous=tree_id(previous) if kind=="install" else "",
                   runtime="" if extra_runtime else formats.sha256(pkg.runtime(core)))
    if kind == "launch" and payload:
        # Bind the exact outgoing process, not just its app ID. Never publish a PID.
        binding["foreground"] = payload
    result["token"] = hashlib.sha256(formats.canonical(binding)).hexdigest()
    return result, payload


def execute(root, req):
    action = req["action"]
    fields = {"list": {"action"}, "plan": {"action", "pick"}, "apply": {"action", "pick", "token", "accept"}}
    need(action in fields and set(req) == fields[action], "BAD_SELECTION")
    client = Client(root, read_only=action != "apply")
    with client.locked():
        if action == "list":
            return choices(client)
        summary, payload = plan(client, req["pick"])
        if action == "plan":
            return summary
        need(req["token"] == summary["token"] and req["accept"] == summary["risks"], "PLAN_CHANGED")
        kind, _ = selection(summary["pick"])
        app = summary["app"]
        pkg = client.packages
        try:
            if kind == "install":
                client.authorize(summary["source"], SimpleNamespace(allow_unofficial="unofficial" in req["accept"],
                                 allow_downgrade="downgrade" in req["accept"]), "downgrade" in summary["risks"])
                pkg.install(*payload)
            elif kind == "rollback":
                pkg.rollback(app, expected=f"{app}:{summary['current']}:{summary['version']}")
            else:
                if payload:
                    launch.return_to_menu(client.root, payload)
                launch.start(client.root, app)
            if kind != "launch":
                client.after_commit()
            installed = pkg.installed(app)
            live = pkg.apps / app
            formats.check_bundle(live, dict(installed, id=app), legacy_id=app)
            need(installed["version"] == summary["version"] and pkg.has_runtime(installed["dependencies"]["pgs_core"]),
                 "RESULT_UNKNOWN")
            actual = pkg.origin(app)["sha256"] if kind == "install" else tree_id(live)
            need(actual == summary["sha256"], "RESULT_UNKNOWN")
            return dict(token=summary["token"], version=installed["version"], verified="running" if kind=="launch" else "installed")
        except launch.ForegroundChanged as exc:
            raise Refused("PLAN_CHANGED") from exc
        except Exception as exc:
            # A failure after switching slots must never be reported as "not installed".
            raise Refused("RESULT_UNKNOWN") from exc


def main(root):
    try:
        data = sys.stdin.buffer.read(2049)
        need(len(data) <= 2048, "BAD_SELECTION")
        result = execute(root, formats.parse(data))
        response = dict(v=1, ok=True, result=result)
    except Refused as exc:
        response = dict(v=1, ok=False, code=str(exc))
    except BlockingIOError:
        response = dict(v=1, ok=False, code="DEVICE_BUSY")
    except (OSError, ValueError, KeyError, AttributeError, TypeError, RuntimeError, StopIteration):
        response = dict(v=1, ok=False, code="BAD_PACKAGE")
    print(json.dumps(response, allow_nan=False))
    if not response["ok"]:
        sys.exit(2)
