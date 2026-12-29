"""Offline source checks. Never execute an app, its CMake files or asset generators."""

import json
import os
from pathlib import Path
import re
import struct
import zlib

from pgs_pkg import formats
from . import ROOT, CommandError, check

# IDs correspond to apps/AGENTS.md. Keep output relative to the checkout.
REQUIRED = ("CMakeLists.txt", "main.c", "src/lv_conf_self.h", "base/info.json", "base/icon.png")
LIMIT = 65536


def select_apps(args):
    folder = ROOT / "apps"
    check(folder.is_dir() and not folder.is_symlink(), "APP-01", "缺少工程 apps 目录或目录为软链接")
    check(not (args.apps and args.all), "BAD_ARGUMENTS", "不能同时指定应用 ID 和 --all")
    names = args.apps or sorted(p.name for p in folder.iterdir()
                                if not p.name.startswith(".") and (p.is_dir() or p.is_symlink()))
    check(names, "APP-01", "没有找到应用目录")
    check(len(set(names)) == len(names), "BAD_ARGUMENTS", "应用 ID 不能重复")
    for name in names:
        try:
            formats.identifier(name)
        except ValueError as exc:
            raise CommandError("APP-01", "应用 ID 必须是合法目录名，不能传路径") from exc
        app = folder / name
        check(not app.is_symlink() and app.is_dir(), "APP-01", f"apps/{name} 不存在或为软链接")
    return [folder / name for name in names]


def issue(code, path, hint):
    relative = path.relative_to(ROOT)
    return dict(code=code, app=relative.parts[1], path=relative.as_posix(), hint=hint)


def json_value(path):
    def reject(_):
        raise ValueError("non-finite JSON number")

    value = json.loads(path.read_bytes().decode("utf-8"), object_pairs_hook=formats.unique,
                       parse_constant=reject)
    # Also reject overflows (1e999) and unpaired UTF-16 surrogates.
    formats.canonical(value)
    return value


def app_files(app):
    """Walk owned files without following symlinks or entering local build directories."""
    for name in ("main.c", "CMakeLists.txt"):
        yield app / name
    for name in ("base", "resources", "src", "tests"):
        top = app / name
        if top.is_symlink():
            yield top
            continue
        if not top.is_dir():
            continue
        for directory, dirs, files in os.walk(top):
            parent = Path(directory)
            dirs.sort()
            for entry in dirs:
                if (parent / entry).is_symlink():
                    yield parent / entry
            for entry in sorted(files):
                yield parent / entry


def owned_c(app, path):
    rel = path.relative_to(app)
    return (path.suffix in (".c", ".h") and
            (rel == Path("main.c") or rel.parts[0] in ("src", "tests")) and
            rel != Path("src/lv_conf_self.h") and
            not (app.name == "sushi" and rel.parts[:2] == ("src", "Magic-Sushi")) and
            not (app.name == "menu" and rel == Path("src/net_icons.h")))


def check_icon(path):
    try:
        from PIL import Image
    except ImportError as exc:
        raise CommandError("MISSING_PIL", "请为 /usr/bin/python3 安装 python3-pil 后检查图标") from exc
    with path.open("rb") as fp:
        header = fp.read(26)
        if len(header) < 26:
            return False
        fp.seek(-12, os.SEEK_END)
        if fp.read() != b"\x00\x00\x00\x00IEND\xaeB`\x82":
            return False
    if (header[:8] != b"\x89PNG\r\n\x1a\n" or header[12:16] != b"IHDR" or
            struct.unpack(">IIBB", header[16:]) != (96, 96, 8, 6)):
        return False
    # verify() checks chunks, load() also decodes the compressed pixels.
    try:
        with Image.open(path, formats=["PNG"]) as image:
            image.verify()
        with Image.open(path, formats=["PNG"]) as image:
            image.load()
            if (image.size != (96, 96) or image.mode != "RGBA" or image.is_animated or
                    image.getchannel("A").getextrema() != (0, 255)):
                return False
            # The center of each edge belongs to the launcher frame, not to
            # the artwork. Allow for differences between resampling filters.
            master = ROOT / "apps/icon.png"
            if master.is_symlink() or not master.is_file():
                return False
            with Image.open(master, formats=["PNG"]) as frame:
                if frame.mode != "RGBA" or frame.width != frame.height:
                    return False
                for x, y in ((0, 48), (95, 48), (48, 0), (48, 95)):
                    point = (int((x + .5) * frame.width / 96), int((y + .5) * frame.height / 96))
                    if any(abs(a - b) > 16 for a, b in zip(image.getpixel((x, y)), frame.getpixel(point))):
                        return False
            return all(image.getpixel((x, y))[3] <= 32 for x in (0, 95) for y in (0, 95))
    except (OSError, ValueError, SyntaxError, EOFError, struct.error, zlib.error, Image.DecompressionBombError):
        return False


def metadata(app, info, runtime):
    formats.check_metadata(info)
    formats.require(info["id"] == app.name, "id 与应用目录名不同")
    formats.require(info["author"].strip() and info["author"].isprintable(), "author 不能为空或包含控制字符")
    for lang in ("en", "zh-cn"):
        for field in ("name", "description"):
            value = info[field][lang]
            formats.require(isinstance(value, str) and value.strip(), f"{field}.{lang} 不能为空")
    formats.require(0 <= info["index"] <= 2147483647, "index 须为非负整数")
    formats.require(set(info["dependencies"]["pgs_core"]) == {"version"},
                    "源码只填 pgs_core.version，soname 由 CMake 生成")
    if runtime:
        formats.require(info["dependencies"]["pgs_core"]["version"] == runtime,
                        f"源码 core 版本为 {runtime}；归档库构建请用 --root 核对实际 ARM 暂存树")
    paths = info["paths"]
    formats.require(set(paths) <= {"executable", "config", "defaults", "hardware"}, "未知的 paths 字段")
    formats.require(paths["config"].endswith(".json") or Path(paths["config"]).name == "current",
                    "paths.config 应指向 JSON 偏好或 current 选择文件")


def bundled(app, relative, *, allow_dir=False):
    """Only resources/ is recursively installed into the app; don't follow links."""
    try:
        rel = Path(formats.relative(relative))
    except ValueError:
        return False
    if len(rel.parts) < 2 or rel.parts[0] != "resources":
        return False
    if app.name == "menu" and rel.match("OPPOSans-*.ttf"):
        return False  # installed under the shared fonts/ instead
    path = app
    for part in rel.parts:
        path = path / part
        if path.is_symlink():
            return False
    return path.is_file() or (allow_dir and path.is_dir())


def check_defaults(app, info, objects):
    paths = info["paths"]
    for field in ("defaults", "hardware"):
        if field not in paths:
            continue
        rel = paths[field]
        path = app / rel
        if not bundled(app, rel) or not 0 < path.stat().st_size <= LIMIT:
            yield issue("APP-06", path, f"paths.{field} 必须是包内非空普通文件，最大 64 KiB")
            continue
        if field == "defaults" and Path(paths["config"]).name == "current":
            ref = path.read_bytes().decode("utf-8", "replace").rstrip("\r\n")
            if not ref.startswith("app:resources/") or not bundled(app, ref[4:]):
                yield issue("APP-06", path, "选择文件须为一行 app:resources/...，且目标文件可随包安装")
        else:
            if path.suffix.lower() != ".json":
                try:
                    objects[path] = json_value(path)
                except (ValueError, RecursionError):
                    pass
            if not isinstance(objects.get(path), dict):
                yield issue("APP-05", path, "出厂配置和硬件配置的 JSON 根须为对象；无偏好请用 {}")


def check_theme(app, path, theme):
    """Check even disabled media so turning a widget on cannot reveal a dangling path."""
    if not isinstance(theme, dict):
        raise ValueError
    base = path.parent.relative_to(app)
    if "base" in theme:
        # The runtime takes this override literally, not relative to config.json.
        yield issue("APP-07", path, "内置主题请省略 base，使用配置文件所在目录")
    for kind in ("images", "gifs", "videos", "waitanims"):
        items = (theme.get("keyanim", {}) if kind == "waitanims" else theme).get(kind, [])
        if not isinstance(items, list):
            raise ValueError
        for index, item in enumerate(items):
            refs = item.get("paths") if kind == "videos" else [item.get("path")]
            if not isinstance(refs, list) or not refs:
                yield issue("APP-07", path, f"{kind}[{index}] 缺少非空路径列表")
                continue
            for ref in refs:
                if (not isinstance(ref, str) or not ref or ref.startswith("/") or
                        not bundled(app, f"{base}/{ref}")):
                    yield issue("APP-07", path, f"{kind}[{index}] 的资源不存在或不在主题目录内")


def path_values(value):
    if isinstance(value, dict):
        for key, item in value.items():
            if key in ("path", "paths", "file", "src", "asset", "icon"):
                for ref in item if isinstance(item, list) else [item]:
                    if isinstance(ref, str):
                        yield ref.removeprefix("app:")
            yield from path_values(item)
    elif isinstance(value, list):
        for item in value:
            yield from path_values(item)


def check_literals(app, path, refs):
    for ref in refs:
        if ref.startswith("assets/"):
            yield issue("APP-06", path, "assets/ 不会安装；运行时文件请放入 resources/")
        elif ref.startswith("resources/") and "%" not in ref and not bundled(app, ref, allow_dir=True):
            yield issue("APP-06", path, f"找不到包内资源：{ref!r}")


def check_resources(app, objects, info):
    for path, value in objects.items():
        if path.is_relative_to(app / "resources/themes") and path.name == "config.json" and app.name == "keyboard":
            try:
                yield from check_theme(app, path, value)
            except (TypeError, AttributeError, ValueError):
                yield issue("APP-07", path, "主题须为对象，媒体使用对象数组，路径相对主题目录")
        elif path.is_relative_to(app / "resources"):
            yield from check_literals(app, path, path_values(value))
    path = app / info["paths"]["defaults"]
    data = objects.get(path)
    if not isinstance(data, dict):
        return
    if app.name == "setting":
        # Mirror modules/settings_client/preferences.c. Timeouts are injected
        # by services/settingsd/CMakeLists.txt, not stored in the app template.
        sections = [data.get(k) for k in ("battery", "display", "sound")]
        if not all(isinstance(item, dict) for item in sections):
            yield issue("APP-07", path, "缺少 battery、display 或 sound 对象")
            return
        battery, display, sound = sections
        for field, n, values in (
            ("battery.warning_percent", battery.get("warning_percent"), range(0, 31, 10)),
            ("display.brightness", display.get("brightness"), range(5, 101, 5)),
            ("sound.volume", sound.get("volume"), range(0, 101, 5)),
        ):
            if type(n) is not int or n not in values:
                yield issue("APP-07", path, f"{field} 数值或步长不符合偏好规则")
        brightness, dim = display.get("brightness"), display.get("dim_brightness")
        if type(dim) is not int or type(brightness) is not int or not 1 <= dim <= brightness * 60 // 100:
            yield issue("APP-07", path, "变暗亮度应为正整数，且不超过正常亮度的 60%")
        if type(battery.get("saver")) is not bool or any(
                type(sound.get(k)) is not bool for k in ("muted", "key_tones", "prompt_tones")):
            yield issue("APP-07", path, "省电与声音开关应为布尔值")
        if not info["paths"].get("hardware"):
            yield issue("APP-07", app / "base/info.json", "设置应用需独立的 paths.hardware")
    if app.name == "pomodoro":
        tone = data.get("tone")
        if (not isinstance(tone, str) or "/" in tone or not tone.lower().endswith(".wav")
                or not bundled(app, "resources/ringtones/" + tone)):
            yield issue("APP-07", path, "tone 必须指定已收录的 WAV 文件名")
        for key in ("focus", "short", "long", "rounds"):
            limit = 8 if key == "rounds" else 90
            if type(data.get(key)) is not int or not 1 <= data[key] <= limit:
                yield issue("APP-07", path, f"{key} 应为 1–{limit} 的整数")
        if type(data.get("bell")) is not bool:
            yield issue("APP-07", path, "bell 应为布尔值")
    if app.name == "menu":
        current = data.get("current")
        if data.get("language") not in ("en", "zh-cn") or not isinstance(current, str):
            yield issue("APP-07", path, "请核对桌面 language 和 current")
        elif current and (current == "menu" or not re.fullmatch(r"[a-zA-Z_][a-zA-Z_0-9]{0,99}", current)
                          or not (app.parent / current / "base/info.json").is_file()):
            yield issue("APP-07", path, "current 应为空或指向现有非桌面应用")


def check_source(app, errors, runtime):
    for name in ("base", "src", "resources"):
        path = app / name
        if path.is_symlink() or not path.is_dir():
            errors.append(issue("APP-01", path, "缺少必要目录或使用了软链接"))
            return None
    for name in REQUIRED:
        path = app / name
        if path.is_symlink() or not path.is_file() or not path.stat().st_size:
            errors.append(issue("APP-01", path, "缺少必要文件、文件为空或不是普通文件"))
    manifest = app / "base/info.json"
    objects = {}
    for path in app_files(app):
        if path.is_symlink():
            errors.append(issue("APP-01", path, "源码或运行时资源不能用软链接代替"))
            continue
        if not path.is_file():
            if path.exists():
                errors.append(issue("APP-01", path, "仅允许普通文件"))
            continue
        if path == app / "base/icon.png" and not check_icon(path):
            errors.append(issue("APP-04", path, "须为 96×96、8 位 RGBA 静态 PNG，保留 apps/icon.png 的外框和透明圆角"))
        if path.suffix.lower() == ".json":
            try:
                objects[path] = json_value(path)
            except (ValueError, RecursionError):
                errors.append(issue("APP-05", path, "无效 JSON：检查 UTF-8、语法、重复键和非有限数字"))
        if path == app / "CMakeLists.txt":
            text = re.sub(r"#[^\n]*", "", path.read_text(encoding="utf-8"))
            if not re.search(rf'(?i:\bpgs_app)\s*\(\s*(?:{app.name}|"{app.name}")\s*\)', text):
                errors.append(issue("APP-02", path, "pgs_app(...) 须使用应用目录名"))
        if owned_c(app, path) and "tests" not in path.relative_to(app).parts:
            text = path.read_text(encoding="utf-8")
            # Inspect string literals, not includes, comments or computed names.
            text = re.sub(r"^\s*#\s*include[^\n]*", "", text, flags=re.M)
            text = re.sub(r'"(?:\\.|[^"\\])*"|//[^\n]*|/\*.*?\*/',
                          lambda m: m[0] if m[0].startswith('"') else " ", text, flags=re.S)
            refs = re.findall(r'"(?:app:)?((?:resources|assets)/[^"\n]+)"', text)
            errors.extend(check_literals(app, path, refs))
            if path == app / "main.c" and app.name != "menu" and not re.search(
                    rf'\bpgs_startup_begin\s*\(\s*"{app.name}"\s*\)', text):
                errors.append(issue("APP-02", path, "pgs_startup_begin 应与应用 ID 一致"))
    if manifest not in objects:
        return None
    info = objects[manifest]
    try:
        formats.require(manifest.stat().st_size <= LIMIT, "info.json 超过 64 KiB")
        metadata(app, info, runtime)
    except (KeyError, TypeError, ValueError, AttributeError) as exc:
        hint = str(exc) if isinstance(exc, formats.PackageError) else "必填字段缺失或类型错误"
        errors.append(issue("APP-03", manifest, hint))
        return None
    errors.extend(check_defaults(app, info, objects))
    errors.extend(check_resources(app, objects, info))
    return info


def check_staged(app, root, info):
    """Compare a clean ARM DESTDIR with source, without running the installed binary."""
    share = root / "usr/lib/pgs"
    folder = share / "apps" / app.name
    installed = formats.load(folder / "info.json", LIMIT)
    formats.check_bundle(folder, installed)
    core = installed["dependencies"]["pgs_core"]
    formats.check_library(share / "libs/pgs_core" / core["version"] / core["soname"], core)
    del core["soname"]
    formats.require(info == installed, "暂存清单与源码不同")
    registration = root / "usr/share/dbus-1/services" / info["package"]
    formats.require(registration.is_symlink() and not os.path.isabs(os.readlink(registration))
                    and registration.resolve() == (folder / info["package"]).resolve(), "D-Bus 注册链接不匹配")
    formats.require((app / "base/icon.png").read_bytes() == (folder / "icon.png").read_bytes(), "暂存图标不同")
    expected = {"resources", "info.json", "icon.png", info["package"], info["paths"]["executable"]}
    formats.require({p.name for p in folder.iterdir()} == expected, "应用根目录多出或缺少文件（不应安装 assets/）")
    for path in (app / "resources").rglob("*"):
        if path.is_file():
            output = folder / path.relative_to(app)
            if app.name == "menu" and path.match("OPPOSans-*.ttf"):
                output = share / "fonts" / path.name
            formats.require(output.is_file() and not output.is_symlink() and
                            formats.sha256(output) == formats.sha256(path),
                            f"资源未安装或与源码不同：{path.relative_to(app)}")


def run(args):
    apps = select_apps(args)
    errors, indexes = [], {}
    runtime = None
    declaration = ROOT / "cmake/pgs-runtime.cmake"
    if not args.root and declaration.is_file():
        match = re.search(r'(?m)^\s*set\(PGS_CORE_VERSION\s+"([0-9.]+(?:-dev)?)"', declaration.read_text())
        check(match, "APP-03", "无法识别 cmake/pgs-runtime.cmake 中的 PGS_CORE_VERSION")
        runtime = match[1]
    for app in apps:
        try:
            info = check_source(app, errors, runtime)
        except (UnicodeError, OSError, RecursionError):
            errors.append(issue("APP-01", app, "无法读取文件或源码不是 UTF-8"))
            continue
        if not info:
            continue
        index = info["index"]
        if index in indexes:
            errors.append(issue("APP-08", app / "base/info.json", f"index {index} 与 {indexes[index]} 重复"))
        indexes[index] = app.name
        if args.root and not any(e["app"] == app.name for e in errors):
            try:
                check_staged(app, args.root, info)
            except (KeyError, TypeError, OSError, ValueError, AttributeError, RuntimeError) as exc:
                hint = str(exc) if isinstance(exc, formats.PackageError) and not str(exc).startswith("invalid file") else "请检查清单、图标、入口、运行库及资源"
                errors.append(issue("APP-11", app, "ARM 暂存树不符：" + hint))
    return dict(apps=[p.name for p in apps], staged=bool(args.root)), errors
