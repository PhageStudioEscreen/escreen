"""Device-owned grants for development publishers, independent of package authors."""
import re

from .formats import check_index, core_key, identifier, load, openssl, require, source_id, verify
from .sources import fingerprint, official


def reserved(name):
    return re.fullmatch(r"dev-[a-f0-9]{24}", name) is not None


def validate(src):
    """Never interpret a malformed or empty development allowlist as unrestricted."""
    if not reserved(src["id"]):
        require("developer" not in src, "invalid development source ID")
        return
    digest = fingerprint(src["public_key"])
    require(src["id"] == "dev-" + digest[:24] and digest != fingerprint(official()["public_key"]),
            "development key fingerprint mismatch")
    apps = src.get("apps")
    require(isinstance(apps, list) and all(identifier(a) != "menu" for a in apps),
            "invalid development app scope")
    if "developer" not in src:
        # Pre-migration trust-dev entries already pin one explicitly approved ID.
        require(len(apps) == 1, "legacy development grant must name one app")
        return
    policy = src["developer"]
    require(isinstance(policy, dict) and type(policy.get("allow_new")) is bool and (apps or policy["allow_new"])
            and isinstance(policy.get("system_apps"), list)
            and all(a in apps for a in policy["system_apps"])
            and isinstance(policy.get("runtimes"), list)
            and all(re.fullmatch("[0-9a-f]{64}", d) for d in policy["runtimes"]),
            "invalid development policy")


def permitted(src, packages, app, lib):
    """Use the same rule for catalogs, local installs and deployment preflight."""
    apps = src.get("apps", [])
    if "developer" not in src:
        return not apps or app in apps
    policy = src["developer"]
    if app == "menu":
        return False
    if packages.is_system(app):
        if app not in policy["system_apps"]:
            return False
    elif app not in apps:
        if not policy["allow_new"]:
            return False
        if packages.installed(app) and packages.origin(app).get("source") != src["id"]:
            return False
    # A grant for future apps is not permission to publish arbitrary shared
    # libraries. Only the exact runtime in an approved index can add a slot.
    return lib["asset"]["sha256"] in policy["runtimes"] or packages.has_runtime(lib)


def approve(client, args):
    app = identifier(args.app)
    path = args.index.resolve(strict=True)
    index = load(path)
    name = source_id(index["source"])
    require(re.fullmatch("[a-f0-9]{64}", args.fingerprint) and name == "dev-" + args.fingerprint[:24],
            "expected an independently checked development fingerprint")
    public = openssl("pkey", "-pubin", "-in", path.with_name(name+".pub"), "-pubout").decode("ascii")
    require(fingerprint(public) == args.fingerprint, "development key fingerprint mismatch")
    verify(index, public)
    entries, libs = check_index(index, name)
    require(len(entries) == 1 and next(iter(entries))[0] == app, "development index must contain this app only")
    manifest = next(iter(entries.values()))["manifest"]
    runtime = libs[core_key(manifest["dependencies"]["pgs_core"])]["asset"]["sha256"]
    old = next((s for s in client.sources if s["id"] == name), None)
    require(old or len(client.sources) < 16, "too many sources")
    require(not old or fingerprint(old["public_key"]) == args.fingerprint, "development publisher changed")
    require(not args.replace_grants or old, "cannot replace a missing development grant")
    require(not old or "developer" in old or args.replace_grants,
            "legacy grant: use --replace-grants to change its scope explicitly")
    base = old if old and not args.replace_grants else {}
    grants = base.get("developer", {})
    systems = set(grants.get("system_apps", [])) | {identifier(a) for a in args.system_app}
    apps = set(base.get("apps", [])) | systems | {app} | {identifier(a) for a in args.extra_apps}
    require("menu" not in apps, "the system desktop cannot be a development app")
    for target in apps - systems:
        require(not client.packages.is_system(target), f"system app requires explicit --system-app {target}")
    policy = dict(allow_new=args.allow_new or grants.get("allow_new", False), system_apps=sorted(systems),
                  runtimes=sorted(set(grants.get("runtimes", [])) | {runtime}))
    src = dict(old or dict(id=name, label="开发者 · "+name[4:12], url=str(path), public_key=public,
                           priority=1, enabled=True))
    src.update(apps=sorted(apps), developer=policy)
    validate(src)
    require(src != old, "development grant already exists")
    if old:
        client.sources[client.sources.index(old)] = src
    else:
        client.sources.append(src)
    client.save_sources()
    client.snapshot()
