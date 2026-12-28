"""Deterministic application formatting. Check-only unless --write was explicit."""
import json
import os
import re
import shutil
import stat
import subprocess
import tempfile
from pathlib import Path

from . import ROOT, CommandError, check
from .appcheck import app_files, issue, json_value, owned_c, select_apps


def formatter():
    binary = os.environ.get("CLANG_FORMAT") or shutil.which("clang-format-14") or shutil.which("clang-format")
    try:
        version = subprocess.check_output([binary, "--version"], timeout=10, stderr=subprocess.DEVNULL) if binary else b""
    except (OSError, subprocess.SubprocessError):
        version = b""
    check(re.search(rb"clang-format version 14\.", version), "MISSING_FORMATTER",
          "需要 clang-format 14；可用 CLANG_FORMAT 指定可执行文件")
    return binary


def c_format(binary, path, data):
    try:
        return subprocess.run([binary, f"--style=file:{ROOT / '.clang-format'}",
                               f"--assume-filename={path.name}", "--Werror"],
                              input=data.replace(b"\r\n", b"\n"), capture_output=True,
                              timeout=15, check=True).stdout.rstrip(b"\n") + b"\n"
    except (OSError, subprocess.SubprocessError) as exc:
        raise CommandError("FORMAT_FAILED", f"无法格式化 {path.relative_to(ROOT)}，请检查 .clang-format") from exc


def replace(path, content):
    # A replacement must not follow an existing symlink or change the file mode.
    mode = stat.S_IMODE(path.stat().st_mode)
    with tempfile.NamedTemporaryFile(dir=path.parent, delete=False) as f:
        temporary = Path(f.name)
        try:
            f.write(content)
            f.flush()
            temporary.chmod(mode)
            temporary.replace(path)
        finally:
            temporary.unlink(missing_ok=True)


def run(args):
    apps = select_apps(args)
    result = dict(apps=[p.name for p in apps], files=0, written=[])
    errors, changes = [], []
    binary = None
    for app in apps:
        for path in app_files(app):
            if path.is_symlink():
                errors.append(issue("APP-01", path, "不能格式化软链接"))
                continue
            is_json = path.suffix.lower() == ".json"
            if not (is_json or owned_c(app, path)):
                continue
            result["files"] += 1
            if not path.is_file():
                errors.append(issue("APP-01", path, "找不到普通文件"))
                continue
            data = path.read_bytes()
            if is_json:
                try:
                    value = json_value(path)
                    formatted = (json.dumps(value, indent=2, ensure_ascii=False, allow_nan=False) + "\n").encode()
                except (ValueError, RecursionError):
                    errors.append(issue("APP-05", path, "JSON 无效或有重复键，未改写"))
                    continue
            else:
                binary = binary or formatter()
                formatted = c_format(binary, path, data)
            if data != formatted:
                if args.write:
                    changes.append((path, data, formatted))
                else:
                    errors.append(issue("APP-09" if is_json else "APP-10", path,
                                        f"格式不符，可运行 tools/escreen format {app.name} --write"))
    # Finish validation before touching any source. Reject concurrent edits.
    if not errors:
        for path, before, after in changes:
            check(not path.is_symlink() and path.read_bytes() == before, "SOURCE_CHANGED",
                  f"{path.relative_to(ROOT)} 已变更，停止改写")
            replace(path, after)
            result["written"].append(path.relative_to(ROOT).as_posix())
    return result, errors
