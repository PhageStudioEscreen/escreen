"""Maintainer review and offline generation of Setting's developer badges. Not a trust store."""
import argparse
import base64
import hashlib
import json
import os
from pathlib import Path
import re
import subprocess
import tempfile
from urllib.request import Request, urlopen

from pgs_pkg import formats
from pgs_pkg.sources import OFFICIAL_PUBLISHER, OFFICIAL_REPO, official

REGISTRY = Path(__file__).resolve().parents[1]/"developers/registry.json"
PREFIX = bytes.fromhex("302a300506032b6570032100")
FORMAT = "escreen.developer-application.v1"
TIERS = ("certified", "official")
HEADER = "EScreen 开发者认证申请\n\n~~~json\n"
need = formats.require


def account(row):
    need(isinstance(row.get("login"), str) and re.fullmatch("[A-Za-z0-9][A-Za-z0-9-]{0,38}", row["login"])
         and isinstance(row.get("github_id"), str) and re.fullmatch("[1-9][0-9]{0,19}", row["github_id"]),
         "invalid GitHub identity")


def verify(application):
    need(isinstance(application, dict) and set(application) == {
        "format", "login", "github_id", "public_key", "fingerprint", "signature"
    } and application["format"] == FORMAT, "invalid application")
    account(application)
    der = base64.b64decode(application["public_key"], validate=True)
    need(len(der) == len(PREFIX)+32 and der.startswith(PREFIX)
         and base64.b64encode(der).decode() == application["public_key"]
         and hashlib.sha256(der).hexdigest() == application["fingerprint"], "invalid Ed25519 public key")
    pem = "-----BEGIN PUBLIC KEY-----\n"+application["public_key"]+"\n-----END PUBLIC KEY-----\n"
    formats.verify(application, pem)


def review(issue, number):
    author = issue["user"]
    need("pull_request" not in issue and issue["number"] == number and number > 0 and author["type"] == "User"
         and type(author["id"]) is int and issue["repository_url"] == f"https://api.github.com/repos/{OFFICIAL_REPO}",
         "not a developer issue in the official repository")
    body = issue["body"].replace("\r\n", "\n").strip()
    need(body.startswith(HEADER) and body.endswith("\n~~~") and len(body) <= 4096, "invalid application body")
    application = formats.parse(body[len(HEADER):-4].encode())
    verify(application)
    need(application["login"] == author["login"] and application["github_id"] == str(author["id"]),
         "GitHub issue author does not match signed application")
    return application


def entries(registry, *, pending=None):
    need(set(registry) == {"format", "release", "developers"} and registry["format"] == "escreen.developers.v1"
         and isinstance(registry["developers"], list), "invalid registry")
    release = registry["release"]
    account(release)
    need(release == dict(login=OFFICIAL_PUBLISHER, github_id="57124987"), "unexpected official publisher")
    der = base64.b64decode("".join(official()["public_key"].splitlines()[1:-1]),validate=True)
    need(der.startswith(PREFIX) and len(der)==len(PREFIX)+32, "invalid firmware public key")
    root = dict(release, fingerprint=hashlib.sha256(der).hexdigest(),public_key=base64.b64encode(der).decode())
    rows = [("official",root)]
    keys, issues = {root["fingerprint"]}, set()
    logins, ids = {release["login"].lower():release["github_id"]}, {release["github_id"]:release["login"]}
    def validate(item):
        need(type(item["issue"]) is int and item["issue"]>0, "invalid issue number")
        data = item["application"]
        verify(data)
        uid, login = data["github_id"], data["login"]
        need(data["fingerprint"] not in keys and item["issue"] not in issues, "duplicate issue or public key")
        need(logins.setdefault(login.lower(),uid)==uid and ids.setdefault(uid,login)==login, "conflicting GitHub identity")
        keys.add(data["fingerprint"])
        issues.add(item["issue"])

    for item in registry["developers"]:
        need(set(item)=={"tier","issue","application"} and item["tier"] in TIERS, "invalid approval")
        validate(item)
        rows.append((item["tier"],item["application"]))
    if pending is not None:
        need(set(pending)=={"issue","application"}, "an applicant cannot choose a tier")
        validate(pending)
    return rows


def approved(directory, number, data, tier):
    result = dict(directory, developers=[*directory["developers"],
                                         dict(issue=number, tier=tier, application=data)])
    entries(result)
    return result


def render(rows):
    # All interpolated values have a strict ASCII alphabet; no user-supplied C strings.
    lines = ['#include "backend/developers.h"', 'const developer_t developer_registry[] = {']
    for tier, row in rows:
        login = row["login"]
        badge = "官方开发者" if tier=="official" else "认证开发者"
        lines.append(f'    {{"{row["fingerprint"]}", "{row["public_key"]}", "{badge} @{login}"}},')
    return "\n".join([*lines, "    {0}", "};", ""])


def fetch(number):
    need(number > 0,"invalid issue number")
    url = f"https://api.github.com/repos/{OFFICIAL_REPO}/issues/{number}"
    with urlopen(Request(url,headers={"User-Agent":"EScreen-developer-review"}),timeout=10) as reply:
        need(reply.url==url, "unexpected redirect")
        return review(formats.parse(reply.read(262145)), number)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    operations = parser.add_subparsers(dest="operation",required=True)
    operations.add_parser("check")
    operations.add_parser("render")
    operations.add_parser("review").add_argument("issue",type=int)
    add = operations.add_parser("approve")
    add.add_argument("issue",type=int)
    add.add_argument("--tier",choices=TIERS,required=True)
    add.add_argument("--fingerprint",required=True)
    args = parser.parse_args()
    original = REGISTRY.read_bytes()
    registry = formats.parse(original)
    rows = entries(registry)
    if args.operation=="check":
        need(not any((REGISTRY.parent/"pending").glob("*.json")),
             "unclassified application: a maintainer must choose the tier before merging")
        print(f"Verified {len(rows)} public keys")
    elif args.operation=="render":
        print(render(rows),end="")
    else:
        data = fetch(args.issue)
        print(f'@{data["login"]} (ID {data["github_id"]}) SHA-256 {data["fingerprint"]}')
        if args.operation=="approve":
            need(args.fingerprint == data["fingerprint"], "application changed; review again")
            registry = approved(registry,args.issue,data,args.tier)
            with tempfile.TemporaryDirectory(dir=REGISTRY.parent) as folder:
                staged = Path(folder)/"registry.json"
                staged.write_text(json.dumps(registry,indent=2)+"\n",encoding="utf8")
                need(not REGISTRY.is_symlink() and REGISTRY.read_bytes()==original,"registry changed; review again")
                os.replace(staged,REGISTRY)
            print("Updated local registry only. Review the diff before submitting a PR.")


if __name__=="__main__":
    try:
        main()
    except (OSError, ValueError, TypeError, AttributeError, KeyError, subprocess.SubprocessError) as exc:
        raise SystemExit(f"Registry validation failed: {exc}") from None
