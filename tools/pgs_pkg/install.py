"""Unpack verified PGS payloads beside their destination; never unpack into a live tree."""
import contextlib
import ctypes
import hashlib
import json
import os
import shutil
import stat
import tempfile
import zipfile
from pathlib import Path

from .formats import (BLOCK, FILE_LIMIT, canonical, check_bundle, check_library, core_key, identifier,
                      load, relative, require, sha256, source_id, stream_hash, version)


def directory(path, mode=0o755):
    if not path.exists():
        directory(path.parent, mode)
        path.mkdir(mode=mode, exist_ok=True)
    require(not path.is_symlink() and path.is_dir(), f"not a directory: {path}")
    return path


def sync_dir(path):
    fd = os.open(path, os.O_RDONLY | os.O_DIRECTORY | os.O_NOFOLLOW)
    try:
        os.fsync(fd)
    finally:
        os.close(fd)


def exchange(left, right):
    # Linux renameat2: the launcher sees the old or the new directory, never a gap.
    libc = ctypes.CDLL(None, use_errno=True)
    swap = libc.renameat2
    swap.argtypes = [ctypes.c_int, ctypes.c_char_p, ctypes.c_int, ctypes.c_char_p, ctypes.c_uint]
    swap.restype = ctypes.c_int
    if swap(-100, os.fsencode(left), -100, os.fsencode(right), 2):
        raise OSError(ctypes.get_errno(), "atomic package switch failed")


def tree_id(folder):
    """Pin even factory versions without origin metadata, including their assets."""
    if not os.path.lexists(folder):
        return ""
    require(folder.is_dir() and not folder.is_symlink(), "unexpected application slot")
    digest = hashlib.sha256()
    for file in sorted(folder.rglob("*")):
        mode = file.lstat().st_mode
        if stat.S_ISDIR(mode):
            continue
        require(stat.S_ISREG(mode), "unexpected file in application slot")
        digest.update(canonical([str(file.relative_to(folder)), mode, sha256(file)]))
    return digest.hexdigest()


@contextlib.contextmanager
def verified_archive(archive, asset):
    # Hold the same descriptor between verification and decompression.
    with os.fdopen(os.open(archive, os.O_RDONLY | os.O_NOFOLLOW | os.O_NONBLOCK), "rb") as fp:
        st = os.fstat(fp.fileno())
        require(stat.S_ISREG(st.st_mode) and st.st_size == asset["bytes"] and stream_hash(fp) == asset["sha256"],
                "package changed after download")
        with zipfile.ZipFile(fp) as package:
            yield package


def checked_members(package, asset, info, soname):
    entries = package.infolist()
    require(0 < len(entries) <= FILE_LIMIT, "invalid ZIP entry count")
    require(sum(e.file_size for e in entries) == asset["unpacked_bytes"], "unpacked size mismatch")
    names = set()
    files = []
    for entry in entries:
        name = relative(entry.filename)
        require(name == entry.orig_filename and name not in names, "duplicate or ambiguous archive path")
        names.add(name)
        require(stat.S_ISREG(entry.external_attr >> 16) and not entry.flag_bits & 1
                and entry.compress_type in (zipfile.ZIP_STORED, zipfile.ZIP_DEFLATED), "invalid archive member")
        mode = 0o644
        if info:
            paths = info["paths"]
            require(name in ("icon.png", "info.json", info["package"], paths["executable"])
                    or name.startswith("resources/"), f"unexpected entry: {name}")
            if name == paths["executable"]:
                mode = 0o755
            elif name in (paths["defaults"], paths.get("hardware")):
                mode = 0o444
        else:
            require(name == soname, "unexpected library file")
        files.append((entry, mode))
    for name in names:
        require(all(str(parent) not in names for parent in Path(name).parents), "file used as directory")
    return files


def preflight(archive, asset, *, info=None, core=None):
    """Check the same bundle and ELF contract as installation, without extracting."""
    with verified_archive(archive, asset) as package:
        soname = core_key(core) if core else None
        checked_members(package, asset, info, soname)
        root = zipfile.Path(package)
        if info:
            check_bundle(root, info)
        else:
            check_library(root / soname, core)


def unpack(archive, asset, dest, *, info=None, soname=None):
    require(shutil.disk_usage(dest).free >= asset["unpacked_bytes"] + (1 << 20), "insufficient install space")
    with verified_archive(archive, asset) as package:
        for entry, mode in checked_members(package, asset, info, soname):
            file = dest / entry.filename
            file.parent.mkdir(parents=True, exist_ok=True)
            with package.open(entry) as src, file.open("xb") as dst:
                shutil.copyfileobj(src, dst, BLOCK)
                require(dst.tell() == entry.file_size, "truncated archive member")
                os.fchmod(dst.fileno(), mode)
                dst.flush()
                os.fsync(dst.fileno())
    for folder, _, _ in os.walk(dest, topdown=False):
        os.chmod(folder, 0o755)
        sync_dir(folder)


class Packages:
    def __init__(self, root):
        self.share = root / "usr/lib/pgs"
        self.apps = self.share / "apps"
        self.system_ids = self.share / ".system-apps"
        self.services = root / "usr/share/dbus-1/services"

    def installed(self, app):
        live = self.apps / identifier(app)
        require(not live.is_symlink(), "unexpected application link")
        if not live.exists():
            return None
        info = load(live / "info.json", 65536)
        require(info.get("id", app) == app and info["package"] == f"com.pgsapp.{app}.service", "wrong installed ID")
        return info

    def runtime(self, core):
        name = core_key(core)
        return self.share / "libs/pgs_core" / core["version"] / name

    def has_runtime(self, core):
        path = self.runtime(core)
        if not path.exists():
            return False
        check_library(path, core)
        return True

    def install_runtime(self, lib, archive):
        if self.has_runtime(lib):
            return
        path = self.runtime(lib)
        directory(path.parent)
        with tempfile.TemporaryDirectory(dir=path.parent, prefix=".new-") as tmp:
            unpack(archive, lib["asset"], Path(tmp), soname=path.name)
            candidate = Path(tmp) / path.name
            check_library(candidate, lib)
            os.link(candidate, path)  # never replace an existing slot
            sync_dir(path.parent)

    def register(self, app):
        directory(self.services)
        link = self.services / f"com.pgsapp.{app}.service"
        target = f"../../../lib/pgs/apps/{app}/{link.name}"
        if link.is_symlink():
            require(os.readlink(link) == target, f"foreign D-Bus registration: {link.name}")
            return None
        link.symlink_to(target)
        return link

    def origin(self, app):
        path = self.apps / identifier(app) / ".pgs-origin.json"
        if not path.exists():
            return {}
        return load(path, 4096)

    def is_system(self, app):
        # The manifest author is untrusted. Factory bundles have no origin;
        # preserve that boundary across successive developer updates.
        if os.path.lexists(self.system_ids / identifier(app)):
            return True
        if not self.installed(app):
            return False
        origin = self.origin(app)
        if origin.get("source") in (None, "builtin", "official") or origin.get("system_app") is True:
            return True
        # During migration the only remaining evidence may be a factory or
        # official rollback slot created before the system_app marker existed.
        for prefix in (".previous-", ".original-"):
            previous = self.apps / (prefix + app)
            if not os.path.lexists(previous):
                continue
            require(previous.is_dir() and not previous.is_symlink(), "bad backup slot")
            record = previous / ".pgs-origin.json"
            old = load(record, 4096) if record.exists() else {}
            if old.get("source") in (None, "builtin", "official") or old.get("system_app") is True:
                return True
        return False

    def original_slot(self, app):
        """The first dev install already saves the release in .previous.

        Pin that directory separately only when the next swap needs its slot.
        This also recognizes pre-upgrade devices without a second copy.
        """
        current = self.installed(app)
        pinned = self.apps/(".original-"+app)
        if not current or not current["version"].endswith("-dev"):
            require(not os.path.lexists(pinned), "unexpected original backup")
            return None
        slot = pinned if os.path.lexists(pinned) else self.apps/(".previous-"+app)
        if os.path.lexists(slot):
            require(slot.is_dir() and not slot.is_symlink(), "bad original slot")
            saved = load(slot/"info.json", 65536)
            version(saved["version"])
            if not saved["version"].endswith("-dev"):
                return slot
        require(slot != pinned and "original" not in self.origin(app), "missing original backup")
        return None

    def original_record(self, app, slot, *, verify):
        """Never derive the original publisher from its author or its filename."""
        require(slot.is_dir() and not slot.is_symlink(), "bad original slot")
        info = load(slot/"info.json", 65536)
        info.setdefault("id", app)
        version(info["version"])
        require(info["id"] == identifier(app) and info["package"] == f"com.pgsapp.{app}.service"
                and not info["version"].endswith("-dev"), "wrong original application")
        record = slot/".pgs-origin.json"
        source = source_id(load(record, 4096)["source"]) if record.exists() else "builtin"
        result = dict(version=info["version"], source=source)
        if verify:
            check_bundle(slot, info, legacy_id=app)
            core = info["dependencies"]["pgs_core"]
            require(self.has_runtime(core), "missing original runtime")
            result.update(tree=tree_id(slot), runtime=sha256(self.runtime(core)))
        if slot != self.apps/app:
            pin = self.origin(app).get("original")
            require(pin is None or isinstance(pin, dict) and all(pin.get(k) == v for k, v in result.items()),
                    "original backup changed")
        return result

    def _activate_release(self, app, original, tmp, candidate=None):
        """Normalize a protected release before restoring it or installing a release.

        If interrupted before the exchange the release is still discoverable
        in either .original or .previous, never inside a disposable directory.
        """
        previous = self.apps/(".previous-"+app)
        live = self.apps/app
        selected = candidate if candidate is not None else previous
        if original == previous:
            exchange(selected, live)
            return
        discard = tmp/"old-dev"
        require(not previous.is_symlink() and (not previous.exists() or previous.is_dir()), "bad rollback slot")
        if previous.exists():
            previous.rename(discard)
        try:
            original.rename(previous)
            sync_dir(self.apps)
            exchange(selected, live)
        except OSError:
            if not original.exists():
                previous.rename(original)
            if discard.exists():
                discard.rename(previous)
            sync_dir(self.apps)
            raise

    def restore(self, app):
        require(identifier(app) != "menu", "cannot restore desktop")
        original = self.original_slot(app)
        require(original is not None, "no original release")
        self.original_record(app, original, verify=True)
        self.register(app)
        with tempfile.TemporaryDirectory(dir=self.apps, prefix=".restore-") as tmp:
            self._activate_release(app, original, Path(tmp))
            sync_dir(self.apps)
            sync_dir(self.services)

    def install(self, entry, archive, lib, runtime_archive, origin):
        info = entry["manifest"]
        app = identifier(info["id"])
        live = self.apps / app
        previous = self.apps / (".previous-" + app)
        directory(self.apps)
        require(not previous.is_symlink() and (not previous.exists() or previous.is_dir()), "bad rollback slot")
        dev = info["version"].endswith("-dev")
        original = self.original_slot(app)
        current = self.installed(app)
        protect = live if dev and current and not current["version"].endswith("-dev") else original
        if protect:
            saved = self.original_record(app, protect, verify=True)
            if dev:
                origin = dict(origin, original=saved)
        with tempfile.TemporaryDirectory(dir=self.apps, prefix=".incoming-") as tmp:
            new = Path(tmp) / "bundle"
            new.mkdir()
            unpack(archive, entry["asset"], new, info=info)
            check_bundle(new, info)
            # Device-owned metadata travels with the directory on rollback.
            # Never accept a claim of first-party provenance from the ZIP.
            if self.is_system(app):
                origin = dict(origin, system_app=True)
            with (new / ".pgs-origin.json").open("x") as fp:
                json.dump({**origin, "sha256": entry["asset"]["sha256"], "version": info["version"]}, fp)
                fp.flush()
                os.fsync(fp.fileno())
            sync_dir(new)
            self.install_runtime(lib, runtime_archive)
            link = self.register(app)
            try:
                if original and not dev:
                    # An explicit release upgrade replaces the dev build, not
                    # the user's release. Keep the latter as normal rollback.
                    self._activate_release(app, original, Path(tmp), new)
                elif live.exists():
                    require(not live.is_symlink() and live.is_dir(), "bad installation directory")
                    # Put the candidate in the rollback slot before exchanging it.
                    # After the switch that same slot holds the last running version.
                    old = self.apps/(".original-"+app) if original == previous else Path(tmp)/"discard"
                    if previous.exists():
                        previous.rename(old)
                        if original == previous:
                            sync_dir(self.apps)
                    try:
                        new.rename(previous)
                        exchange(previous, live)
                    except OSError:
                        if previous.exists():
                            previous.rename(new)
                        if old.exists():
                            old.rename(previous)
                        raise
                else:
                    new.rename(live)
            except Exception:
                if link is not None:
                    link.unlink()
                raise
            sync_dir(self.apps)
            sync_dir(self.services)

    def uninstall(self, app):
        """Withdraw only this app's D-Bus entry and slots. Never touch data or shared libs."""
        require(identifier(app) != "menu" and self.installed(app), "not removable")
        require(not self.original_slot(app), "restore the original release before removing it")
        live, old = self.apps/app, self.apps/(".previous-"+app)
        require(not old.is_symlink() and (not old.exists() or old.is_dir()), "bad rollback slot")
        directory(self.services)
        link = self.services/f"com.pgsapp.{app}.service"
        expected = f"../../../lib/pgs/apps/{app}/{link.name}"
        registered = os.path.lexists(link)
        require(not registered or link.is_symlink() and os.readlink(link) == expected, "foreign service")
        if self.is_system(app):
            # An uninstall must not turn a protected ID into an unclaimed new
            # application under an existing developer's allow-new policy.
            directory(self.system_ids)
            marker = self.system_ids/app
            if not os.path.lexists(marker):
                with marker.open("xb"):
                    pass
                sync_dir(self.system_ids)
                sync_dir(self.share)
        with tempfile.TemporaryDirectory(dir=self.apps, prefix=".removing-") as tmp:
            removed = Path(tmp)
            if registered:
                link.unlink()
            try:
                if old.exists():
                    old.rename(removed/"previous")
                live.rename(removed/"live")
            except OSError:
                if (removed/"previous").exists():
                    (removed/"previous").rename(old)
                if registered:
                    link.symlink_to(expected)
                raise
            sync_dir(self.services)
            sync_dir(self.apps)

    def rollback_info(self, app, *, expected=None):
        current = self.installed(app)
        require(current, "not installed")
        previous = self.apps / (".previous-" + app)
        require(previous.is_dir() and not previous.is_symlink(), "no previous version")
        if self.original_slot(app) == previous:
            self.original_record(app, previous, verify=True)
        info = load(previous / "info.json", 65536)
        info.setdefault("id", app)  # First-generation bundles used the directory name.
        require(info["id"] == app, "wrong rollback package")
        # The UI's preflight happens before this process takes the install lock.
        if expected is not None:
            require(expected == f"{app}:{current['version']}:{info['version']}", "rollback versions changed")
        check_bundle(previous, info, legacy_id=app)
        require(self.has_runtime(info["dependencies"]["pgs_core"]), "missing rollback dependency")
        return info

    def rollback(self, app, *, expected=None):
        info = self.rollback_info(app, expected=expected)
        self.register(app)
        exchange(self.apps / (".previous-" + app), self.apps / app)
        sync_dir(self.apps)
        return info["version"]
