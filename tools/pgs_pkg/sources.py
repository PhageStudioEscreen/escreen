"""System trust anchor and public GitHub Release project addresses."""
import hashlib
from pathlib import Path
import re
import tempfile
from urllib.parse import urlsplit

from .formats import openssl, require

# The firmware-pinned key, not a manifest author or a login name, authenticates Egahp.
OFFICIAL_PUBLISHER = "Egahp"
OFFICIAL_LABEL = "官方软件源 · " + OFFICIAL_PUBLISHER
OFFICIAL_REPO = "PhageStudioEscreen/escreen"
OFFICIAL_INDEX = f"https://github.com/{OFFICIAL_REPO}/releases/latest/download/index.json"


def official():
    return {"id": "official", "url": OFFICIAL_INDEX, "enabled": True, "priority": 200,
            "public_key": Path(__file__).with_name("official.pub").read_text(encoding="ascii"), "apps": []}


def github_project(project):
    """Normalize owner/repo, an HTTPS project/clone URL or the release index."""
    project = project.strip().rstrip("/")
    if "://" not in project:
        project = "https://" + (project if project.startswith("github.com/") else "github.com/" + project)
    url = urlsplit(project)
    require(url.scheme == "https" and url.netloc.lower() == "github.com" and not url.query and not url.fragment,
            "expected a public HTTPS GitHub repository")
    repo = url.path.removeprefix("/").removesuffix("/releases/latest/download/index.json").removesuffix(".git")
    require(re.fullmatch(r"[A-Za-z0-9][A-Za-z0-9-]{0,38}/[A-Za-z0-9_.-]{1,100}", repo)
            and repo.split("/")[1] not in (".", ".."), "expected GitHub owner/repo")
    return "https://github.com/" + repo


def github_assets(project, tag=None):
    release = "download/" + tag if tag else "latest/download"
    return f"{github_project(project)}/releases/{release}/"


def label(src):
    return OFFICIAL_LABEL if src["id"] == "official" else src.get("label") or src["id"]


def custom_label(value):
    name = value.strip()
    require(name and name.isprintable() and len(name.encode()) <= 64 and
            name.casefold() not in ("official", "官方", "官方软件源", "系统内置",
                                   OFFICIAL_PUBLISHER.casefold(), OFFICIAL_LABEL.casefold()), "invalid source display name")
    return name


def fingerprint(key):
    with tempfile.TemporaryDirectory() as directory:
        pem = Path(directory) / "publisher.pub"
        pem.write_text(key, encoding="ascii")
        der = openssl("pkey", "-pubin", "-in", pem, "-pubout", "-outform", "DER")
    return hashlib.sha256(der).hexdigest()
