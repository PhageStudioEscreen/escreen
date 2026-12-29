"""One development identity per local account. Signing never grants device trust."""
import fcntl
import os
import re
from pathlib import Path
import stat
import subprocess
import tempfile

from pgs_pkg import formats
from pgs_pkg.sources import fingerprint, official
from . import CommandError, ROOT, check
from .project import package


# A hyphen cannot occur in a legacy application ID. Never adopt an old
# application's private key as the account-wide signing identity.
DEVELOPER_KEY = "developer-v1.key"


def identity(app=None, *, legacy=False, create=True):
    if app is not None or legacy:
        formats.identifier(app)
    folder = Path.home()/".config"/"escreen"/"development"
    key = folder / (app+".key" if legacy else DEVELOPER_KEY)
    if legacy:
        check(os.path.lexists(key), "KEY_MISSING", "没有该应用的旧开发密钥，不会新建或切换密钥")
    elif not create:
        check(os.path.lexists(key), "KEY_MISSING", "当前账户没有开发签名，请在初始配置中准备密钥")
    else:
        folder.mkdir(mode=0o700, parents=True, exist_ok=True)
    info = folder.lstat()
    check(stat.S_ISDIR(info.st_mode) and info.st_uid == os.geteuid() and not info.st_mode & 0o077
          and not folder.resolve().is_relative_to(ROOT.resolve()),
          "UNSAFE_KEY", "开发签名目录应在工程外，且仅当前账户可访问")
    # Concurrent first builds of different apps must see the same complete file.
    fd = os.open(folder, os.O_RDONLY | os.O_DIRECTORY | os.O_NOFOLLOW)
    try:
        fcntl.flock(fd, fcntl.LOCK_EX)
        if not legacy and create and not os.path.lexists(key):
            with tempfile.TemporaryDirectory(dir=folder) as temp:
                tmp = Path(temp)/"new"
                tmp.write_bytes(formats.openssl("genpkey", "-algorithm", "Ed25519"))
                tmp.chmod(0o600)
                os.link(tmp, key)
        st = key.lstat()
        check(stat.S_ISREG(st.st_mode) and st.st_uid == os.geteuid() and st.st_nlink == 1
              and not st.st_mode & 0o077, "UNSAFE_KEY", "请核对开发签名文件的归属、权限和链接")
        public = formats.openssl("pkey", "-in", key, "-pubout").decode("ascii")
        digest = fingerprint(public)
        check(digest != fingerprint(official()["public_key"]), "UNSAFE_KEY", "开发包不能使用官方发布密钥")
        return key, digest
    finally:
        os.close(fd)


def developer_key(args):
    """Only sign a domain-separated enrollment challenge, never an arbitrary payload."""
    check(re.fullmatch("[a-f0-9]{32}", args.challenge), "BAD_ARGUMENTS", "需要 32 位随机核对码")
    try:
        key, digest = identity(create=args.prepare)
        public = formats.openssl("pkey", "-in", key, "-pubout").decode("ascii")
        proof = dict(format="escreen.developer.v1", challenge=args.challenge, fingerprint=digest)
        formats.sign(proof, key)
        formats.verify(proof, public)
        check(fingerprint(public) == digest, "KEY_CHANGED", "核对期间签名已改变")
        return dict(public_key=public, proof=proof), []
    except (ValueError, TypeError, subprocess.TimeoutExpired) as exc:
        raise CommandError("DEV_SIGNING_FAILED", "无法核对开发签名，请检查当前账户及 OpenSSL") from exc


def dev_package(args):
    try:
        app = formats.identifier(args.app)
        check(app != "menu", "BAD_ARGUMENTS", "开发应用不能替换系统桌面")
        check((ROOT/"apps"/app/"base/info.json").is_file(), "APP_NOT_FOUND", "请先在当前工程创建应用")
        expected = getattr(args, "fingerprint", None)
        args.key, digest = identity(app, legacy=args.legacy_app_key, create=expected is None)
        check(expected is None or expected == digest, "KEY_CHANGED", "当前账户签名已变化，请重新核对")
        args.source = "dev-" + digest[:24]
        # A source build is always a test install. Preserve an explicitly
        # supplied staging tree's version unless the caller opts in.
        args.dev_version = args.root is None or getattr(args, "dev_version", False)
        result, artifacts = package(args)
        index = formats.load(args.out/"index.json")
        public = (args.out/(args.source+".pub")).read_text(encoding="ascii")
        check(fingerprint(public) == digest, "KEY_CHANGED", "构建时开发签名已更改，未交付")
        formats.verify(index, public)
        result.update(fingerprint=digest, scope=[app], installed=False, trust_changed=False,
                      identity="legacy-app" if args.legacy_app_key else "developer")
        return result, artifacts
    except (ValueError, KeyError, TypeError, subprocess.TimeoutExpired) as exc:
        raise CommandError("DEV_SIGNING_FAILED", "无法验证开发签名，请检查应用名称和 OpenSSL") from exc
