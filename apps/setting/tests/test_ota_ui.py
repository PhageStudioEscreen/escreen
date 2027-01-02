"""Drive the real Setting controller and worker; no host or board update command."""

import json
import os
from pathlib import Path
import subprocess
import sys
import tempfile


def fixture():
    calls = Path(os.environ["OTA_CALLS"])
    ops = calls.read_text().splitlines() if calls.exists() else []
    req = json.load(sys.stdin)
    op = req["op"]
    token = "a" * 64
    if op == "install":
        assert req == {"op": "install", "token": token, "confirm": "0.9.3"}
    elif op == "release":
        assert req == {"op": "release", "token": "b" * 64}
    else:
        assert req == ({"op": op, "token": token} if op == "download" else {"op": op})
    row = dict(version="0.9.3", total=1024, notes="安全与稳定性改进", token=token)
    low = dict(missing_mib=1244, required_mib=1664, free_mib=420, reclaim_mib=1593,
               cleanup_token="b" * 64, previous_version="0.9.1")
    script = [
        ("status", dict(phase="idle")),
        ("check", dict(phase="available", **row, **low)),
        ("check", dict(phase="verified", done=1024, installable=True, **row, **low)),
        ("release", dict(phase="idle", cleaned=True)),
        ("check", dict(phase="available", **row)),
        ("download", dict(phase="checking")),
        ("status", dict(phase="downloading", part="boot", done=512, speed=128, **row)),
        ("status", dict(phase="verified", done=1024, installable=True, **row)),
        ("install", dict(phase="error", code="BAD_SIGNATURE")),
        ("check", dict(phase="verified", done=512, **row)),
    ]
    action, result = script[len(ops)]
    assert action == op
    with calls.open("a") as f:
        print(op, file=f)
    print(json.dumps(dict(ok=True, result=dict(result, current="0.9.2"))))


if __name__ == "__main__":
    if sys.argv[1] == "request":
        fixture()
    else:
        with tempfile.TemporaryDirectory() as tmp:
            tool = Path(tmp) / "service"
            calls = Path(tmp) / "calls"
            tool.write_text(f"#!{sys.executable} -IB\n" + Path(__file__).read_text())
            tool.chmod(0o700)
            subprocess.run(
                [sys.argv[1]],
                env=dict(os.environ, PGS_OTA_TEST_TOOL=str(tool), OTA_CALLS=str(calls)),
                check=True,
            )
            assert len(calls.read_text().splitlines()) == 10
