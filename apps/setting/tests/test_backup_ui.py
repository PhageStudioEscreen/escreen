"""Run the menu against an isolated SDK service or a deterministic protocol fixture."""
from pathlib import Path
import json
import os
import subprocess
import sys
import tempfile


def fixture(home, driver):
    cfg = home/"settings"
    tool = home/"backup-tool"
    tool.write_text(f"#!{sys.executable} -IB\n" + Path(__file__).read_text())
    tool.chmod(0o700)
    env = dict(os.environ, PGS_DATA_DIR=str(home/"app-data"), PGS_BACKUP_TEST_TOOL=str(tool),
               BACKUP_FIXTURE=str(home))
    env.pop("PGS_PKG_ROOT", None)
    env.pop("BACKUP_BAD_REPLY",None)
    env.pop("CHECK_TRUST",None)
    if not env.get("ESCREEN_TEST_HISTORY"):
        env["BACKUP_BAD_REPLY"] = "1"
    for folder in ("system", "apps", "backups", "cache"):
        (home/"userdata/pgs"/folder).mkdir(mode=0o700, parents=True)
    (home/"userdata/pgs").chmod(0o700)
    (home/"userdata").chmod(0o700)
    (home/"run").mkdir()
    (home/"etc").mkdir()
    (home/"etc/wpa_supplicant.conf").write_text("test network")
    (home/"userdata/pgs/system/settings.json").write_text('{"schema_version":1,"revision":1}')
    cfg.write_text(json.dumps(dict(rows=[],restore={},schedule=dict(enabled=False,minute=0,keep=3,days=list(range(7)),
                                                                 token="f"*64,next=""))))
    subprocess.run([driver], env=env, timeout=25, check=True)
    calls = (home/"calls").read_text().splitlines()
    assert calls.count("create") == (2 if env.get("BACKUP_BAD_REPLY") else 1)
    for action in ("configure","delete","cancel","queue"):
        assert calls.count(action)==1, calls


def request(home):
    payload = json.loads(sys.stdin.buffer.readline(4097))
    op = payload["op"]
    with (home/"calls").open("a") as log:
        print(op, file=log)
    if os.getenv("ESCREEN_TEST_HISTORY"):
        sys.path.insert(0, os.environ["ESCREEN_TEST_HISTORY"])
        from service import run
        answer = run(home, "7"*32, payload)
        if op=="create":
            (home/"userdata/pgs/system/settings.json").write_text('{"schema_version":1,"revision":2}')
        return answer
    cfg=home/"settings"
    state=json.loads(cfg.read_bytes())
    ident="000000000001-"+"a"*16
    if os.getenv("CHECK_TRUST"):
        if op=="verify":
            return dict(id=ident,items=[dict(key="sources",size=56)])
        if op=="preview":
            grants=[dict(id="lab"+str(i), fingerprint=k*64,enabled=True,allow_new=False,apps=["timer"],systems=[])
                    for i,k in enumerate(("a","b"))]
            if os.environ["CHECK_TRUST"]=="broken":
                grants[-1]["fingerprint"]="short"
            return dict(token="1"*64,key="sources",same=False,replace=False,trust=grants)
    if op=="list":
        return dict(state,format=1,more=False,invalid=[],groups=["system","wifi"],free=10000000)
    if op=="create":
        assert payload["groups"]==["system"]
        answer=dict(id=ident,name="",kind="manual",protected=False,bytes=40,created=1)
        state["rows"]=[answer]
        if (home/"calls").read_text().splitlines().count("create")==2:
            answer={"unconfirmed": True}
    elif op=="configure":
        assert payload["token"]=="f"*64 and payload["days"]==list(range(1,7))
        state["schedule"].update(payload)
        answer=dict(status="saved")
    else:
        assert payload["id"]==ident
        if op=="protect":
            state["rows"][0]["protected"]=payload["value"]
            answer=state["rows"][0]
        elif op=="verify":
            return dict(id=ident,items=[dict(key="system",size=65)])
        elif op=="preview":
            return dict(token="e"*64,key="system",same=False,replace=True,trust=[])
        elif op=="queue":
            assert payload["token"]=="e"*64 and payload["confirm"]=="system"
            state["restore"]=dict(status="queued",id=ident)
            answer=dict(status="queued")
        elif op=="cancel":
            state["restore"]=dict(status="cancelled",id=ident)
            answer=dict(status="cancelled")
        else:
            assert op=="delete" and payload["confirm"]==ident
            state["rows"]=[]
            answer=dict(status="deleted")
    cfg.write_text(json.dumps(state))
    return answer


if __name__ == "__main__":
    os.umask(0o077)
    if sys.argv[1]=="request":
        print(json.dumps(dict(ok=True,result=request(Path(os.environ["BACKUP_FIXTURE"])))))
    else:
        with tempfile.TemporaryDirectory() as temp:
            fixture(Path(temp),sys.argv[1])
