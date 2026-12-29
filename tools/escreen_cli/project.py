"""Use EScreen's existing SDK selection, single-app build and package rules."""
import os
from pathlib import Path
import re
import shutil
import signal
import stat
import subprocess
import sys
import tempfile

from pgs_pkg import formats, local
from pgs_pkg.client import Client as PackageClient
from . import ROOT, CommandError, check


def host_env():
    # Do not inherit wrappers, extra make targets, a different DESTDIR or an
    # unrelated compiler. env.sh selects the SDK next to this checkout.
    return dict(PATH=os.defpath, LC_ALL="C.UTF-8", PYTHONDONTWRITEBYTECODE="1")


def doctor():
    probe = r'''
source ./env.sh >/dev/null || exit 10
[[ -x "$ESCREEN_CC" && -x "$ESCREEN_CMAKE" ]] || exit 11
[[ "$("$ESCREEN_CC" -dumpmachine)" == arm-buildroot-linux-gnueabihf ]] || exit 12
sysroot=$("$ESCREEN_CC" -print-sysroot) || exit 13
[[ "$sysroot" -ef "$ESCREEN_STAGING" && -d "$sysroot/usr/include" && -d "$sysroot/usr/lib" ]] || exit 13
"$ESCREEN_CMAKE" --version || exit 11
'''
    try:
        proc = subprocess.run(["/bin/bash", "-c", probe], cwd=ROOT, env=host_env(),
                              stdout=subprocess.PIPE, stderr=subprocess.DEVNULL, timeout=15)
    except (OSError, subprocess.TimeoutExpired) as exc:
        raise CommandError("SDK_PROBE_FAILED", "请检查 Bash 和相邻 SDK 的可执行权限") from exc
    problems = {10: ("SDK_MISSING", "需要同级 sdk/buildroot 和已构建的输出目录"),
                11: ("TOOLCHAIN_MISSING", "请先构建 SDK 的 ARM 交叉编译器和 CMake"),
                12: ("WRONG_ARCH", "交叉编译器必须面向 arm-buildroot-linux-gnueabihf"),
                13: ("SYSROOT_MISMATCH", "核对 SDK staging 与编译器实际使用的 sysroot")}
    if proc.returncode:
        raise CommandError(*problems.get(proc.returncode, ("SDK_PROBE_FAILED", "请检查交叉编译环境")))
    version = re.match(rb"cmake version (\d+)\.(\d+)", proc.stdout)
    check(version and tuple(map(int, version.groups())) >= (3, 19),
          "CMAKE_INCOMPATIBLE", "请检查 SDK 中的 CMake 是否为 3.19 或更高版本")
    check(all((ROOT / path).is_file() for path in ("lvgl/lvgl.h", "modules/cherryrb/chry_ringbuffer.h")),
          "SUBMODULE_MISSING", "请核对子模块 lvgl 和 modules/cherryrb")
    check(all(shutil.which(name, path=os.defpath) for name in ("make", "openssl")),
          "HOST_TOOL_MISSING", "请检查主机 make 和 OpenSSL")
    check(all((ROOT / "tools" / name).is_file() for name in ("package-release.sh", "pgs_pack.py", "pgs-pkg")),
          "PROJECT_INCOMPLETE", "请检查工程中的打包脚本和板端包管理器源码")
    return dict(target=formats.TARGET, compiler="arm-buildroot-linux-gnueabihf", sysroot=True,
                cmake=".".join(part.decode() for part in version.groups()), package_manager="pgs-pkg",
                device_checked=False)


def package(args):
    try:
        app = formats.identifier(args.app)
        source = formats.source_id(args.source)
    except ValueError as exc:
        raise CommandError("BAD_ARGUMENTS", "请核对应用和软件源 ID") from exc
    out = args.out.absolute()
    check(not out.is_symlink() and (not out.exists() or (out.is_dir() and not any(out.iterdir()))),
          "OUTPUT_EXISTS", "请使用新的或空的输出目录，不覆盖现有文件")
    check(args.key.is_file(), "KEY_MISSING", "请指定已有的软件源签名密钥，不会创建或替换密钥")
    flags = ["--app", app, "--source", source, "--key", str(args.key.absolute()), "--out", str(out)]
    if getattr(args, "dev_version", False):
        flags.append("--dev-version")
    if args.revision is not None:
        check(args.revision > 0, "BAD_ARGUMENTS", "修订号须为正整数")
        flags.extend(["--revision", str(args.revision)])
    if args.root is None:
        folder = ROOT / "apps" / app
        check(not folder.is_symlink() and (folder / "CMakeLists.txt").is_file(),
              "APP_NOT_FOUND", "请指定当前工程中已有的应用 ID")
        doctor()
        command = [str(ROOT / "tools/package-release.sh"), *flags]
    else:
        check((args.root / "usr/lib/pgs/apps" / app / "info.json").is_file(),
              "APP_NOT_FOUND", "指定安装树中没有该应用的安装清单")
        command = [sys.executable, "-B", "-E", "-s", str(ROOT / "tools/pgs_pack.py"),
                   "--root", str(args.root.absolute()), *flags]

    # Never share an incremental build or write into the SDK target tree.
    with tempfile.TemporaryDirectory(prefix="escreen-package-", dir="/tmp") as tmp:
        env = dict(host_env(), PGS_APPS=app, PGS_BUILD_SETTINGSD="OFF", BUILD_DIR=tmp+"/build",
                   TMPDIR=tmp, HOME=tmp)
        with subprocess.Popen(command, cwd=ROOT, env=env, stdin=subprocess.DEVNULL, start_new_session=True,
                              stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL) as proc:
            try:
                proc.wait(timeout=1800)
            except (subprocess.TimeoutExpired, KeyboardInterrupt) as exc:
                if proc.poll() is None:
                    os.killpg(proc.pid, signal.SIGKILL)
                if isinstance(exc, KeyboardInterrupt):
                    raise
                raise CommandError("BUILD_TIMEOUT", "本次独立构建超时，请核对 SDK 和构建环境") from exc
    check(proc.returncode == 0, "PACKAGE_FAILED", "请核对 ARM 产物、运行库和签名密钥，必要时用原打包工具查看日志")
    try:
        index = formats.load(out / "index.json")
        apps, libs = formats.check_index(index, source)
        check(len(apps) == 1 and len(libs) == 1, "PACKAGE_FAILED", "打包结果不是单个应用和对应运行库")
        entry = next(iter(apps.values()))
        info = entry["manifest"]
        check(info["id"] == app, "PACKAGE_FAILED", "产物与选择的应用不符")
        artifacts = []
        for asset in (entry["asset"], next(iter(libs.values()))["asset"],
                      {"file": "index.json"}, {"file": source+".pub"}):
            path = out / asset["file"]
            check(path.is_file() and not path.is_symlink(), "PACKAGE_FAILED", "缺少预期产物")
            record = dict(file=path.name, bytes=path.stat().st_size, sha256=formats.sha256(path))
            check(all(record[k] == asset[k] for k in record if k in asset),
                  "PACKAGE_FAILED", "产物与签名清单不一致")
            artifacts.append(record)
        return dict(app=app, version=info["version"], target=formats.TARGET, source=source,
                    revision=index["revision"], built=args.root is None), artifacts
    except (ValueError, KeyError, TypeError, OSError) as exc:
        raise CommandError("PACKAGE_FAILED", "无法核对打包工具的产物") from exc


def snapshot(package, public_key, directory, limit):
    """Verify the very copy we will stage using pgs-pkg's offline inspector.

    The empty test root is intentional: this does NOT inspect or claim the
    device's installed runtime, source policy or eligibility for upgrade.
    """
    check(package.suffix == ".pgsapp" and public_key.is_file(),
          "BAD_PACKAGE", "请选择带签名的 .pgsapp 和独立核对过的公钥")
    try:
        copy = directory / "payload.pgsapp"
        with os.fdopen(os.open(package, os.O_RDONLY | os.O_NOFOLLOW | os.O_NONBLOCK), "rb") as src:
            st = os.fstat(src.fileno())
            check(stat.S_ISREG(st.st_mode) and 0 < st.st_size <= limit, "BAD_SIZE", "应用包不是普通文件或超过传输上限")
            with copy.open("xb") as dst:
                while dst.tell() < st.st_size:
                    block = src.read(min(formats.BLOCK, st.st_size-dst.tell()))
                    check(block, "BAD_PACKAGE", "读取期间应用包发生变化")
                    dst.write(block)
                check(not src.read(1), "BAD_PACKAGE", "读取期间应用包发生变化")
        inspector = PackageClient(directory / "inspection")
        summary, entry, lib, _ = local.inspect(inspector, copy, public_key, verify_only=True)
        return copy, dict(app=summary["id"], version=summary["version"], source=summary["source"],
                          runtime=lib["asset"]["file"], bytes=entry["asset"]["bytes"], sha256=summary["sha256"])
    except (OSError, ValueError, TypeError, KeyError, AttributeError, RecursionError, subprocess.SubprocessError) as exc:
        raise CommandError("BAD_PACKAGE", "包、平台或签名校验失败，请核对来源和独立公钥") from exc
