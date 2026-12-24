#!/usr/bin/env python3
"""End-to-end PGS release/install tests against any staged EScreen ARM root. No network."""
import argparse
import base64
import json
import os
import shutil
import stat
import subprocess
import sys
import tempfile
import zipfile
from pathlib import Path

PROJECT = Path(__file__).resolve().parents[2]
TOOLS = PROJECT / "tools"
sys.path.insert(0, str(TOOLS))
from pgs_pkg.formats import openssl, sha256, signing_bytes, verify


def run(*cmd, good=True, env=None):
    result = subprocess.run(cmd, text=True, capture_output=True, timeout=40, env=env)
    assert (result.returncode == 0) == good, (cmd, result.stdout, result.stderr)
    if not good:
        assert "Traceback" not in result.stderr, result.stderr
    return result.stdout


def check(root, tmp):
    release = tmp / "arm"
    stage = release / "usr/lib/pgs/apps/setting"
    shutil.copytree(root / "usr/lib/pgs/apps/setting", stage)
    device = tmp / "device"
    packages = device / "usr/lib/pgs/apps"
    installed = packages / "setting"
    cache = device / "userdata/pgs/cache"
    config = device / "userdata/pgs/apps/setting/config.json"
    config.parent.mkdir(parents=True)
    config.write_text('{"sound":{"volume":15}}')
    before = sha256(config)
    key = tmp / "sign.key"
    openssl("genpkey", "-algorithm", "Ed25519", "-out", key)

    def pkg(*args, good=True, expected=None):
        env = {**os.environ, "PGS_ROLLBACK_EXPECT": expected} if expected is not None else None
        return run(TOOLS / "pgs-pkg", "--root", device, *args, good=good, env=env)

    def pack(dest, number, revision, *args, source="stable", good=True):
        manifest = stage / "info.json"
        obj = json.loads(manifest.read_text())
        obj["version"] = number
        manifest.write_text(json.dumps(obj, ensure_ascii=False, indent=2))
        run(sys.executable, TOOLS / "pgs_pack.py", "--key", key, "--root", release, "--runtime-root", root,
            "--out", dest, "--source", source, "--revision", str(revision), *args, good=good)

    def current():
        return json.loads((installed / "info.json").read_text())["version"]

    stable, beta = tmp / "stable", tmp / "beta"
    assert pkg("source", "list").strip() == (
        "official enabled 200 https://github.com/PhageStudioEscreen/escreen/releases/latest/download/index.json")
    pkg("source", "remove", "official", good=False)
    pkg("source", "disable", "official")
    pack(stable, "0.1.2", 1)
    pack(tmp / "repeat", "0.1.2", 1)
    assert (stable / "index.json").read_bytes() == (tmp / "repeat/index.json").read_bytes()
    pack(beta, "0.1.10", 2, source="beta")
    pkg("source", "add", "stable", stable / "index.json", "--key", stable / "stable.pub", "--priority", "200")
    pkg("source", "add", "beta", beta / "index.json", "--key", beta / "beta.pub", "--app", "setting")
    pkg("refresh")
    assert json.loads(pkg("list"))[0]["available"] == "0.1.2"
    pkg("install", "setting", good=False)  # never silently install a third-party package
    pkg("download", "setting")
    assert not installed.exists()
    archive = next((cache / "packages").glob("*.pgsapp"))
    archive.write_bytes(b"corrupt")
    pkg("install", "setting", "--offline", "--allow-unofficial", good=False)
    assert not installed.exists()
    pkg("download", "setting")
    stable.rename(tmp / "offline")
    pkg("install", "setting", "--offline", "--allow-unofficial")
    assert current() == "0.1.2" and sha256(config) == before
    previous = packages / ".previous-setting"
    assert not previous.exists()
    service = device / "usr/share/dbus-1/services/com.pgsapp.setting.service"
    assert service.is_symlink() and service.resolve() == installed / service.name
    assert not (installed / "resources/defaults.json").stat().st_mode & 0o222
    assert len(list((device / "usr/lib/pgs/libs/pgs_core").glob("*/*.so.*"))) == 1
    pkg("source", "disable", "stable")
    assert json.loads(pkg("list", "--updates"))[0]["available"] == "0.1.10"
    pkg("upgrade", "setting", "--expect", "a" * 64, good=False)
    assert current() == "0.1.2"
    pkg("upgrade", "setting", "--allow-unofficial")
    assert current() == "0.1.10" and sha256(config) == before
    pkg("upgrade", "setting", "--allow-unofficial", good=False)
    pkg("clean")  # Rolling back must not need a cached archive or a network request.
    assert json.loads((previous / "info.json").read_text())["version"] == "0.1.2"
    backup = previous / "pgs_setting"
    binary = backup.read_bytes()
    backup.write_bytes(b"broken")
    pkg("rollback", "setting", good=False)
    assert current() == "0.1.10" and sha256(config) == before
    backup.write_bytes(binary)
    for stale in ("setting:0.1.9:0.1.2", "setting:0.1.10:0.1.1", "other:0.1.10:0.1.2"):
        pkg("rollback", "setting", good=False, expected=stale)
        assert current() == "0.1.10" and sha256(config) == before
    pkg("rollback", "setting", expected="setting:0.1.10:0.1.2")
    assert current() == "0.1.2" and sha256(config) == before
    assert json.loads((previous / "info.json").read_text())["version"] == "0.1.10"
    assert service.resolve() == installed / service.name
    assert json.loads(pkg("list", "--updates"))[0]["available"] == "0.1.10"
    original = (beta / "index.json").read_bytes()
    index = json.loads(original)
    index["revision"] = 1000
    (beta / "index.json").write_text(json.dumps(index))
    pkg("refresh", good=False)
    assert json.loads(pkg("list"))[0]["available"] == "0.1.10"
    assert (cache / "indexes/beta.json").read_bytes() == original
    print("PASS: reproducibility, priorities, offline install, updates, pinning, rollback, configuration, bad signature")

    def sign():
        body = tmp / "body"
        body.write_bytes(signing_bytes(index))
        sig = openssl("pkeyutl", "-sign", "-rawin", "-inkey", key, "-in", body)
        index["signature"] = base64.b64encode(sig).decode()
        (beta / "index.json").write_text(json.dumps(index))

    index["revision"] = 1
    sign()
    pkg("refresh", good=False)
    asset = index["apps"][0]["asset"]
    file = beta / asset["file"]
    safe = file.read_bytes()
    pkg("clean")
    file.write_bytes(safe[:-1])
    pkg("upgrade", "setting", "--allow-unofficial", good=False)
    assert not list((cache / "packages").iterdir())
    for n, bad in enumerate(["../../escape", "/absolute", "resources/../../escape", "resources/link"]):
        file.write_bytes(safe)
        with zipfile.ZipFile(file, "a") as z:
            entry = zipfile.ZipInfo(bad)
            entry.external_attr = (stat.S_IFLNK if bad.endswith("link") else stat.S_IFREG) << 16
            z.writestr(entry, b"outside")
        asset.update(sha256=sha256(file), bytes=file.stat().st_size, unpacked_bytes=asset["unpacked_bytes"] + 7)
        index["revision"] = n + 3
        sign()
        pkg("refresh")
        pkg("upgrade", "setting", "--allow-unofficial", good=False)
        assert current() == "0.1.2" and sha256(config) == before and not (packages / "escape").exists()
        asset["unpacked_bytes"] -= 7
    print("PASS: signed replay, partial download, archive path and link rejection, previous installation retained")

    github = tmp / "github"
    gh = ("--repo", "test-org/test-apps", "--tag")
    pack(github, "0.1.2", 11, *gh, "v11")
    pack(tmp / "incremental", "0.1.3", 12, *gh, "v12", "--previous", github / "index.json")
    result = json.loads((tmp / "incremental/index.json").read_text())
    verify(result, (github / "stable.pub").read_text())
    assert result["history"][0]["manifest"]["version"] == "0.1.2"
    assert "/releases/download/v12/" in result["apps"][0]["asset"]["url"]
    assert "/releases/download/v11/" in result["libraries"][0]["asset"]["url"]
    assert not list((tmp / "incremental").glob("*.pgslib"))
    pack(tmp / "downgrade", "0.1.1", 13, *gh, "v13", "--previous", github / "index.json", good=False)
    print("PASS: signed GitHub release URLs, incremental catalog, immutable runtime reuse, downgrade rejection")

    full = tmp / "full"
    flags = (*gh, "v13", "--previous", tmp / "incremental/index.json", "--full")
    pack(full, "0.1.3", 13, *flags)
    snapshot = json.loads((full / "index.json").read_text())
    verify(snapshot, (github / "stable.pub").read_text())
    assert snapshot["history"] == result["history"]
    for kind in ("apps", "libraries"):
        asset = snapshot[kind][0]["asset"]
        assert "/releases/download/v13/" in asset["url"]
        assert sha256(full / asset["file"]) == result[kind][0]["asset"]["sha256"]
    (stage / "resources/extra.txt").write_text("unversioned change")
    pack(tmp / "unversioned", "0.1.3", 13, *flags, good=False)
    print("PASS: full release reuses bytes, refreshes URLs, preserves history and rejects changed versions")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("root", type=Path)
    with tempfile.TemporaryDirectory() as folder:
        check(parser.parse_args().root.resolve(), Path(folder))
