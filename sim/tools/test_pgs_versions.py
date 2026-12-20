#!/usr/bin/env python3
"""Exercise source/version choice, provenance and cache cleanup with signed ARM fixtures."""
import argparse
import json
import shutil
import subprocess
import sys
import tempfile
from pathlib import Path

TOOLS = Path(__file__).resolve().parents[2] / "tools"
sys.path.insert(0, str(TOOLS))
from pgs_pkg.formats import load, openssl, sign


def command(*args, ok=True):
    proc = subprocess.run(args, text=True, capture_output=True, timeout=40)
    assert (proc.returncode == 0) == ok and "Traceback" not in proc.stderr, (args, proc.stdout, proc.stderr)
    return proc.stdout


def prepare(root, tmp):
    device = tmp / "device"
    app = tmp / "build/usr/lib/pgs/apps/setting"
    shutil.copytree(root / "usr/lib/pgs/apps/setting", app)
    (device / "usr/lib/pgs/apps").mkdir(parents=True)

    def pkg(*args, ok=True):
        return command(TOOLS / "pgs-pkg", "--root", device, *args, ok=ok)

    pkg("source", "disable", "official")
    for publisher, versions in (("alpha", ["0.1.2", "0.1.10"]), ("bravo", ["0.1.10"])):
        key = tmp / (publisher + ".key")
        openssl("genpkey", "-algorithm", "Ed25519", "-out", key)
        previous = []
        feed = tmp / publisher
        feed.mkdir()
        for number in versions:
            manifest = load(app / "info.json")
            manifest["version"] = number
            (app / "info.json").write_text(json.dumps(manifest))
            release = tmp / (publisher + "-" + number)
            command(sys.executable, TOOLS / "pgs_pack.py", "--root", tmp / "build", "--runtime-root", root,
                    "--key", key, "--out", release, "--source", publisher, "--revision", str(len(previous)+1),
                    "--repo", f"publisher/{publisher}", "--tag", "v" + number, *previous)
            previous = ["--previous", release / "index.json"]
            shutil.copytree(release, feed, dirs_exist_ok=True)
        index = load(feed / "index.json")
        for record in index["apps"] + index["history"] + index["libraries"]:
            record["asset"]["url"] = record["asset"]["file"]
        sign(index, key)
        (feed / "index.json").write_text(json.dumps(index))
        pkg("source", "add", publisher, feed / "index.json", "--key", feed / (publisher + ".pub"))
    pkg("refresh")
    return pkg


def test(root, tmp):
    pkg = prepare(root, tmp)
    device = tmp / "device"
    packages = device / "usr/lib/pgs/apps"
    data = device / "userdata/pgs/apps/setting"
    data.mkdir(parents=True)
    (data / "prefs").write_text("keep")
    inbox = device / "userdata/pgs/inbox"
    inbox.mkdir()
    (inbox / "mine.pgsapp").write_text("keep")
    offers = json.loads(pkg("list", "--all-versions"))
    assert [(o["source"],o["available"]) for o in offers] == [
        ("alpha","0.1.10"), ("bravo","0.1.10"), ("alpha","0.1.2")]
    assert json.loads(pkg("list"))[0]["available"] == "0.1.10"
    pkg("source", "rename", "bravo", "我的仓库")
    pkg("source", "rename", "bravo", "官方软件源", ok=False)
    pkg("source", "rename", "official", "fake", ok=False)
    assert "我的仓库" in pkg("source", "list")
    alpha = ["setting","--source","alpha","--version","0.1.10"]
    bravo = ["setting","--source","bravo","--version","0.1.10"]
    old = ["setting","--source","alpha","--version","0.1.2"]
    for args in (alpha, bravo, old):
        pkg("download", *args)
    pkg("install", *alpha, ok=False)
    pkg("install", *alpha, "--allow-unofficial", "--offline")
    pkg("upgrade", *bravo, "--allow-unofficial", "--offline")
    origin = packages / "setting/.pgs-origin.json"
    assert load(origin)["source"] == "bravo" and load(origin)["label"] == "我的仓库"
    pkg("upgrade", *old, "--allow-unofficial", ok=False)
    pkg("upgrade", *old, "--allow-unofficial", "--allow-downgrade", "--offline")
    assert load(origin)["version"] == "0.1.2"
    pkg("rollback", "setting")
    assert load(origin)["source"] == "bravo"
    print("PASS: same-version source switch, explicit downgrade, persistent provenance and rollback")
    summary = json.loads(pkg("cache"))
    for group in ("installed", "pending", "old"):
        assert summary[group]["count"] >= 1, summary
        result = json.loads(pkg("clean", "--category", group))
        assert not result[group]["count"]
    pkg("clean")
    assert not json.loads(pkg("cache"))["all"]["bytes"]
    assert (packages / ".previous-setting/pgs_setting").is_file()
    assert (packages / "setting/pgs_setting").is_file()
    assert (data / "prefs").read_text() == (inbox / "mine.pgsapp").read_text() == "keep"
    pkg("source", "remove", "bravo")
    assert len(json.loads(pkg("list", "--all-versions"))) == 2 and load(origin)["source"] == "bravo"
    print("PASS: selective clean, protected apps, rollback slot, inbox, user data and removed source receipt")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("root", type=Path)
    with tempfile.TemporaryDirectory() as tmp:
        test(parser.parse_args().root.resolve(), Path(tmp))
