#!/usr/bin/env python3
"""Test factory defaults, a loopback GitHub release and truly disconnected installs."""
import argparse
import hashlib
import json
import os
import shutil
import ssl
import subprocess
import sys
import tempfile
import threading
from functools import partial
from http.server import SimpleHTTPRequestHandler, ThreadingHTTPServer
from pathlib import Path

TOOLS = Path(__file__).resolve().parents[2] / "tools"
sys.path.insert(0, str(TOOLS))
from pgs_pkg import deployment
from pgs_pkg.formats import openssl, sha256
from pgs_pkg.sources import fingerprint, github_assets, official


def test(root, tmp):
    target = tmp / "device"
    inbox = target / "userdata/pgs/inbox"
    inbox.mkdir(parents=True)
    cert = tmp / "server.pem"
    key = tmp / "lab.key"
    openssl("genpkey", "-algorithm", "Ed25519", "-out", key)
    openssl("req", "-x509", "-nodes", "-newkey", "rsa:2048", "-keyout", tmp / "server.key",
            "-out", cert, "-subj", "/CN=localhost", "-addext", "subjectAltName=DNS:localhost", "-days", "1")
    env = dict(os.environ, NO_PROXY="localhost", no_proxy="localhost", SSL_CERT_FILE=str(cert))

    shim = tmp / "client.py"
    def pkg(*args, good=True, device=target):
        cmd = [sys.executable, shim] if shim.exists() else [TOOLS / "pgs-pkg"]
        proc = subprocess.run([*cmd, "--root", device, *args], capture_output=True, text=True,
                              env=env, timeout=15)
        assert (proc.returncode == 0) == good, (args, proc.stdout, proc.stderr)
        assert "Traceback" not in proc.stderr, proc.stderr
        return proc.stdout

    assert pkg("source", "list").strip() == f"official enabled 200 {official()['url']}"
    pkg("source", "disable", "official")
    pkg("source", "remove", "official", good=False)
    assert github_assets("group/app.git") == "https://github.com/group/app/releases/latest/download/"
    assert github_assets("https://github.com/org/project/", "v1") == (
        "https://github.com/org/project/releases/download/v1/")
    for invalid in ("http://github.com/group/project", "https://login:token@github.com/group/project",
                    "group/../project", "only-group", "group/project?token=abc", "https://other.com/org/project"):
        pkg("source", "inspect-github", invalid, good=False)

    feed = tmp / "feed"
    feed.mkdir()
    release = feed / "group/project/releases/download/v1"
    release.parent.mkdir(parents=True)
    context = ssl.SSLContext(ssl.PROTOCOL_TLS_SERVER)
    context.load_cert_chain(cert, tmp / "server.key")

    interrupted, resumed = set(), set()

    class Handler(SimpleHTTPRequestHandler):
        def do_GET(self):
            self.path = self.path.replace("/group/moved/", "/group/project/")
            if "/latest/download/" in self.path:
                self.send_response(302)
                self.send_header("Location", self.path.replace("/latest/download/", "/download/v1/"))
                self.end_headers()
            elif self.path.endswith((".pgsapp", ".pgslib")):
                data = Path(self.translate_path(self.path)).read_bytes()
                tag = '"' + hashlib.sha256(data).hexdigest() + '"'
                offset = len(data) // 2
                if self.path not in interrupted:
                    interrupted.add(self.path)
                    self.send_response(200)
                    self.send_header("Content-Length", str(len(data)))
                    data = data[:offset]
                    self.close_connection = True
                else:
                    assert self.headers.get("Range") == f"bytes={offset}-"
                    assert self.headers.get("If-Range") == tag
                    resumed.add(self.path)
                    self.send_response(206)
                    self.send_header("Content-Range", f"bytes {offset}-{len(data)-1}/{len(data)}")
                    data = data[offset:]
                    self.send_header("Content-Length", str(len(data)))
                self.send_header("ETag", tag)
                self.end_headers()
                self.wfile.write(data)
            else:
                super().do_GET()

        def log_message(self, *args):
            pass

    with ThreadingHTTPServer(("127.0.0.1", 0), partial(Handler, directory=feed)) as server:
        server.socket = context.wrap_socket(server.socket, server_side=True)
        threading.Thread(target=server.serve_forever, daemon=True).start()
        repo = "https://github.com/group/project.git"
        # Only this test process remaps GitHub traffic to the TLS fixture.
        shim = tmp / "client.py"
        shim.write_text(f"""import sys, runpy
sys.path.insert(0, {str(TOOLS)!r})
import pgs_pkg.client as client
https = client.https
def local_https(url):
    approved = https(url).replace("https://github.com/", "https://localhost:{server.server_port}/")
    assert approved.startswith("https://localhost:{server.server_port}/")
    return approved
client.https = local_https
runpy.run_path({str(TOOLS/'pgs-pkg')!r}, run_name="__main__")
""")
        subprocess.run([sys.executable, TOOLS / "pgs_pack.py", "--root", root, "--app", "setting",
                        "--source", "lab", "--repo", repo, "--tag", "v1", "--key", key,
                        "--out", release, "--revision", "1"], check=True)
        preview = json.loads(pkg("source", "inspect-github", "--ui", "--", repo))
        assert preview["id"] == "lab" and preview["count"] == 1
        assert preview["fingerprint"] == fingerprint((release / "lab.pub").read_text())
        assert "lab enabled" not in pkg("source", "list")
        pkg("source", "add-github", repo, "--fingerprint", "0" * 64, good=False)
        pkg("source", "add-github", "--id", "other", "--fingerprint", preview["fingerprint"], "--", repo, good=False)
        pkg("source", "add-github", "--id", "lab", "--fingerprint", preview["fingerprint"], "--", repo)
        pkg("source", "add-github", repo, "--key", release / "lab.pub", good=False)
        assert github_assets(repo) + "index.json" in pkg("source", "list")
        pkg("source", "rename", "lab", "My source")
        pkg("source", "add-github", "--replace", "lab", "--fingerprint", "0" * 64,
            "group/moved", good=False)
        assert github_assets(repo) + "index.json" in pkg("source", "list")
        pkg("source", "inspect-github", "--replace", "lab", "group/moved")
        pkg("source", "add-github", "--replace", "lab", "--fingerprint",
            preview["fingerprint"], "group/moved")
        sources = pkg("source", "list")
        assert github_assets("group/moved") + "index.json" in sources and "My source" in sources
        pkg("refresh")
        assert json.loads(pkg("list"))[0]["source"] == "lab"
        # Use a separate root so the offline missing-library case stays uncached.
        download = shutil.copytree(target, tmp / "download")
        assert "Verified" in pkg("download", "setting", "--source", "lab", device=download)
        assert resumed == interrupted and len(resumed) == 2
        assert not (download / "usr/lib/pgs/apps/setting").exists()
        print("PASS: interrupted HTTPS application and runtime downloads resumed without installing")
        server.shutdown()

    print("PASS: factory GitHub, GitHub URL, HTTPS redirects, explicit trust, duplicate rejection")
    archive = next(release.glob("*.pgsapp"))
    file = inbox / "My App.pgsapp"
    shutil.copyfile(archive, file)
    (inbox / "link.pgsapp").symlink_to(file)
    assert json.loads(pkg("scan-local"))[0]["status"] == "missing_runtime"
    pkg("install-local", file, good=False)
    lib = next(release.glob("*.pgslib"))
    shutil.copy(lib, inbox)
    good = file.read_bytes()
    desc = json.loads(pkg("scan-local"))
    assert len(desc) == 1 and desc[0]["status"] == "ready"
    assert desc[0]["sha256"] == hashlib.sha256(good).hexdigest()
    pkg("install-local", "--inbox", "../escape.pgsapp", good=False)
    pkg("install-local", "--expect", "0" * 64, file, good=False)
    pkg("source", "disable", "lab")
    pkg("install", file, good=False)
    pkg("source", "enable", "lab")
    file.write_bytes(good[:100] + bytes([good[100] ^ 1]) + good[101:])
    assert json.loads(pkg("scan-local"))[0]["status"] == "invalid"
    pkg("install-local", file, good=False)
    file.write_bytes(good)
    installed = target / "usr/lib/pgs/apps/setting"
    assert not installed.exists()
    pkg("install-local", file, good=False)
    pkg("install-local", "--inbox", "--allow-unofficial", "--expect", desc[0]["sha256"], "--", file.name)
    receipt = installed / ".pgs-origin.json"
    assert json.loads(receipt.read_text())["publisher"] == preview["fingerprint"]
    assert sha256(installed / "pgs_setting") == sha256(root / "usr/lib/pgs/apps/setting/pgs_setting")
    assert json.loads(pkg("scan-local"))[0]["status"] == "not_newer"
    pkg("install", file, good=False)
    print("PASS: offline signed app and library, missing dependencies, tamper, source disable, digest pin and replay")

    # No feed or index in this directory. Reuse the installed shared library.
    config = target / "userdata/pgs/apps/setting/config.json"
    config.parent.mkdir(parents=True)
    config.write_text('{"keep":1}')
    pkg("source", "remove", "lab")
    shutil.copytree(installed, tmp / "next/usr/lib/pgs/apps/setting")
    info = tmp / "next/usr/lib/pgs/apps/setting/info.json"
    manifest = json.loads(info.read_text())
    initial = manifest["version"]
    manifest["version"] = "0.2.0"
    info.write_text(json.dumps(manifest))
    subprocess.run([sys.executable, TOOLS / "pgs_pack.py", "--root", tmp / "next", "--runtime-root", root,
                    "--app", "setting", "--source", "lab", "--key", key, "--out", tmp / "upgrade"], check=True)
    newer = tmp / "update.pgsapp"
    shutil.copy(next((tmp / "upgrade").glob("*.pgsapp")), newer)
    pkg("install", newer, "--key", TOOLS / "pgs_pkg/official.pub", good=False)
    outcome = pkg("install", newer, "--key", release / "lab.pub", "--allow-unofficial")
    if initial.endswith("-dev"):
        # A development fixture must stay active until an explicit restore.
        assert "Saved release backup" in outcome
        assert json.loads((installed / "info.json").read_text())["version"] == initial
        plan = deployment.execute(target, dict(action="plan", pick="restore:setting"))
        assert plan["current"] == initial and plan["version"] == "0.2.0"
        restored = deployment.execute(target, dict(action="apply", pick=plan["pick"], token=plan["token"],
                                                   accept=plan["risks"]))
        assert restored["verified"] == "restored"
    else:
        assert "Installed" in outcome
    assert json.loads((installed / "info.json").read_text())["version"] == "0.2.0"
    assert json.loads(receipt.read_text())["publisher"] == preview["fingerprint"]
    pkg("rollback", "setting")
    assert json.loads(receipt.read_text())["publisher"] == preview["fingerprint"]
    assert config.read_text() == '{"keep":1}'
    assert json.loads((installed / "info.json").read_text())["version"] == initial
    print("PASS: single-file upgrade using explicit key, existing runtime, rollback and user data")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("root", type=Path)
    with tempfile.TemporaryDirectory() as folder:
        test(parser.parse_args().root.resolve(), Path(folder))
