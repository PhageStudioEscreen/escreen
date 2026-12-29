"""Local per-app development identities. A build never grants device trust."""
import os
from pathlib import Path
import stat
import subprocess
import tempfile

from pgs_pkg import formats
from pgs_pkg.sources import fingerprint
from . import CommandError, ROOT, check
from .project import package


def identity(app):
    folder = Path.home()/".config"/"escreen"/"development"
    folder.mkdir(mode=0o700, parents=True, exist_ok=True)
    info = folder.lstat()
    check(stat.S_ISDIR(info.st_mode) and info.st_uid == os.geteuid() and not info.st_mode & 0o077
          and not folder.resolve().is_relative_to(ROOT.resolve()),
          "UNSAFE_KEY", "开发签名目录应在工程外，且仅当前账户可访问")
    key = folder / (app+".key")
    if not os.path.lexists(key):
        # Fail closed on races. Never truncate a key used by an earlier release.
        with tempfile.TemporaryDirectory(dir=folder) as temp:
            tmp = Path(temp)/"new"
            tmp.write_bytes(formats.openssl("genpkey", "-algorithm", "Ed25519"))
            tmp.chmod(0o600)
            os.link(tmp, key)
    st = key.lstat()
    check(stat.S_ISREG(st.st_mode) and st.st_uid == os.geteuid() and st.st_nlink == 1
          and not st.st_mode & 0o077, "UNSAFE_KEY", "请核对开发签名文件的归属、权限和链接")
    public = formats.openssl("pkey", "-in", key, "-pubout").decode("ascii")
    return key, fingerprint(public)


def dev_package(args):
    try:
        app = formats.identifier(args.app)
        check(app != "menu", "BAD_ARGUMENTS", "开发应用不能替换系统桌面")
        check((ROOT/"apps"/app/"base/info.json").is_file(), "APP_NOT_FOUND", "请先在当前工程创建应用")
        args.key, digest = identity(app)
        args.source = "dev-" + digest[:24]
        result, artifacts = package(args)
        index = formats.load(args.out/"index.json")
        public = (args.out/(args.source+".pub")).read_text(encoding="ascii")
        check(fingerprint(public) == digest, "KEY_CHANGED", "构建时开发签名已更改，未交付")
        formats.verify(index, public)
        result.update(fingerprint=digest, scope=[app], installed=False, trust_changed=False)
        return result, artifacts
    except (ValueError, KeyError, TypeError, subprocess.TimeoutExpired) as exc:
        raise CommandError("DEV_SIGNING_FAILED", "无法验证开发签名，请检查应用名称和 OpenSSL") from exc
