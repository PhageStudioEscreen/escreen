#!/usr/bin/env python3
"""Injected CLI responses which cannot be requested from a healthy device."""
import json
import os
from pathlib import Path
import shutil
import subprocess
import sys
import tempfile
import time

VERSION = "0.9.0-dev"
ID = "example"
PICK = "uninstall:" + ID
RISKS = ["unofficial", "remove_system", "exit_app"]
TOKEN = "1" * 64
DIGEST = "a" * 64


def command(root, mode, args):
    assert root == Path(__file__).parent and root.name.startswith("setting-ui-")
    cache = root / "userdata/pgs/cache"
    if args[0] == "refresh":
        sys.exit("timed out" if mode == "timeout" else "insufficient cache space")
    if args[0] == "scan-local":
        return
    if args[0] == "source":
        assert mode == "source"
        if args[1] == "inspect-github":
            (cache / "github.json").write_text(json.dumps(dict(id="lab", fingerprint=DIGEST)))
        else:
            assert args[1:] == ["add-github", "--id", "lab", "--fingerprint", DIGEST, "--", "lab/demo"]
            (root / "confirmed").touch()
        return
    assert args == ["deploy"]
    if mode == "old":
        sys.exit(2)
    request = json.load(sys.stdin)
    action = request["action"]
    with (root / "calls").open("a") as log:
        print(action, file=log)
    app = "setting" if mode == "self" else ID
    live = root / "usr/lib/pgs/apps" / app
    if action == "inventory":
        if mode == "cancel":
            time.sleep(2)
        if mode == "busy":
            print(json.dumps(dict(v=1, ok=False, code="DEVICE_BUSY")))
            sys.exit(2)
        row = dict(app=app, version=VERSION, source="lab", system=True,
                   pick="launch:" + app, uninstall="uninstall:" + app)
        result = dict(items=[row] if live.exists() or mode == "ghost" else [], skipped=0, installed_complete=True)
    elif action == "list":
        result = dict(items=[], skipped=0, installed_complete=True)
    elif action == "plan":
        assert request == dict(action="plan", pick=PICK)
        result = dict(pick=PICK, app=ID, source="lab", version=VERSION, current=VERSION, risks=RISKS,
                      sha256=DIGEST, required=0, install_runtime=False, token=TOKEN,
                      core="libpgs_core_0123456789abcdef.so.0.1.1")
    else:
        assert request == dict(action="apply", pick=PICK, token=TOKEN, accept=RISKS)
        if mode in ("stale", "unknown"):
            print(json.dumps(dict(v=1, ok=False, code="PLAN_CHANGED" if mode == "stale" else "RESULT_UNKNOWN")))
            sys.exit(2)
        live.rename(root / "removed")
        if mode == "lost":
            sys.exit(1)  # state changed, no receipt
        result = dict(version=VERSION, verified="installed" if mode == "wrong" else "removed", token=TOKEN)
    print(json.dumps(dict(v=1, ok=True, result=result)))


def run(driver, root, mode):
    share = root / "usr/lib/pgs"
    cache = root / "userdata/pgs/cache"
    cache.mkdir(parents=True)
    app = "setting" if mode == "self" else ID
    live = share / "apps" / app
    live.mkdir(parents=True)
    info = dict(id=app, name={"en": app}, version=VERSION, package=f"com.pgsapp.{app}.service",
                paths=dict(executable="pgs_" + app, config="config.json", defaults="resources/defaults.json"))
    (live / "info.json").write_text(json.dumps(info))
    (live / ("pgs_" + app)).touch(mode=0o755)
    if mode == "old":
        offer = dict(id=app, installed=VERSION, version="0.1.3", file="app.pgsapp", name=app, size=1, bytes=1,
                     source="official", sha256=DIGEST, current=False, status="ready", older=True)
        (cache / "updates.json").write_text(json.dumps(dict(offers=[offer])))
        (cache / "local.json").write_text(json.dumps(dict(packages=[offer])))
    tool = root / "fixture"
    shutil.copyfile(__file__, tool)
    tool.chmod(0o700)
    env = dict(os.environ, HOME=str(root), PGS_PKG_ROOT=str(root), PGS_PKG_BIN=str(tool), PGS_SHARE_DIR=str(share),
               PGS_DATA_DIR=str(cache.parent), FIXTURE=mode)
    subprocess.run([driver, mode], env=env, timeout=15, check=True)
    if mode == "source":
        assert (root / "confirmed").exists()
    calls = root / "calls"
    actions = calls.read_text().splitlines() if calls.exists() else []
    if mode in {"removed", "stale", "unknown", "wrong", "lost", "ghost"}:
        assert actions == ["inventory", "list", "plan", "plan", "apply", "inventory"], actions
    else:
        assert "apply" not in actions and live.exists()


if __name__ == "__main__":
    if sys.argv[1] == "--root":
        command(Path(sys.argv[2]), os.environ["FIXTURE"], sys.argv[3:])
    else:
        for scenario in ("old", "busy", "self", "cancel", "source", "timeout", "space",
                         "removed", "stale", "unknown", "wrong", "lost", "ghost"):
            with tempfile.TemporaryDirectory(prefix="setting-ui-") as folder:
                run(sys.argv[1], Path(folder), scenario)
