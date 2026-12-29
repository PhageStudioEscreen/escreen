"""One account key for offline development. No package, network or official source changes."""
import base64
import hashlib
import json
import re

from . import developer
from .client import Client
from .formats import canonical, identifier, require, verify
from .sources import fingerprint, official


def inspect(client, digest):
    name = "dev-" + digest[:24]
    old = next((s for s in client.sources if s["id"] == name), None)
    require(not old or fingerprint(old["public_key"]) == digest, "publisher mismatch")
    policy = old.get("developer", {}) if old else {}
    state = ("missing" if not old else "disabled" if not old["enabled"] else
             "legacy" if not policy else "trusted" if policy["allow_new"] else "limited")
    apps, system = [], []
    allowed = set(old["apps"] if old else [])
    folder = client.packages.apps
    for path in sorted(folder.iterdir()) if folder.is_dir() else ():
        app = path.name
        if app == "menu" or app.startswith(".") or not (path/"info.json").is_file():
            continue
        if client.packages.is_system(app):
            if app not in policy.get("system_apps", []):
                system.append(app)
        elif app not in allowed and client.packages.origin(app).get("source") != name:
            apps.append(app)
    markers = client.packages.system_ids
    if markers.is_dir() and not markers.is_symlink():
        for marker in sorted(markers.iterdir()):
            if (marker.is_file() and not marker.is_symlink() and marker.name != "menu"
                    and marker.name not in system and marker.name not in policy.get("system_apps", [])):
                system.append(identifier(marker.name))
    result = dict(v=1, fingerprint=digest, state=state, apps=apps, system=system,
                  granted=sorted(allowed), systems=policy.get("system_apps", []))
    result["revision"] = hashlib.sha256(canonical([result, old])).hexdigest()
    return result, old


def execute(client, request):
    require(isinstance(request, dict) and set(request) in (
        {"public_key", "proof"}, {"public_key", "proof", "confirm"}), "invalid developer request")
    public, proof = request["public_key"], request["proof"]
    require(isinstance(public, str) and re.fullmatch(
        r"-----BEGIN PUBLIC KEY-----\nMCowBQYDK2VwAyEA[A-Za-z0-9+/]{43}=\n-----END PUBLIC KEY-----\n", public),
        "expected a canonical Ed25519 public key")
    digest = fingerprint(public)
    require(digest != fingerprint(official()["public_key"]) and isinstance(proof, dict)
            and set(proof) == {"format", "challenge", "fingerprint", "signature"}
            and proof["format"] == "escreen.developer.v1" and re.fullmatch("[0-9a-f]{32}", proof["challenge"])
            and proof["fingerprint"] == digest, "invalid developer proof")
    verify(proof, public)
    result, old = inspect(client, digest)
    if "confirm" not in request:
        return result
    confirm = request["confirm"]
    require(not client.read_only and isinstance(confirm, dict)
            and set(confirm) == {"fingerprint", "revision", "apps", "system"}
            and confirm["fingerprint"] == digest and confirm["revision"] == result["revision"],
            "developer or installed apps changed; inspect again")
    require(result["state"] not in ("disabled", "legacy") and (old or len(client.sources) < 16),
            "cannot extend this source")
    for field in ("apps", "system"):
        require(isinstance(confirm[field], list) and all(identifier(a) in result[field] for a in confirm[field]),
                "invalid application selection")
    systems = sorted(set(result["systems"] + confirm["system"]))
    apps = sorted(set(result["granted"] + confirm["apps"] + systems))
    policy = dict(allow_new=True, system_apps=systems,
                  runtimes=old["developer"]["runtimes"] if old else [])
    # Empty catalog URL means offline only. No dummy URL or untrusted package index.
    src = dict(old or dict(id="dev-" + digest[:24], label="开发者 · " + digest[:8], url="",
                           public_key=public, priority=1, enabled=True), apps=apps, developer=policy)
    developer.validate(src)
    if src != old:
        if old:
            client.sources[client.sources.index(old)] = src
        else:
            client.sources.append(src)
        client.save_sources()
        client.snapshot()
    return inspect(client, digest)[0]


def main(root, encoded):
    require(len(encoded) <= 16384, "oversized developer request")
    request = json.loads(base64.b64decode(encoded, validate=True))
    require(isinstance(request, dict), "invalid developer request")
    client = Client(root, read_only="confirm" not in request)
    with client.locked():
        print(json.dumps(execute(client, request), separators=(",", ":")))
