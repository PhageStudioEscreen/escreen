"""PGS v1 package contract. Shared by the release builder and the device."""
import base64
import hashlib
import json
import re
import struct
import subprocess
import tempfile
import zipfile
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


def file_size(path):
    # Only use ZIP views after validating the archive member types and names.
    if isinstance(path, zipfile.Path):
        return path.root.getinfo(path.at).file_size
    require(path.is_file() and not path.is_symlink(), f"invalid file: {path}")
    return path.stat().st_size


def load(path, limit=INDEX_LIMIT):
    require(file_size(path) <= limit, f"invalid file: {path.name}")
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
    """Compare the numeric base. Keep the exact label in manifests, slots and signatures."""
    require(isinstance(text, str) and len(text) <= 32
            and re.fullmatch(r"(0|[1-9][0-9]{0,8})(\.(0|[1-9][0-9]{0,8})){2}(-dev)?", text),
            f"expected x.y.z or x.y.z-dev, got {text!r}")
    return tuple(map(int, text.removesuffix("-dev").split(".")))


def development_version(text):
    version(text)
    label = text if text.endswith("-dev") else text+"-dev"
    version(label)
    return label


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


def check_metadata(info):
    """Common fields in source metadata and the generated install manifest."""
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
    version(info["dependencies"]["pgs_core"]["version"])


def check_manifest(info):
    check_metadata(info)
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

    length = file_size(path)
    check(52 <= length <= UNPACK_LIMIT)
    # The same checks work on the signed ZIP and the installed file. Read
    # bounded ranges, never materialize a full application in RAM or on disk.
    with path.open("rb") as fp:
        def read_at(offset, count):
            check(offset + count <= length)
            fp.seek(offset)
            data = fp.read(count)
            check(len(data) == count)
            return data

        header = struct.unpack("<16sHHIIIIIHHHHHH", read_at(0, 52))
        check(header[0][:7] == b"\x7fELF\x01\x01\x01" and header[1] in (2, 3) and header[2] == 40 and header[7] & 0x400)
        phoff, entsize, count = header[5], header[9], header[10]
        check(entsize == 32 and 0 < count <= 256)
        loads, tags = [], []
        for kind, offset, addr, _, size, _, _, _ in struct.iter_unpack("<8I", read_at(phoff, count * 32)):
            check(offset + size <= length)
            if kind == 1:  # PT_LOAD
                loads.append((addr, offset, size))
            if kind == 2:  # PT_DYNAMIC
                check(size <= 65536 and size % 8 == 0)
                for tag, value in struct.iter_unpack("<II", read_at(offset, size)):
                    if tag == 0:
                        break
                    tags.append((tag, value))
        strings = dict(tags)
        check(5 in strings and 10 in strings)
        start, strsize = strings[5], strings[10]
        base = next((off + start - addr for addr, off, n in loads if addr <= start and start + strsize <= addr + n), None)
        check(base is not None)
        # ZIP backwards seeks replay decompression. Visit string offsets once
        # in ascending order, keeping an overlapping read window.
        names = {}
        window, first = b"", 0
        for value in sorted({v for tag, v in tags if tag in (1, 14, 15, 29)}):
            check(value < strsize)
            stop = min(strsize, value + 1024)
            if value >= first + len(window):
                first, window = value, b""
            end = first + len(window)
            window = window[value-first:] + read_at(base + end, stop - end)
            first = value
            check(b"\0" in window)
            names[value] = window.split(b"\0", 1)[0].decode()
        result = {}
        for tag, value in tags:
            if tag in (1, 14, 15, 29):  # NEEDED, SONAME, RPATH, RUNPATH
                result.setdefault(tag, []).append(names[value])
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
    require(file_size(service) < 1024 and service.read_text() == expected, "invalid D-Bus activation file")
    with (bundle / "icon.png").open("rb") as icon:
        require(icon.read(8) == b"\x89PNG\r\n\x1a\n" and icon.read(8)[4:] == b"IHDR"
                and struct.unpack(">II", icon.read(8)) == (96, 96), "expected 96x96 PNG icon")
    factory = bundle / paths["defaults"]
    require(0 < file_size(factory) <= 65536, "invalid factory template")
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
