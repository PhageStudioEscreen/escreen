"""Device-owned application plans. Never accept a path, key or executable."""
import hashlib
import json
import os
from pathlib import Path
import re
import shutil
import struct
import sys
from types import SimpleNamespace
import zipfile
import zlib

from . import developer, formats, install, launch, local
from .client import Client
from .install import tree_id
from .sources import fingerprint, label


class Refused(Exception):
    pass


def need(condition, code):
    if not condition:
        raise Refused(code)


def selection(pick):
    kind, sep, key = pick.partition(":")
    need(sep and kind in ("install", "rollback", "launch", "uninstall", "restore"), "BAD_SELECTION")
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


def original_for(pkg, app, *, incoming=False, verify=True):
    """Identify the local non-development release, never a catalog candidate."""
    try:
        slot = pkg.original_slot(app)
        if incoming and slot is None:
            current = pkg.installed(app)
            if current and not current["version"].endswith("-dev"):
                slot = pkg.apps/app
        record = pkg.original_record(app, slot, verify=verify) if slot else None
        return slot, record
    except (ValueError, OSError, KeyError, AttributeError, TypeError, RuntimeError, struct.error) as exc:
        raise Refused("BAD_ORIGINAL") from exc


def original_summary(record):
    return {k: record[k] for k in ("version", "source")}


def display_text(value, limit):
    if not isinstance(value, str):
        return ""
    return "".join(c for c in " ".join(value.split()) if c.isprintable())[:limit]


def installed_apps(client, *, details=False):
    """Only live slots. Do not scan uploads, previous versions or online catalogs."""
    items, skipped = [], 0
    apps = client.packages.apps
    need(apps.is_dir() and not apps.is_symlink(), "BAD_PACKAGE")
    for folder in sorted(apps.iterdir()):
        app = folder.name
        if app.startswith(".") or app == "menu" or not folder.is_dir():
            continue
        try:
            current = client.packages.installed(app)
            formats.version(current["version"])
            name = current["name"].get("zh-cn") or current["name"]["en"]
            formats.require(isinstance(name, str) and name.isprintable() and 0 < len(name) <= 128, "invalid display name")
            row = dict(pick="launch:"+app, app=app, name=name, version=current["version"], source=origin(folder),
                       system=client.packages.is_system(app))
            try:
                _, original = original_for(client.packages, app, verify=False)
                if original:
                    row["original"] = original_summary(original)
                    row["restore"] = "restore:"+app
                else:
                    row["uninstall"] = "uninstall:"+app
            except Refused:
                row["original_error"] = True
            if details:
                desc = current.get("description")
                core = current["dependencies"]["pgs_core"]["version"]
                formats.version(core)
                row.update(author=display_text(current.get("author"), 128),
                           name_en=display_text(current["name"].get("en"), 128),
                           core=core, description_en=display_text(desc.get("en"), 512) if isinstance(desc, dict) else "",
                           description=display_text(desc.get("zh-cn") or desc.get("en"), 512) if isinstance(desc, dict) else "")
            items.append(row)
        except (OSError, ValueError, TypeError, KeyError, AttributeError):
            skipped += 1
    need(len(items) <= 96, "TOO_MANY_PACKAGES")
    return dict(items=items, skipped=skipped, installed_complete=not skipped)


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
    # A rejected upload says nothing about the installed applications. Don't
    # let a stale file disable all first installs from a workspace.
    installed = installed_apps(client)
    skipped += installed["skipped"]
    for item in installed["items"]:
        picks.append(item)
        app = item["app"]
        try:
            prev = apps / (".previous-" + app)
            if prev.is_dir() and not prev.is_symlink():
                old = formats.load(prev / "info.json", 65536)
                formats.version(old["version"])
                picks.append(dict(pick="rollback:"+app, app=app, name=old["name"]["zh-cn"],
                                  version=old["version"], source=origin(prev)))
        except (OSError, ValueError, TypeError, KeyError, AttributeError):
            skipped += 1
    need(len(picks) <= 96, "TOO_MANY_PACKAGES")
    return dict(items=picks, skipped=skipped, installed_complete=installed["installed_complete"])


def plan(client, pick, *, catalog=False, download=False):
    kind, key = selection(pick)
    need(not catalog or kind == "install", "BAD_SELECTION")
    pkg = client.packages
    size = 0
    extra_runtime = False
    publisher = ""
    builtin = False
    payload = None
    original = original_slot = None
    backup_only = False
    if kind == "install":
        if catalog:
            from .official_store import package
            summary, entry, lib, runtime, path = package(client, key, download=download)
        else:
            summary, entry, lib, runtime, path = staged(client, key)
        info = entry["manifest"]
        app, source = info["id"], summary["source"]
        backup_only = summary.get("backup_only", False)
        need(summary["status"] != "not_newer", "ALREADY_INSTALLED")
        if info["version"].endswith("-dev") or (summary["installed"] or "").endswith("-dev"):
            original_slot, original = original_for(pkg, app, incoming=info["version"].endswith("-dev"))
        if summary.get("backup_current", summary["installed"]) == info["version"]:
            # staged() has already verified the signature and app scope.
            # Only a trusted developer may iterate under its own dev label.
            need(info["version"].endswith("-dev") and developer.reserved(source)
                 and pkg.origin(app).get("source") == source, "VERSION_CONFLICT")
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
        payload = (entry, path, lib, runtime, dict(source=source, label=label(src), publisher=publisher,
                                                   method="repository" if catalog else "offline"))
        sha = key
    else:
        app = key
        need(pkg.installed(app), "NOT_INSTALLED")
        folder = pkg.apps / ((".previous-" if kind == "rollback" else "") + app)
        if kind in ("restore", "uninstall", "rollback"):
            original_slot, original = original_for(pkg, app)
            if kind == "restore":
                need(original_slot, "NO_ORIGINAL")
                folder = original_slot
            elif kind == "uninstall":
                need(not original_slot, "HAS_ORIGINAL")
        need(folder.is_dir() and not folder.is_symlink(), "NO_ROLLBACK")
        sha = original["tree"] if folder == original_slot else tree_id(folder)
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
    compared = summary["backup_current"] if backup_only else before
    if compared and formats.version(compared) > formats.version(info["version"]):
        risks.append("downgrade")
    if backup_only and original:
        risks.append("replace_release")
    elif kind == "install" and not backup_only and previous.exists() and previous != original_slot:
        risks.append("replace_previous")
    if kind == "launch" and payload:
        risks.append("switch_app")
    if kind == "uninstall":
        risks.append("remove_system" if pkg.is_system(app) else "remove_app")
    outgoing = None
    if current and not backup_only and kind in ("install", "uninstall", "restore", "rollback"):
        # Never leave a live process in a displaced or deleted slot.
        executable = "pgs_"+app
        if previous.exists():
            need(not next(launch.processes(previous/executable), None), "APP_RUNNING")
        if next(launch.processes(live/executable), None):
            outgoing = launch.switch_source(client.root)
            need(outgoing is not None and outgoing.app == app, "APP_RUNNING")
            risks.append("exit_app")
    core = info["dependencies"]["pgs_core"]
    result = dict(pick=pick, app=app, name=info["name"]["zh-cn"], version=info["version"], current=before, source=source,
                  publisher=publisher, sha256=sha, core=formats.core_key(core), install_runtime=extra_runtime,
                  required=size, risks=risks)
    if backup_only:
        result.update(backup_only=True, backup_current=compared)
    elif kind == "install" and info["version"].endswith("-dev"):
        # Explicit null distinguishes a first dev-only install from older
        # firmware that rotates the last release out of its only backup.
        result["original"] = original_summary(original) if original else None
    def slot_digest(path):
        return original["tree"] if path == original_slot else tree_id(path)

    binding = dict(plan=result, live=slot_digest(live), previous=slot_digest(previous) if kind in ("install", "uninstall", "restore") else "",
                   runtime="" if extra_runtime else formats.sha256(pkg.runtime(core)))
    if catalog:
        binding["catalog"] = "official"
    if original:
        binding["original"] = original
    if outgoing:
        binding["outgoing"] = outgoing
    if kind == "launch" and payload:
        # Bind the exact outgoing process, not just its app ID. Never publish a PID.
        binding["foreground"] = payload
    result["token"] = hashlib.sha256(formats.canonical(binding)).hexdigest()
    return result, (payload, outgoing)


def execute(root, req):
    action = req["action"]
    fields = {"list": {"action"}, "inventory": {"action"}, "plan": {"action", "pick"},
              "apply": {"action", "pick", "token", "accept"}}
    fields.update({"official-list": {"action"}, "official-prepare": fields["plan"], "official-apply": fields["apply"].copy()})
    if action == "apply" and req.get("consume") is True and req.get("pick", "").startswith("install:"):
        fields["apply"].add("consume")
    need(action in fields and set(req) == fields[action], "BAD_SELECTION")
    client = Client(root, read_only=action in ("inventory", "list", "plan"))
    with client.locked():
        if action == "inventory":
            return installed_apps(client, details=True)
        if action == "list":
            return choices(client)
        from .official_store import CatalogError, listing
        try:
            if action == "official-list":
                return listing(client)
            summary, (payload, outgoing) = plan(client, req["pick"], catalog=action.startswith("official-"),
                                                download=action == "official-prepare")
        except CatalogError as exc:
            raise Refused(str(exc)) from exc
        if action in ("plan", "official-prepare"):
            return summary
        need(req["token"] == summary["token"] and req["accept"] == summary["risks"], "PLAN_CHANGED")
        kind, _ = selection(summary["pick"])
        app = summary["app"]
        pkg = client.packages
        try:
            if outgoing:
                launch.return_to_menu(client.root, outgoing)
            if kind in ("install", "uninstall", "restore", "rollback") and summary["current"] and not summary.get("backup_only"):
                if next(launch.processes(pkg.apps/app/("pgs_"+app)), None):
                    raise launch.ForegroundChanged()
            if kind == "install":
                client.authorize(summary["source"], SimpleNamespace(allow_unofficial="unofficial" in req["accept"],
                                 allow_downgrade="downgrade" in req["accept"]), "downgrade" in summary["risks"])
                pkg.install(*payload)
            elif kind == "rollback":
                pkg.rollback(app, expected=f"{app}:{summary['current']}:{summary['version']}")
            elif kind == "restore":
                pkg.restore(app)
            elif kind == "uninstall":
                pkg.uninstall(app)
            else:
                if payload:
                    launch.return_to_menu(client.root, payload)
                launch.start(client.root, app)
            if kind != "launch":
                client.after_commit()
            if kind == "uninstall":
                need(not any(os.path.lexists(p) for p in (pkg.apps/app, pkg.apps/(".previous-"+app),
                         pkg.services/f"com.pgsapp.{app}.service")), "RESULT_UNKNOWN")
                return dict(token=summary["token"], version=summary["version"], verified="removed")
            installed = pkg.installed(app)
            live = pkg.apps / app
            if summary.get("backup_only"):
                slot, saved = original_for(pkg, app)
                need(installed["version"] == summary["current"] and saved and saved["version"] == summary["version"]
                     and saved["source"] == summary["source"], "RESULT_UNKNOWN")
                receipt = pkg.slot_origin(slot)
                actual = receipt["sha256"]
                verified = "backed_up"
            else:
                formats.check_bundle(live, dict(installed, id=app), legacy_id=app)
                need(installed["version"] == summary["version"] and pkg.has_runtime(installed["dependencies"]["pgs_core"]),
                     "RESULT_UNKNOWN")
                if kind == "install":
                    receipt = pkg.origin(app)
                    actual = receipt["sha256"]
                else:
                    actual = tree_id(live)
                verified = {"launch": "running", "restore": "restored"}.get(kind, "installed")
            need(actual == summary["sha256"], "RESULT_UNKNOWN")
            if kind == "install":
                need(receipt.get("publisher") == summary["publisher"], "RESULT_UNKNOWN")
            if req.get("consume"):
                # Only clean up the freshly staged, verified copy. A cache
                # cleanup failure must not turn a confirmed install into a retry.
                path = payload[1]
                try:
                    if not path.is_symlink() and path.is_file() and formats.sha256(path) == actual:
                        path.unlink()
                except OSError:
                    pass
            return dict(token=summary["token"], version=summary["version"], verified=verified)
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
