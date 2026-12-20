"""PGS v1 package contract. Shared by the release builder and the device."""
import base64
import hashlib
import json
import mmap
import re
import struct
import subprocess
import tempfile
from pathlib import Path
from urllib.parse import urlsplit

TARGET = "rk3506-linux-armhf"
FORMAT = "pgs.index.v1"
INDEX_LIMIT = 2 << 20
PACKAGE_LIMIT = 128 << 20
UNPACK_LIMIT = 256 << 20
FILE_LIMIT = 4096
BLOCK = 128 << 10


class PackageError(ValueError):
    pass


def require(ok, message):
    if not ok:
        raise PackageError(message)


def unique(pairs):
    obj = dict(pairs)
    require(len(obj) == len(pairs), "duplicate JSON field")
    return obj


def parse(data):
    obj = json.loads(data.decode("utf-8"), object_pairs_hook=unique)
    require(isinstance(obj, dict), "expected JSON object")
    return obj


def load(path, limit=INDEX_LIMIT):
    require(path.is_file() and not path.is_symlink() and path.stat().st_size <= limit, f"invalid file: {path}")
    return parse(path.read_bytes())


def canonical(obj):
    return json.dumps(obj, sort_keys=True, ensure_ascii=False, separators=(",", ":"), allow_nan=False).encode()


def identifier(name):
    require(isinstance(name, str) and re.fullmatch(r"[a-zA-Z_][a-zA-Z_0-9]{0,99}", name), "invalid app ID")
    return name


def source_id(name):
    require(isinstance(name, str) and re.fullmatch(r"[a-zA-Z0-9_][a-zA-Z0-9_-]{0,63}", name), "invalid source ID")
    return name


def version(text):
    require(isinstance(text, str) and re.fullmatch(r"(0|[1-9][0-9]{0,8})(\.(0|[1-9][0-9]{0,8})){2}", text),
            f"expected numeric x.y.z version, got {text!r}")
    return tuple(map(int, text.split(".")))


def relative(name):
    require(isinstance(name, str) and len(name.encode()) <= 512 and name.isprintable()
            and "\\" not in name and ":" not in name and not {"", ".", ".."}.intersection(name.split("/")),
            f"invalid relative path: {name!r}")
    return name


def core_key(core):
    version(core["version"])
    require(re.fullmatch(r"libpgs_core_[0-9a-f]{16}\.so\." + re.escape(core["version"]), core["soname"]),
            "invalid pgs_core SONAME")
    return core["soname"]


def check_manifest(info):
    app = identifier(info["id"])
    version(info["version"])
    require(info["package"] == f"com.pgsapp.{app}.service", f"{app}: D-Bus name mismatch")
    for language in ("en", "zh-cn"):
        name = info["name"][language]
        require(isinstance(name, str) and name.isprintable() and 0 < len(name) <= 128, "invalid app name")
    require(type(info["index"]) is int and isinstance(info["author"], str) and info["author"], "bad metadata")
    paths = info["paths"]
    require(paths["executable"] == "pgs_" + app, "entry point mismatch")
    relative(paths["config"])
    require(relative(paths["defaults"]).startswith("resources/"), "invalid factory path")
    if "hardware" in paths:
        require(relative(paths["hardware"]).startswith("resources/") and paths["hardware"] != paths["defaults"],
                "hardware policy must be separate")
    require(set(info["dependencies"]) == {"pgs_core"}, "unsupported runtime dependency")
    core_key(info["dependencies"]["pgs_core"])


def sha256(path):
    with path.open("rb") as fp:
        return stream_hash(fp)


def stream_hash(fp):
    digest = hashlib.sha256()
    for chunk in iter(lambda: fp.read(BLOCK), b""):
        digest.update(chunk)
    return digest.hexdigest()


def elf_tags(path):
    """Read ARM ELF32 dynamic tags without executing the payload or requiring binutils on the screen."""
    def check(ok):
        require(ok, f"{path.name}: expected ARM Linux hard-float ELF with valid dynamic tags")

    check(path.is_file() and not path.is_symlink() and 52 <= path.stat().st_size <= UNPACK_LIMIT)
    with path.open("rb") as fp, mmap.mmap(fp.fileno(), 0, access=mmap.ACCESS_READ) as data:
        header = struct.unpack_from("<16sHHIIIIIHHHHHH", data)
        check(header[0][:7] == b"\x7fELF\x01\x01\x01" and header[1] in (2, 3) and header[2] == 40 and header[7] & 0x400)
        phoff, entsize, count = header[5], header[9], header[10]
        check(entsize == 32 and 0 < count <= 256 and phoff + count * 32 <= len(data))
        loads, tags = [], []
        for i in range(count):
            kind, offset, addr, _, size, _, _, _ = struct.unpack_from("<8I", data, phoff + i * 32)
            check(offset + size <= len(data))
            if kind == 1:  # PT_LOAD
                loads.append((addr, offset, size))
            if kind == 2:  # PT_DYNAMIC
                check(size <= 65536 and size % 8 == 0)
                for tag, value in struct.iter_unpack("<II", data[offset:offset + size]):
                    if tag == 0:
                        break
                    tags.append((tag, value))
        strings = dict(tags)
        check(5 in strings and 10 in strings)
        start, length = strings[5], strings[10]
        base = next((off + start - addr for addr, off, n in loads if addr <= start and start + length <= addr + n), None)
        check(base is not None)
        result = {}
        for tag, value in tags:
            if tag in (1, 14, 15, 29):  # NEEDED, SONAME, RPATH, RUNPATH
                end = data.find(b"\0", base + value, min(base + length, base + value + 1024))
                check(end >= 0)
                result.setdefault(tag, []).append(data[base + value:end].decode())
        return result


def check_library(path, core):
    require(elf_tags(path).get(14) == [core_key(core)], "runtime ELF SONAME mismatch")


def check_bundle(bundle, info, legacy_id=None):
    stored = load(bundle / "info.json", 65536)
    if legacy_id:
        stored.setdefault("id", legacy_id)
    check_manifest(info)
    paths = info["paths"]
    app = info["id"]
    require(stored == info, f"{app}: package differs from signed manifest")
    service = bundle / info["package"]
    expected = (f"[D-BUS Service]\nName=com.pgsapp.{app}\n"
                f"Exec=/usr/lib/pgs/apps/{app}/pgs_{app}\n")
    require(service.stat().st_size < 1024 and service.read_text() == expected, "invalid D-Bus activation file")
    with (bundle / "icon.png").open("rb") as icon:
        require(icon.read(8) == b"\x89PNG\r\n\x1a\n" and icon.read(8)[4:] == b"IHDR"
                and struct.unpack(">II", icon.read(8)) == (96, 96), "expected 96x96 PNG icon")
    factory = bundle / paths["defaults"]
    require(0 < factory.stat().st_size <= 65536, "invalid factory template")
    if paths["config"].endswith(".json"):
        load(factory, 65536)
    elif Path(paths["config"]).name == "current":
        ref = factory.read_text().strip()
        require(ref.startswith("app:resources/") and (bundle / relative(ref[4:])).is_file(), "invalid default selection")
    if "hardware" in paths:
        load(bundle / paths["hardware"], 65536)
    core = info["dependencies"]["pgs_core"]
    tags = elf_tags(bundle / paths["executable"])
    require([item for item in tags.get(1, []) if item.startswith("libpgs_core")] == [core["soname"]],
            "application ELF dependency mismatch")
    slot = "libs/pgs_core/" + core["version"]
    require(tags.get(15, []) + tags.get(29, []) in ([f"$ORIGIN/../../{slot}"], [f"/usr/lib/pgs/{slot}"]),
            "application ELF search path mismatch")


def check_asset(asset, suffix):
    name = asset["file"]
    require(re.fullmatch(r"[a-zA-Z0-9_][a-zA-Z0-9._-]{0,230}" + re.escape(suffix), name), "invalid asset filename")
    require(re.fullmatch("[0-9a-f]{64}", asset["sha256"]), "invalid SHA-256")
    for key, limit in (("bytes", PACKAGE_LIMIT), ("unpacked_bytes", UNPACK_LIMIT)):
        require(type(asset[key]) is int and 0 < asset[key] <= limit, f"invalid {key} for {name}")
    url = urlsplit(asset["url"])
    require(asset["url"] == name or (url.scheme == "https" and url.hostname and not url.username
            and url.path.endswith("/" + name) and not url.fragment), "invalid package URL")


def check_index(index, source):
    require(index["format"] == FORMAT and index["target"] == TARGET, "incompatible catalog format or target")
    require(index["source"] == source_id(source), "source identity mismatch")
    require(type(index["revision"]) is int and index["revision"] > 0, "invalid catalog revision")
    apps, libs = {}, {}
    for lib in index["libraries"]:
        require(lib["id"] == "pgs_core", "unsupported library")
        key = core_key(lib)
        require(key not in libs, f"duplicate library: {key}")
        check_asset(lib["asset"], ".pgslib")
        libs[key] = lib
    for entry in index["apps"] + index.get("history", []):
        info = entry["manifest"]
        check_manifest(info)
        key = (info["id"], info["version"])
        require(key not in apps, "duplicate app version")
        check_asset(entry["asset"], ".pgsapp")
        require(core_key(info["dependencies"]["pgs_core"]) in libs, f"{info['id']}: missing library in catalog")
        apps[key] = entry
    return apps, libs


def signing_bytes(index):
    return canonical({k: v for k, v in index.items() if k != "signature"})


def sign(record, key):
    with tempfile.TemporaryDirectory() as directory:
        body = Path(directory) / "signed"
        body.write_bytes(signing_bytes(record))
        signature = openssl("pkeyutl", "-sign", "-rawin", "-inkey", key, "-in", body)
    require(len(signature) == 64, "expected an Ed25519 signing key")
    record["signature"] = base64.b64encode(signature).decode("ascii")


def openssl(*args):
    proc = subprocess.run(["openssl", *map(str, args)], capture_output=True, timeout=15, stdin=subprocess.DEVNULL)
    require(proc.returncode == 0, f"OpenSSL {args[0]} failed: {proc.stderr.decode(errors='replace')[:240]}")
    return proc.stdout


def verify(index, public_key):
    signature = base64.b64decode(index["signature"], validate=True)
    require(len(signature) == 64, "invalid Ed25519 signature")
    with tempfile.TemporaryDirectory() as folder:
        path = Path(folder)
        (path / "key.pem").write_text(public_key)
        (path / "signature").write_bytes(signature)
        (path / "signed").write_bytes(signing_bytes(index))
        openssl("pkeyutl", "-verify", "-rawin", "-pubin", "-inkey", path / "key.pem",
                "-sigfile", path / "signature", "-in", path / "signed")
