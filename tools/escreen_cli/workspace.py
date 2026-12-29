"""Read and atomically update the editable portion of a source manifest."""
import fcntl
import hashlib
import json
import os
import secrets
import stat

from pgs_pkg import formats
from . import ROOT, CommandError, check
from .appcheck import LIMIT, metadata


FIELDS = {"version": ("version",), "author": ("author",),
          "name_zh": ("name", "zh-cn"), "name_en": ("name", "en"),
          "description_zh": ("description", "zh-cn"), "description_en": ("description", "en")}


def read_at(folder):
    fd = os.open("info.json", os.O_RDONLY | os.O_NOFOLLOW | os.O_NONBLOCK, dir_fd=folder)
    with os.fdopen(fd, "rb") as src:
        st = os.fstat(fd)
        check(stat.S_ISREG(st.st_mode) and st.st_nlink == 1 and st.st_size <= LIMIT,
              "BAD_MANIFEST", "应用清单必须是独立的普通文件")
        data = src.read(LIMIT+1)
        check(len(data) == st.st_size, "MANIFEST_CHANGED", "读取时清单已变化，请刷新")
        return data, st


def replace_at(folder, before, st, content):
    tmp = ".info-" + secrets.token_hex(12)
    fd = os.open(tmp, os.O_CREAT | os.O_EXCL | os.O_WRONLY, 0o600, dir_fd=folder)
    try:
        with os.fdopen(fd, "wb") as out:
            out.write(content)
            out.flush()
            os.fchmod(fd, st.st_mode & 0o777)
            os.fsync(fd)
        current, now = read_at(folder)
        check(os.path.samestat(st, now) and before == current, "MANIFEST_CHANGED", "清单已被修改，请刷新后再保存")
        os.replace(tmp, "info.json", src_dir_fd=folder, dst_dir_fd=folder)
        os.fsync(folder)
    finally:
        try:
            os.unlink(tmp, dir_fd=folder)
        except FileNotFoundError:
            pass


def app_info(app, update=None):
    try:
        formats.identifier(app)
        flags = os.O_RDONLY | os.O_DIRECTORY | os.O_NOFOLLOW
        fd = os.open(ROOT, flags)
        try:
            for part in ("apps", app, "base"):
                child = os.open(part, flags, dir_fd=fd)
                os.close(fd)
                fd = child
            fcntl.flock(fd, (fcntl.LOCK_EX if update is not None else fcntl.LOCK_SH) | fcntl.LOCK_NB)
            raw, st = read_at(fd)
            info = formats.parse(raw)
            path = ROOT/"apps"/app
            check(info.get("id") == app, "BAD_MANIFEST", "清单标识与目录不一致")
            if update is not None:
                check(len(update) <= 16384, "BAD_MANIFEST", "内容过长")
                changes = formats.parse(update)
                check(set(changes) == {"revision", *FIELDS}, "BAD_MANIFEST", "只能编辑应用展示信息和版本")
                check(changes["revision"] == hashlib.sha256(raw).hexdigest(),
                      "MANIFEST_CHANGED", "清单已被修改，请刷新后再保存")
                for field, keys in FIELDS.items():
                    value = changes[field]
                    limit = 512 if field.startswith("description") else 128
                    check(isinstance(value, str) and 0 < len(value.strip()) <= limit
                          and value.strip().isprintable(), "BAD_MANIFEST", "请填写有效的单行内容")
                    parent = info if len(keys) == 1 else info.setdefault(keys[0], {})
                    parent[keys[-1]] = value.strip()
            metadata(path, info, None)
            if update is not None:
                content = (json.dumps(info, ensure_ascii=False, indent=2, allow_nan=False)+"\n").encode()
                check(len(content) <= LIMIT and os.path.samestat(os.fstat(fd), (path/"base").stat()),
                      "MANIFEST_CHANGED", "清单过大或目录已变化")
                if content != raw:
                    replace_at(fd, raw, st, content)
                raw = content
            result = {k: info[v[0]] if len(v) == 1 else info[v[0]][v[1]] for k, v in FIELDS.items()}
            return dict(result, app=app, revision=hashlib.sha256(raw).hexdigest())
        finally:
            os.close(fd)
    except BlockingIOError as exc:
        raise CommandError("MANIFEST_CHANGED", "清单正在编辑，请刷新后再试") from exc
    except (KeyError, AttributeError, ValueError, TypeError, RecursionError, OSError) as exc:
        raise CommandError("BAD_MANIFEST", "无法核对应用清单，请检查内容和文件权限") from exc
