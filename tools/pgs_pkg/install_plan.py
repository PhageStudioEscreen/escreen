"""Per-selection confirmation for the device's catalog and offline installers.

Do not bind display snapshots, catalog revisions, cache hits or free byte counts.
Only the selected package and the device state relevant to its installation matter.
"""
import errno
import hashlib
import http.client
import json
import os
from pathlib import Path
import re
import shutil
import struct
import subprocess
import sys
import urllib.error
import zipfile
import zlib

from . import developer, formats, install, local
from .client import Client, write_json
from .deployment import Refused, need, original_for, original_summary, origin
from .sources import fingerprint, label

ERRORS = (OSError, ValueError, KeyError, AttributeError, TypeError, RuntimeError,
          struct.error, zipfile.BadZipFile, zlib.error, EOFError, subprocess.SubprocessError)


def catalog_selection(client, args):
    # Unlike the interactive priority picker, a confirmed selection is never
    # allowed to resolve to another publisher/version if its source disappears.
    need(args.source and args.version, "BAD_SELECTION")
    app = formats.identifier(args.id)
    src = next((s for s in client.sources if s["id"] == args.source and s["enabled"] and s["url"]), None)
    need(src, "UNTRUSTED_SOURCE")
    need((client.indexes/(src["id"]+".json")).is_file(), "PLAN_CHANGED")
    try:
        apps, libs = client.catalog(src)
    except FileNotFoundError as exc:
        raise Refused("PLAN_CHANGED") from exc
    except ERRORS as exc:
        raise Refused("UNTRUSTED_SOURCE") from exc
    entry = apps.get((app, args.version))
    need(entry and entry["asset"]["sha256"] == args.expect, "PLAN_CHANGED")
    lib = libs[formats.core_key(entry["manifest"]["dependencies"]["pgs_core"])]
    need(developer.permitted(src, client.packages, app, lib), "UNTRUSTED_SOURCE")
    return src, entry, lib, None, None


def local_selection(client, args):
    path = Path(args.id)
    if args.inbox:
        inbox = client.root/"userdata/pgs/inbox"
        need(path.name == args.id and not inbox.is_symlink(), "BAD_SELECTION")
        path = inbox/path
    # Only installed trust anchors are supported by the device UI protocol.
    # A one-shot public key remains a separate manual CLI operation.
    need(not args.key, "BAD_SELECTION")
    try:
        row, entry, lib, runtime = local.inspect(client, path)
    except formats.PackageError as exc:
        # Legacy inspect() predates structured refusals. Never expose its
        # filesystem diagnostics, and fail closed on unknown malformed input.
        reason = str(exc)
        if reason in ("publisher not trusted or disabled", "application outside source scope",
                      "invalid Ed25519 signature") or reason.startswith("OpenSSL pkeyutl failed:"):
            raise Refused("UNTRUSTED_SOURCE") from exc
        if "original" in reason or "release pin" in reason:
            raise Refused("BAD_ORIGINAL") from exc
        if "runtime" in reason or "ELF" in reason:
            raise Refused("MISSING_RUNTIME") from exc
        raise
    need(row["sha256"] == args.expect, "PLAN_CHANGED")
    src = next(s for s in client.sources if s["id"] == row["source"] and s["enabled"])
    return src, entry, lib, path, runtime


def state(pkg, args, src, entry, lib, path):
    info = entry["manifest"]
    app, number = info["id"], info["version"]
    live, previous = pkg.apps/app, pkg.apps/(".previous-"+app)
    dev = number.endswith("-dev")
    slot, original = original_for(pkg, app, incoming=dev)
    target = pkg.install_target(app, number)
    link = pkg.services/info["package"]
    registered = os.path.lexists(link)
    if registered:
        need(link.is_symlink() and os.readlink(link) == f"../../../lib/pgs/apps/{app}/{link.name}", "BAD_SERVICE")
    need(not previous.is_symlink() and (not previous.exists() or previous.is_dir()), "BAD_PACKAGE")
    try:
        extra = not pkg.has_runtime(lib)
        runtime = "" if extra else formats.sha256(pkg.runtime(lib))
        # The outgoing app becomes the rollback slot. Its library can differ
        # from both the incoming runtime and the protected release's library.
        active_runtime = ""
        if target.active and not target.backup_only and slot != live:
            active_core = pkg.installed(app)["dependencies"]["pgs_core"]
            if pkg.runtime(active_core) != pkg.runtime(lib) and pkg.has_runtime(active_core):
                active_runtime = formats.sha256(pkg.runtime(active_core))
    except ERRORS as exc:
        raise Refused("MISSING_RUNTIME") from exc

    def digest(folder):
        return original["tree"] if folder == slot else install.tree_id(folder)

    risks = []
    older = bool(target.version and formats.version(number) < formats.version(target.version))
    if src["id"] != "official":
        risks.append("unofficial")
    if older:
        risks.append("downgrade")
    if target.backup_only and original:
        risks.append("replace_release")
    if not target.backup_only and target.active and previous.exists() and previous != slot:
        risks.append("replace_previous")
    plan = dict(command=args.command, id=app, version=number, source=src["id"], publisher=fingerprint(src["public_key"]),
                sha256=entry["asset"]["sha256"], installed=target.active or "",
                installed_source=origin(live) if target.active else "", older=older, risks=risks,
                core=formats.core_key(lib), install_runtime=extra, backup_only=target.backup_only,
                original=original_summary(original) if original else None)
    plan.update(target.backup_fields())
    # An original may still live in .previous. A backup-only write must bind
    # that original but not an unrelated, untouched development rollback slot.
    binding = dict(protocol="pgs.install.v1", plan=plan, entry=entry, lib=lib,
                   location=str(path.absolute()) if path else "", repository=src["url"], label=label(src),
                   live=digest(live), registered=registered, system=pkg.is_system(app), runtime=runtime,
                   original=original, original_slot=slot.name if slot else "", active_runtime=active_runtime)
    if not target.backup_only and target.active:
        binding["previous"] = digest(previous)
    plan["state_token"] = hashlib.sha256(formats.canonical(binding)).hexdigest()
    # Compare before reporting "already installed" or "not installed": both
    # can be the effect of the competing writer that invalidated this plan.
    if not args.plan:
        need(args.expect_state == plan["state_token"], "PLAN_CHANGED")
    need(args.command != "upgrade" or target.active, "NOT_INSTALLED")
    need(not target.matches(number, src["id"], args.expect), "ALREADY_INSTALLED")
    if target.version == number:
        # A dev iteration must stay with its publisher. Release backups
        # cannot be replaced under the same label; ordinary source switches
        # are still allowed when explicitly selected.
        same_source = target.origin.get("source") == src["id"]
        need(not target.backup_only and (same_source if dev else not same_source), "VERSION_CONFLICT")
    required = entry["asset"]["unpacked_bytes"] + (lib["asset"]["unpacked_bytes"] if extra else 0) + (1 << 20)
    parent = next(p for p in (pkg.apps, *pkg.apps.parents) if p.exists())
    need(shutil.disk_usage(parent).free >= required, "NO_SPACE")
    return plan, binding["live"]


def cached(client, src, asset, offline, code):
    try:
        return client.cached(src, asset, offline, quiet=True)
    except formats.PackageError as exc:
        if str(exc) == "insufficient cache space":
            raise Refused("NO_SPACE") from exc
        raise Refused(code) from exc
    except (http.client.HTTPException, urllib.error.URLError, ConnectionError, TimeoutError) as exc:
        raise Refused("DOWNLOAD_FAILED") from exc


def verify_install(pkg, plan, before):
    app = plan["id"]
    slot = pkg.apps/app
    if plan["backup_only"]:
        need(install.tree_id(slot) == before, "RESULT_UNKNOWN")
        slot, saved = original_for(pkg, app)
        need(saved and saved["version"] == plan["version"] and saved["source"] == plan["source"], "RESULT_UNKNOWN")
    else:
        info = pkg.installed(app)
        formats.check_bundle(slot, info)
        link = pkg.services/info["package"]
        need(info["version"] == plan["version"] and pkg.has_runtime(info["dependencies"]["pgs_core"])
             and os.readlink(link) == f"../../../lib/pgs/apps/{app}/{link.name}", "RESULT_UNKNOWN")
    actual = pkg.slot_origin(slot)
    need(actual["sha256"] == plan["sha256"] and actual["source"] == plan["source"]
         and actual.get("publisher") == plan["publisher"], "RESULT_UNKNOWN")
    return dict(plan, verified="backed_up" if plan["backup_only"] else "installed")


def execute(args):
    need(re.fullmatch("[0-9a-f]{64}", args.expect or ""), "BAD_SELECTION")
    if not args.plan:
        need(re.fullmatch("[0-9a-f]{64}", args.expect_state or ""), "PLAN_CHANGED")
    client = Client(args.root)
    with client.locked():
        offline_file = args.command == "install-local"
        select = local_selection if offline_file else catalog_selection
        src, entry, lib, path, runtime = select(client, args)
        plan, before = state(client.packages, args, src, entry, lib, path)
        # A catalog plan may precede download. Apply authenticates the very
        # same selected bytes, not a cache flag or the latest release.
        if args.plan and not offline_file:
            return plan
        if not args.plan:
            try:
                client.authorize(src["id"], args, plan["older"])
            except formats.PackageError as exc:
                raise Refused("CONFIRM_REQUIRED") from exc
        metadata = dict(source=src["id"], label=label(src), publisher=plan["publisher"],
                        method="offline" if offline_file else "repository")
        if not offline_file:
            if plan["install_runtime"]:
                runtime = cached(client, src, lib["asset"], args.offline, "MISSING_RUNTIME")
            path = cached(client, src, entry["asset"], args.offline, "BAD_PACKAGE")
            if src["url"].startswith("https://github.com/"):
                metadata["url"] = src["url"].split("?", 1)[0]
            write_json(client.records/(args.expect+".json"), dict(id=plan["id"], version=plan["version"],
                       source=src["id"], runtime=lib["asset"]["sha256"]))
        install.preflight(path, entry["asset"], info=entry["manifest"])
        if plan["install_runtime"]:
            need(runtime is not None, "MISSING_RUNTIME")
            try:
                install.preflight(runtime, lib["asset"], core=lib)
            except ERRORS as exc:
                raise Refused("MISSING_RUNTIME") from exc
        if args.plan:
            return plan
        try:
            client.packages.install(entry, path, lib, runtime, metadata)
            result = verify_install(client.packages, plan, before)
            client.after_commit()
            return result
        except Exception as exc:
            # Once the installer starts, failure alone cannot prove no write.
            raise Refused("RESULT_UNKNOWN") from exc


def main(args):
    try:
        response = dict(v=1, ok=True, result=execute(args))
    except Refused as exc:
        response = dict(v=1, ok=False, code=str(exc))
    except BlockingIOError:
        response = dict(v=1, ok=False, code="DEVICE_BUSY")
    except ERRORS as exc:
        code = "NO_SPACE" if getattr(exc, "errno", None) in (errno.ENOSPC, errno.EDQUOT) else "BAD_PACKAGE"
        response = dict(v=1, ok=False, code=code)
    print(json.dumps(response, allow_nan=False))
    if not response["ok"]:
        sys.exit(2)
