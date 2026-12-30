"""Device-owned official catalog. No caller-supplied sources, paths or keys."""
import http.client
import subprocess
import urllib.error

from . import formats, local
from .sources import fingerprint


class CatalogError(Exception):
    pass


def latest(client, *, refresh):
    src = client.sources[0]
    if src["id"] != "official" or not src["enabled"]:
        raise CatalogError("SOURCE_DISABLED")
    try:
        apps, libs = client.catalog(src, refresh=refresh)
    except urllib.error.HTTPError as exc:
        raise CatalogError("NO_CATALOG" if exc.code == 404 else "CATALOG_NETWORK") from exc
    except (OSError, http.client.HTTPException) as exc:
        raise CatalogError("CATALOG_NETWORK" if refresh else "PLAN_CHANGED") from exc
    except (ValueError, TypeError, KeyError, subprocess.SubprocessError) as exc:
        raise CatalogError("BAD_CATALOG") from exc
    chosen = {}
    for (name, number), entry in apps.items():
        if name == "menu" or number.endswith("-dev"):
            continue
        lib = libs[formats.core_key(entry["manifest"]["dependencies"]["pgs_core"])]
        if lib["version"].endswith("-dev"):
            continue
        if name not in chosen or formats.version(number) > formats.version(chosen[name][0]["manifest"]["version"]):
            chosen[name] = (entry, lib)
    return src, chosen


def listing(client):
    src, chosen = latest(client, refresh=True)
    if len(chosen) > 96:
        raise CatalogError("TOO_MANY_PACKAGES")
    items = []
    for name, (entry, lib) in sorted(chosen.items()):
        info, asset = entry["manifest"], entry["asset"]
        target = client.packages.install_target(name, info["version"])
        release = formats.version(info["version"])
        compared = formats.version(target.version) if target.version else None
        size = asset["bytes"] + (0 if client.packages.has_runtime(lib) else lib["asset"]["bytes"])
        items.append(dict(app=name, name=info["name"]["zh-cn"], version=info["version"],
                          sha256=asset["sha256"], current=target.active or "", size=size,
                          update=compared is not None and release > compared,
                          older=compared is not None and release < compared, **target.backup_fields()))
    return dict(items=items, publisher=fingerprint(src["public_key"]))


def package(client, digest, *, download):
    # Re-read and authenticate the catalog under the same lock as apply.
    # An expired selection never silently resolves to another release.
    src, chosen = latest(client, refresh=False)
    for entry, lib in chosen.values():
        if entry["asset"]["sha256"] == digest:
            break
    else:
        raise CatalogError("PLAN_CHANGED")
    try:
        if not client.packages.has_runtime(lib):
            client.cached(src, lib["asset"], not download, quiet=True)
        path = client.cached(src, entry["asset"], not download, quiet=True)
    except (OSError, http.client.HTTPException) as exc:
        raise CatalogError("DOWNLOAD_FAILED" if download else "PLAN_CHANGED") from exc
    except formats.PackageError as exc:
        raise CatalogError("BAD_PACKAGE" if download else "PLAN_CHANGED") from exc
    summary, actual, runtime, archive = local.inspect(client, path, embedded_only=True)
    # Package comments carry the immutable filename, not the catalog download URL.
    embedded_lib = dict(lib, asset=dict(lib["asset"], url=lib["asset"]["file"]))
    if (summary["source"] != "official" or summary["sha256"] != digest or
            actual["manifest"] != entry["manifest"] or runtime != embedded_lib):
        raise CatalogError("BAD_PACKAGE")
    return summary, actual, runtime, archive, path
