#!/usr/bin/env python3
"""Real staged ARM payloads, private device root and a loopback-only HTTPS release feed."""
import argparse
from functools import partial
from http.server import SimpleHTTPRequestHandler, ThreadingHTTPServer
import json
import os
from pathlib import Path
import shutil
import ssl
import subprocess
import sys
import tempfile
import threading

TOOLS = Path(__file__).resolve().parents[2]/"tools"
sys.path.insert(0, str(TOOLS))
from pgs_publish import prepare
from pgs_pkg.formats import load, openssl


def exercise(stage, app, tmp):
    repo = "sample/escreen-"+app
    device = tmp/"device"
    installed = device/"usr/lib/pgs/apps"/app
    installed.parent.mkdir(parents=True)
    feed = tmp/"www"/repo/"releases"
    latest = feed/"latest/download"
    latest.mkdir(parents=True)
    key = tmp/"personal.key"
    openssl("genpkey","-algorithm","Ed25519","-out",key)
    cert = tmp/"server.crt"
    openssl("req","-x509","-nodes","-newkey","rsa:2048","-keyout",tmp/"server.key",
            "-out",cert,"-subj","/CN=localhost","-addext","subjectAltName=DNS:localhost","-days","1")
    context = ssl.SSLContext(ssl.PROTOCOL_TLS_SERVER)
    context.load_cert_chain(cert,tmp/"server.key")

    class Handler(SimpleHTTPRequestHandler):
        def log_message(self, *args):
            pass

    server = ThreadingHTTPServer(("127.0.0.1",0),partial(Handler,directory=str(tmp/"www")))
    server.socket = context.wrap_socket(server.socket,server_side=True)
    threading.Thread(target=server.serve_forever,daemon=True).start()
    shim = tmp/"fixture.py"
    shim.write_text(f'''import sys, runpy
sys.path.insert(0,{str(TOOLS)!r})
from pgs_pkg import client
# Remap only the final validated URL. Exercise the real range/timeout logic.
https=client.https
def local(url):
    address=https(url).replace("https://github.com/", "https://localhost:{server.server_port}/", 1)
    assert address.startswith("https://localhost:{server.server_port}/{repo}/")
    return address
client.https=local
runpy.run_path({str(TOOLS/"pgs-pkg")!r},run_name="__main__")
''')
    def pkg(*args, ok=True):
        proc = subprocess.run([sys.executable,"-I","-B",shim,"--root",device,*args],capture_output=True,
                              text=True,timeout=40,env=dict(PATH=os.defpath,HOME=str(tmp),
                                  SSL_CERT_FILE=str(cert),NO_PROXY="localhost"))
        assert (proc.returncode==0)==ok and "Traceback" not in proc.stderr, (args,proc.stderr)
        return proc.stdout

    copy = tmp/"stage/usr/lib/pgs"
    shutil.copytree(stage/"usr/lib/pgs/apps"/app,copy/"apps"/app)
    shutil.copytree(stage/"usr/lib/pgs/libs",copy/"libs")
    manifest = copy/"apps"/app/"info.json"
    info = load(manifest)
    info["version"] = "1.0.0"
    manifest.write_text(json.dumps(info))
    one,two = feed/"download/v1.0.0",feed/"download/v1.0.1"
    try:
        first = prepare(tmp/"stage",app,key,one,repo)
        shutil.copytree(one,latest,dirs_exist_ok=True)
        pkg("source","disable","official")
        probe = json.loads(pkg("source","inspect-github","--ui","--",repo))
        assert probe["fingerprint"] == first["fingerprint"]
        pkg("source","add-github",repo,"--fingerprint","0"*64,ok=False)
        pkg("source","add-github",repo,"--fingerprint",first["fingerprint"])
        pkg("install",app,"--allow-unofficial")
        assert load(installed/"info.json")["version"]=="1.0.0"
        info["version"]="1.0.1"
        manifest.write_text(json.dumps(info))
        second = prepare(tmp/"stage",app,key,two,repo,one/"index.json")
        assert second["source"]==first["source"]
        shutil.copytree(two,latest,dirs_exist_ok=True)
        pkg("refresh")
        assert json.loads(pkg("list","--updates"))[0]["available"]=="1.0.1"
        pkg("download",app)
    finally:
        server.shutdown()
        server.server_close()
    pkg("upgrade",app,"--offline","--allow-unofficial")
    assert load(installed/"info.json")["version"]=="1.0.1"
    pkg("clean")
    pkg("rollback",app)
    assert load(installed/"info.json")["version"]=="1.0.0"
    print("PASS: HTTPS source fingerprint, install, update, offline confirmation and rollback:",app)


if __name__=="__main__":
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument("stage",type=Path)
    parser.add_argument("app")
    args=parser.parse_args()
    with tempfile.TemporaryDirectory() as folder:
        exercise(args.stage.resolve(),args.app,Path(folder))
