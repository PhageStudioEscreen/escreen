"""Build the default or explicitly selected release ARM targets and test the resulting clean install tree."""
import argparse
import json
import os
from pathlib import Path
import subprocess
import sys
import time
import tempfile

root = Path(__file__).resolve().parents[2]
os.chdir(root)
sys.path.insert(0, str(root / "tools"))
from escreen_cli.appcheck import check_staged
from pgs_pkg import formats

work = Path(os.environ["RUNNER_TEMP"]) / "escreen"
stage = work / "stage"
sdk = Path(os.environ["ESCREEN_BR_OUTPUT"]).resolve(strict=True)
tools = sdk / "host/bin"
cc = tools / "arm-buildroot-linux-gnueabihf-gcc"
cmake = tools / "cmake"
summary = Path(os.environ["GITHUB_STEP_SUMMARY"])


def report(line):
    print(line, flush=True)
    with summary.open("a") as out:
        print(line, file=out)


def run(*args, **kwargs):
    subprocess.run(args, check=True, **kwargs)


def configure(selected, build):
    # Ask CMake for the resolved targets, including all distinct core profiles.
    # Normal CI still takes its defaults from CMake, never the release catalog.
    work.mkdir()
    api = build / ".cmake/api/v1"
    (api / "query").mkdir(parents=True)
    (api / "query/codemodel-v2").touch()
    run(cc, "--version")
    run(cmake, "--version")
    run("make", "configure", f"BUILD_DIR={build}", f"CMAKE={cmake}", f"CC={cc}",
        f"STAGING_DIR={sdk / 'staging'}", "PREFIX=/usr", "PGS_APPS=" + " ".join(selected),
        "PGS_BUILD_SETTINGSD=ON", "PGS_PREINSTALL=OFF",
        "CFLAGS=-ffile-prefix-map=" + str(root) + "=.")
    reply = api / "reply"

    def read(file):
        return json.loads((reply / file).read_text())

    index = read(next(reply.glob("index-*.json")))
    model = read(index["reply"]["codemodel-v2"]["jsonFile"])
    targets = [read(entry["jsonFile"]) for entry in model["configurations"][0]["targets"]]
    libs = [t for t in targets if t["type"] == "SHARED_LIBRARY"]
    apps = [t for t in targets if t["type"] == "EXECUTABLE" and t["name"].startswith("pgs_")]
    if not apps:
        sys.exit("CMake did not configure any default apps")
    required = {"pgs-settingsd", "pgs-session", "pgs-radio"}
    services = [t for t in targets if t["name"] in required and t["type"] == "EXECUTABLE"]
    missing = required - {t["name"] for t in services}
    if missing:
        sys.exit("Missing service targets: " + ", ".join(sorted(missing)))
    return libs, apps, services


def compile_all(targets, build):
    failures = []
    report("\n| Target | Result | Seconds | Bytes |\n|---|---|---:|---:|")
    for target in targets:
        name = target["name"]
        print(f"::group::{name}", flush=True)
        start = time.monotonic()
        result = subprocess.run([cmake, "--build", build, "--parallel", os.getenv("PGS_JOBS", "4"),
                                 "--target", name])
        print("::endgroup::")
        binary = build / target["artifacts"][0]["path"]
        ok = result.returncode == 0 and binary.is_file()
        if not ok:
            failures.append(name)
            print(f"::error::Build failed: {name}")
        size = binary.stat().st_size if ok else "—"
        report(f"| {name} | {'PASS' if ok else 'FAIL'} | {time.monotonic() - start:.1f} | {size} |")
    if failures:
        sys.exit("Failed targets: " + ", ".join(failures))


def check_display_readers(names):
    # The UART keyboard also carries POWER. A build without the LVGL
    # dequeue filter or with a game bypassing it must not ship as wake-safe.
    share = stage / "usr/lib/pgs"
    checked = set()

    def symbols(path):
        return subprocess.check_output([tools / "arm-linux-readelf", "-W", "--dyn-syms", path],
                                       env=dict(os.environ, LC_ALL="C"), text=True)

    for name in names:
        app = share / "apps" / name
        dependency = json.loads((app / "info.json").read_text())["dependencies"]["pgs_core"]
        core = share / "libs/pgs_core" / dependency["version"] / dependency["soname"]
        if core not in checked:
            table = symbols(core)
            if ("__wrap_libinput_get_event" not in table or "__real_libinput_get_event" in table
                    or "pgs_wake_foreground" not in table):
                sys.exit(f"Missing input protection in {core.name}")
            checked.add(core)
        if name in ("nes", "sushi") and "pgs_input_next_key" not in symbols(app / ("pgs_" + name)):
            sys.exit(f"{name} does not use the wake-aware key reader")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--release", action="store_true", help="build the independent release.json selection")
    args = parser.parse_args()
    if not args.release:
        return build_and_check(work / "build", False)
    # CMake rewrites the build RPATH on install but leaves its allocated
    # bytes in .dynstr. Preserve the original ARM release directory width
    # across runners, without sharing a path or editing a linked binary.
    with tempfile.TemporaryDirectory(prefix="pgs-ci", dir="/tmp") as scratch:
        build = Path(scratch).resolve() / "escreen/build"
        if len(os.fsencode(build)) != 33:
            sys.exit("Unexpected ARM release build path width; check /tmp and the runner")
        build_and_check(build, True)


def build_and_check(build, release):
    selected = {}
    if release:
        from release_manifest import selection, check_stage
        selected = selection()
        report("Release selection: " + ", ".join(selected))
    libs, apps, services = configure(selected, build)
    report("### RK3506 Linux ARMHF")
    report("Buildroot config SHA-256: " + os.getenv("ESCREEN_BR_CONFIG_SHA256", "unavailable"))
    compile_all(libs + apps + services, build)
    run(cmake, "--install", build, "--strip", env=dict(os.environ, DESTDIR=str(stage)))
    if release:
        check_stage(stage, selected)
    daemons = [stage / "usr/sbin" / t["name"] for t in services]
    for path in ("etc/pgs/defaults.json", "etc/pgs/hardware.json", "etc/dbus-1/system.d/com.pgs.Settings1.conf",
                 "etc/init.d/S31pgs-settingsd", "etc/init.d/S41pgs-radio"):
        if not (stage / path).is_file():
            sys.exit(f"Missing settings component: {path}")
    binaries = list(daemons)
    hardware = json.loads((stage / "etc/pgs/hardware.json").read_text())
    if hardware.get("keyboard") != {"version": 1, "allow_queries": True}:
        sys.exit("Release image lacks the keyboard query policy")
    if (stage / "etc/dbus-1/system.d/com.pgs.Settings1.conf").read_bytes() != (
            root / "services/settingsd/dbus/com.pgs.Settings1.conf").read_bytes():
        sys.exit("Installed settings bus policy is out of date")
    for app in ("setting", "keyboard"):
        if any(t["name"] == "pgs_" + app for t in apps):
            binaries.append(stage / "usr/lib/pgs/apps" / app / ("pgs_" + app))
    for binary in binaries:
        elf = subprocess.check_output([tools / "arm-linux-readelf", "-hd", binary],
                                      env=dict(os.environ, LC_ALL="C"), text=True)
        if "ARM" not in elf or "libgio-2.0.so" not in elf:
            sys.exit(f"Wrong architecture or no GIO: {binary}")
        if b"PGS_TEST_" in binary.read_bytes():
            sys.exit(f"Test hooks in release settings component: {binary}")
        if binary in daemons and ("libcjson.so" not in elf or any(x in elf for x in ("libpgs_core", "libdrm", "liblvgl"))):
            sys.exit(f"Unexpected daemon dependencies: {binary}")
    names = [t["name"].removeprefix("pgs_") for t in apps]
    if set(names) != {p.name for p in (stage / "usr/lib/pgs/apps").iterdir()}:
        sys.exit("Installed app set differs from CMake defaults")
    run(sys.executable, "sim/tools/test_pgs_install.py", stage, *names)
    # Use the same byte-for-byte check as pgs check --root. No Pillow, SDK
    # discovery or host formatter is needed inside the ARM worker.
    for name in names:
        app = root / "apps" / name
        try:
            check_staged(app, stage, formats.load(app / "base/info.json", 65536))
        except (OSError, ValueError, KeyError, TypeError) as exc:
            sys.exit(f"APP-11: {name}: {exc}")
    check_display_readers(names)
    if release:
        run(sys.executable, "sim/tools/test_pgs_publish.py", stage, next(iter(selected)))
    if "setting" in names:  # the package-manager fixtures use the installed settings bundle
        for test in ("packages", "local", "versions"):
            run(sys.executable, f"sim/tools/test_pgs_{test}.py", stage)
    report("\nInstallation and package checks passed: " + ", ".join(names))


if __name__ == "__main__":
    main()
