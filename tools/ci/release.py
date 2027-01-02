"""Package a clean CI tree. This script does not publish anything."""
import argparse
import os
from pathlib import Path
import subprocess
import sys
import tempfile

TOOLS = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(TOOLS))
from pgs_pkg.formats import check_index, load, openssl, require, sha256, verify
from pgs_pkg.local import read_package
from release_manifest import selection, check_stage
from pgs_pkg.sources import OFFICIAL_REPO, github_assets, official


def validate(root, out, source, tag, public):
    index = load(out / "index.json")
    verify(index, public)
    check_index(index, source)
    require((out / f"{source}.pub").read_text() == public, "wrong release public key")
    installed = {p.name for p in (root / "usr/lib/pgs/apps").iterdir()}
    require(installed == {app["manifest"]["id"] for app in index["apps"]}, "incomplete catalog")
    needed = {a["manifest"]["dependencies"]["pgs_core"]["soname"] for a in index["apps"]}
    libs = [lib for lib in index["libraries"] if lib["soname"] in needed]
    expected = {"index.json", f"{source}.pub"}
    for item in index["apps"] + libs:
        asset = item["asset"]
        file = out / asset["file"]
        expected.add(file.name)
        require(asset["url"] == github_assets(OFFICIAL_REPO, tag) + file.name, "unexpected release URL")
        require(file.stat().st_size == asset["bytes"] and sha256(file) == asset["sha256"], file.name)
        if "manifest" in item:
            record, _, _ = read_package(file)
            verify(record, public)
            require(record["manifest"] == item["manifest"] and record["source"] == source, file.name)
    require({p.name for p in out.iterdir()} == expected, "unexpected release files")
    (out / "SHA256SUMS").write_text("".join(f"{sha256(out / name)}  {name}\n" for name in sorted(expected)))
    return index, libs


def notes(index, libs, tag, previous):
    def git(*args):
        return subprocess.check_output(["git", *args], text=True).strip()

    url = f"https://github.com/{OFFICIAL_REPO}"
    base = github_assets(OFFICIAL_REPO, tag)
    lines = [f"**{index['target']}** · Apps: {len(index['apps'])} · Libraries: {len(libs)} · "
             f"commit `{git('rev-parse', '--short', 'HEAD')}`", "",
             "| Package | Version | Download |", "| --- | --- | ---: |"]
    for item in index["apps"] + libs:
        meta = item.get("manifest", item)
        name = meta.get("soname", meta["id"])
        asset = item["asset"]
        lines.append(f"| `{name}` | {meta['version']} | [{asset['bytes'] / 1024:.1f} KiB]({asset['url']}) |")
    lines += ["", f"[Signed index]({base}index.json) · [SHA256SUMS]({base}SHA256SUMS) · "
              f"[Installation]({url}/blob/{tag}/docs/packages.md)", "", "### Recent commits", ""]
    revision = f"refs/tags/{previous}..HEAD" if previous else "HEAD"
    commits = git("log", "--format=%h %s", "-50" if previous else "-20", revision, "--")
    # Indent commit subjects as code, not executable shell or Markdown mentions.
    lines += ["    " + line for line in commits.splitlines()]
    if previous:
        lines += ["", f"[Full diff]({url}/compare/{previous}...{tag})"]
    return "\n".join(lines) + "\n"


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("root", type=Path)
    parser.add_argument("out", type=Path)
    parser.add_argument("--tag", required=True)
    parser.add_argument("--previous-tag")
    parser.add_argument("--previous", type=Path)
    parser.add_argument("--compare", type=Path, help="previous official release directory (rehearsal only)")
    parser.add_argument("--official", action="store_true")
    args = parser.parse_args()
    if args.compare and (args.official or args.previous):
        parser.error("--compare is for disposable rehearsals only")
    # The signing runner independently rechecks the uploaded build artifact.
    check_stage(args.root, selection())
    source = "official" if args.official else "preview"
    with tempfile.TemporaryDirectory() as tmp:
        key = Path(tmp) / "sign.key"
        if args.official:
            secret = os.environ.pop("PGS_OFFICIAL_PRIVATE_KEY", "")
            require(secret, "release environment has no PGS_OFFICIAL_PRIVATE_KEY")
            key.write_text(secret.strip() + "\n")
            public = official()["public_key"]
        else:
            openssl("genpkey", "-algorithm", "Ed25519", "-out", key)
            public = openssl("pkey", "-in", key, "-pubout").decode()
        cmd = [sys.executable, TOOLS / "pgs_pack.py", "--full", "--root", args.root, "--out", args.out,
               "--source", source, "--repo", OFFICIAL_REPO, "--tag", args.tag, "--key", key]
        if args.previous:
            cmd.extend(["--previous", args.previous])
        subprocess.run(cmd, check=True)
    index, libs = validate(args.root, args.out, source, args.tag, public)
    body = notes(index, libs, args.tag, args.previous_tag)
    if args.compare:
        from rehearsal import compare
        changes = compare(args.compare, args.out, public)
        report = "Verified against signed official release: " + (", ".join(changes) or "no changes")
        print(report)
        body = report + "\n\n" + body
    (args.out.parent / "notes.md").write_text(body)
    if "GITHUB_STEP_SUMMARY" in os.environ:
        with open(os.environ["GITHUB_STEP_SUMMARY"], "a") as fp:
            fp.write(body)


if __name__ == "__main__":
    main()
