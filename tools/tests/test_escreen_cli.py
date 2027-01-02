"""Host CLI tests, without an SDK, USB device, live profile or developer key."""
import hashlib
import json
import os
from pathlib import Path
import shutil
import subprocess
import sys
import tempfile
import unittest
import zipfile

ROOT = Path(__file__).resolve().parents[2]
CLI = ROOT / "tools/escreen"
STATION = "program-" + "a"*64
HANDLE = "1200:" + "b"*32
TARGET = ["--station", STATION, "--program", HANDLE, "--board", "same", "--session", "example"]

# A subprocess rather than a mocked adapter: check what actually crosses the CLI boundary.
CLIENT = r'''
import hashlib, json, os, sys
from pathlib import Path
root = Path(__file__).parent
settings = json.loads((root/"reply.json").read_text())
args = sys.argv[1:]
assert os.environ["RKCTL_PROFILE"] == os.devnull and "RKCTL_HOME" not in os.environ
assert "--station" not in args and "--json" in args
if args == ["--json", "capabilities"]:
    op = "capabilities"
else:
    assert args[:5] == ["--json", "--program", "1200:"+("b"*32), "--board=same", "--session=example"]
    args = args[5:]
    op = args[0] if args[0]=="doctor" else ".".join(args[:2])
with (root/"calls").open("a") as fp:
    print(op, file=fp)
print("PRIVATE_DIAGNOSTIC", file=sys.stderr)
if settings.get("bad") == op:
    print("PRIVATE_DIAGNOSTIC")
    sys.exit(0)
if op == "capabilities":
    result = dict(program=settings.get("program",1), files=1, deploy=1)
elif op == "doctor":
    scope = settings.get("scope","version")
    result = dict(board="same", system=settings.get("system","win32"),
                  program=dict(id=settings.get("id","b"*32), scope=scope, directory="/tmp/boardduet", max_bytes=67108864),
                  profile=dict(model="ESCREEN 1.91‘", soc=settings.get("soc","RK3506"), storage="eMMC"),
                  workspace=dict(board="same",adb="PRIVATE_DEVICE"), capabilities=["devices.list","adb.version",
                        "adb.pull","adb.push","transfer.request","job.find","deploy.list",
                        "deploy.plan","deploy.submit","deploy.receipt"], secret="PRIVATE_DIAGNOSTIC")
elif op.startswith("deploy."):
    result = settings["deployment"]
elif op == "devices.list":
    result = {"adb": settings.get("rows",[dict(id="PRIVATE_DEVICE",state="device")])}
elif op == "adb.version":
    result = {"text":"6.1.test\n"}
elif op in ("adb.pull","adb.push","job.find"):
    assert "--request-id=test-01" in args
    data = b"\x00\xffraw\r\n"
    remote = "/tmp/boardduet/frame.bin"
    if op=="adb.push":
        data = Path(args[2]).read_bytes()
        remote=args[3]
    if op=="adb.pull" and "--submit-only" not in args:
        Path(args[3]).write_bytes(data)
    result = dict(kind="transfer", request_id="test-01", job_id="d"*32,
                  board="same",target="PRIVATE_DEVICE",path=remote,direction="push" if op=="adb.push" else "pull",
                  size=len(data),sha256=settings.get("sha",hashlib.sha256(data).hexdigest()),
                  state="pending" if "--submit-only" in args else "succeeded")
else:
    raise AssertionError(op)
if settings.get("fail")==op:
    print(json.dumps(dict(v=1,ok=False,code="GRANT_EXPIRED",error="PRIVATE_DIAGNOSTIC")))
    sys.exit(2)
reply = dict(v=1,ok=True,board="same",result=result,program_id="b"*32,session="example")
if op=="adb.pull": reply["session"]=settings.get("session","example")
if not settings.get("legacy"):
    reply["station"]=settings.get("station","program-"+"a"*64)
print(json.dumps(reply))
'''


class HostCommands(unittest.TestCase):
    def setUp(self):
        tmp = tempfile.TemporaryDirectory(prefix="pgs test ")
        self.addCleanup(tmp.cleanup)
        self.folder = Path(tmp.name)
        self.client = self.folder / "test client.py"
        self.client.write_text(CLIENT)
        self.env = dict(os.environ, PGS_RKCTL_REMOTE=str(self.client), RKCTL_HOME="PRIVATE_HOME",
                        RKCTL_PROFILE="PRIVATE_PROFILE", RK_BOARD="other", RK_SESSION="other")
        self.configure()

    def configure(self, **kwargs):
        (self.folder/"reply.json").write_text(json.dumps(kwargs))
        (self.folder/"calls").write_text("")

    def calls(self):
        return (self.folder/"calls").read_text().splitlines()

    def run_cli(self, *args, error=None, cli=CLI):
        proc = subprocess.run([cli, *args, "--json"], cwd=self.folder, env=self.env, capture_output=True,
                              text=True, timeout=15)
        self.assertEqual(proc.returncode, 2 if error else 0, (proc.stdout, proc.stderr))
        self.assertFalse(proc.stderr)
        self.assertNotIn("PRIVATE_", proc.stdout)
        self.assertNotIn(str(self.folder), proc.stdout)
        reply = json.loads(proc.stdout)
        self.assertEqual(reply["v"], 1)
        self.assertEqual(reply["status"], "error" if error else "ok")
        if error:
            self.assertEqual(reply["errors"][0]["code"], error)
            self.assertTrue(reply["errors"][0]["hint"])
            self.assertEqual(reply["artifacts"], [])
        else:
            self.assertEqual(reply["errors"], [])
        return reply

    def test_no_sdk_or_client_needed_for_discovery(self):
        other = self.folder/"clean"/"tools"
        other.mkdir(parents=True)
        shutil.copy2(CLI, other)
        for name in ("pgs_pkg", "escreen_cli"):
            shutil.copytree(ROOT/"tools"/name, other/name)
        self.assertIn("device status", self.run_cli("capabilities", cli=other/"escreen")["result"]["commands"])
        self.run_cli("doctor", "--device", error="SDK_MISSING", cli=other/"escreen")
        self.assertFalse(self.calls())
        self.assertEqual(self.run_cli("device", "status", *TARGET, cli=other/"escreen")["result"]["system"], "win32")

    def test_host_only_latest_does_not_hide_the_arm_sdk(self):
        project = self.folder/"escreen"
        project.mkdir()
        shutil.copy2(ROOT/"env.sh", project)
        output = self.folder/"sdk/buildroot/output"
        incomplete = output/"host-only"
        (incomplete/"host/bin").mkdir(parents=True)
        latest = output/"latest"
        latest.symlink_to(incomplete)
        full = output/"rockchip_rk3506_pgs"
        for tree in (full, output/"another"):
            tools = tree/"host/bin"
            tools.mkdir(parents=True)
            (tools/"arm-buildroot-linux-gnueabihf-gcc").symlink_to("/bin/true")
            (tools/"cmake").symlink_to("/bin/true")
            (tree/"staging/usr/include").mkdir(parents=True)
            (tree/"staging/usr/lib").mkdir()
        def selected():
            return subprocess.check_output(["bash", "-c", 'source "$0" >/dev/null && echo "$ESCREEN_BR_OUTPUT"',
                                            project/"env.sh"], text=True).strip()
        self.assertEqual(selected(), str(full))
        self.assertTrue(latest.samefile(incomplete))
        latest.unlink()
        latest.symlink_to(output/"another")
        self.assertEqual(selected(), str(output/"another"))

    def test_pgs_function_preserves_existing_make_commands(self):
        project = self.folder/"escreen"
        tools = self.folder/"sdk/buildroot/output/latest/host/bin"
        project.mkdir()
        tools.mkdir(parents=True)
        shutil.copy2(ROOT/"env.sh", project)
        (project/"tools").symlink_to(ROOT/"tools", target_is_directory=True)
        (tools/"arm-buildroot-linux-gnueabihf-gcc").symlink_to("/bin/true")
        fake = tools/"make"
        fake.write_text('#!/bin/sh\nprintf "%s\\n" "$@"\n')
        fake.chmod(0o700)
        def pgs(*args):
            return subprocess.check_output(["/bin/bash", "-c", 'source "$0" >/dev/null && pgs "$@"',
                                            project/"env.sh", *args], cwd=self.folder, text=True, timeout=10)
        self.assertEqual(pgs("clean", "template").splitlines()[-1], "clean-template")
        self.assertEqual(pgs("install", "DESTDIR=temporary root").splitlines()[-2:], ["install", "DESTDIR=temporary root"])
        self.assertEqual(pgs("template").splitlines()[-1], "template")
        self.assertIn("device status", json.loads(pgs("capabilities", "--json"))["result"]["commands"])
        self.assertIn("device", pgs("--help"))
        self.assertEqual(json.loads(pgs("check", "template", "--json"))["result"]["apps"], ["template"])

    def test_target_mandatory_and_single(self):
        for options in ([], TARGET[2:], TARGET+["--station", "local"], TARGET+["--session", "extra"]):
            self.run_cli("device", "status", *options, error="BAD_ARGUMENTS")
        self.run_cli("device", "status", "--station", "office", *TARGET[2:], error="BAD_TARGET")
        self.run_cli("device", "shell", *TARGET, error="BAD_ARGUMENTS")
        self.assertFalse(self.calls())
        self.env["PGS_RKCTL_REMOTE"] = str(self.folder/"missing")
        self.run_cli("device", "status", *TARGET, error="CLIENT_MISSING")

    def test_no_fallback_or_implicit_version(self):
        for options, error in [({"station":"local"}, "WRONG_STATION"), ({"legacy":True}, "WORKSTATION_INCOMPATIBLE"),
                               ({"program":0}, "CLIENT_INCOMPATIBLE"), ({"bad":"doctor"}, "BAD_REPLY"),
                               ({"id":"c"*32}, "WRONG_GRANT"), ({"soc":"OTHER"}, "UNSUPPORTED_PROFILE"),
                               ({"fail":"doctor"}, "GRANT_EXPIRED")]:
            self.configure(**options)
            self.run_cli("device", "version", *TARGET, error=error)
            self.assertNotIn("devices.list", self.calls())
            self.assertNotIn("adb.version", self.calls())
        self.configure(scope="read")
        self.run_cli("device", "version", *TARGET, error="DENIED")
        self.assertNotIn("adb.version", self.calls())
        self.configure()
        self.assertEqual(self.run_cli("device", "version", *TARGET)["result"]["kernel"], "6.1.test")
        self.assertEqual(self.calls(), ["capabilities", "doctor", "devices.list", "adb.version"])

    def test_combined_modes_use_actual_capabilities_without_consuming_version(self):
        for mode in ("ask", "full"):
            self.configure(scope=mode)
            result = self.run_cli("device", "version", *TARGET)["result"]
            self.assertEqual(result["scope"], mode)
            self.assertTrue(result["can_query_version"] and result["can_request_files"] and result["can_deploy"])
            self.assertFalse(result["can_request_screen"])  # No screen.request or screen.take in the fixture.
            self.assertEqual(self.calls(), ["capabilities", "doctor", "devices.list", "adb.version"])

    def test_bound_is_not_online(self):
        row = dict(id="PRIVATE_DEVICE", state="device")
        for rows, error in [([], "ADB_OFFLINE"), ([dict(row, state="unauthorized")], "ADB_UNAUTHORIZED"),
                            ([row, row], "TARGET_MISMATCH"), ([dict(row, id="unexpected")], "TARGET_MISMATCH")]:
            self.configure(rows=rows)
            self.run_cli("device", "status", *TARGET, error=error)

    def test_deployment_rejects_incomplete_or_contradictory_receipts(self):
        args = ["device", "deploy-receipt", *TARGET, "--request-id", "test-01"]
        plan = dict(pick="launch:clock", app="clock", name="Clock", version="1.0.0", current="1.0.0",
                    source="builtin", token="a"*64, sha256="b"*64, publisher="", required=0,
                    core="libpgs_core_0123456789abcdef.so.0.1.1", install_runtime=False, risks=[])
        row = dict(plan=plan, job_id="c"*32, request_id="test-01", state="succeeded", verified="running",
                   expires=1234, project="")
        for changes in [dict(plan={"token": "a"*64}), dict(plan=dict(plan, pick="launch:another")),
                        dict(plan=dict(plan, version="")), dict(state="rejected"), dict(job_id=""),
                        dict(verified="installed"), dict(plan=dict(plan, pick="install:"+"f"*64), verified="installed")]:
            with self.subTest(changes=changes):
                self.configure(scope="deploy", deployment=dict(row, **changes))
                self.run_cli(*args, error="BAD_REPLY")
                self.assertNotIn("devices.list", self.calls())
        self.configure(scope="deploy", deployment=dict(row, internal="PRIVATE_DIAGNOSTIC"))
        self.assertEqual(self.run_cli(*args)["result"]["deployment"], row)
        plan["risks"] = ["switch_app"]
        self.configure(scope="deploy", deployment=row)
        self.assertEqual(self.run_cli(*args)["result"]["deployment"], row)
        self.configure(scope="deploy", deployment=dict(row, plan=dict(plan, pick="rollback:clock"), verified="installed"))
        self.run_cli(*args, error="BAD_REPLY")

    def test_release_backup_receipt_never_claims_installation(self):
        args = ["device", "deploy-receipt", *TARGET, "--request-id", "test-01"]
        plan = dict(pick="install:"+"b"*64, app="clock", name="Clock", version="1.1.0", current="2.0.0-dev",
                    source="official", token="a"*64, sha256="b"*64, publisher="f"*64, required=120,
                    core="libpgs_core_0123456789abcdef.so.0.1.1", install_runtime=False,
                    risks=["replace_release"], backup_only=True, backup_current="1.0.0")
        row = dict(plan=plan, job_id="c"*32, request_id="test-01", state="succeeded", verified="backed_up",
                   expires=1234, project="")
        self.configure(scope="deploy", deployment=row)
        self.assertEqual(self.run_cli(*args)["result"]["deployment"], row)
        for change in (dict(verified="installed"), dict(plan=dict(plan, risks=["exit_app","replace_release"])),
                       dict(plan=dict(plan, backup_current="1.0.0-dev")), dict(plan=dict(plan, backup_only=False)),
                       dict(plan=dict(plan, current="2.0.0")), dict(plan=dict(plan, risks=[]))):
            self.configure(scope="deploy", deployment=dict(row, **change))
            self.run_cli(*args, error="BAD_REPLY")

    def test_deployment_list_filters_internal_fields_and_checks_each_item(self):
        item = dict(pick="launch:clock", app="clock", name="Clock", version="1.0.0", source="builtin")
        self.configure(scope="deploy", deployment=dict(items=[dict(item, app="other")], skipped=0))
        self.run_cli("device", "deploy-list", *TARGET, error="BAD_REPLY")
        self.configure(scope="deploy", deployment=dict(items=[dict(item, internal="PRIVATE_DIAGNOSTIC")], skipped=0))
        self.assertEqual(self.run_cli("device", "deploy-list", *TARGET)["result"]["deployment"]["items"], [item])

    def test_fetch_publishes_only_confirmed_bytes(self):
        args = ["device", "fetch", *TARGET, "--out", "frame data", "--request-id", "test-01"]
        self.configure(scope="files")
        self.run_cli(*args, "../frame.bin", error="BAD_PATH")
        self.assertNotIn("adb.pull", self.calls())
        path = self.folder/"frame data"
        self.run_cli(*args, "frame.bin", "--submit-only")
        self.assertFalse(path.exists())
        for settings, code in [(dict(session="other"), "WRONG_GRANT"), (dict(sha="e"*64), "BAD_REPLY")]:
            self.configure(scope="files", **settings)
            self.run_cli(*args, "frame.bin", error=code)
            self.assertFalse(path.exists())
        self.configure(scope="files")
        result = self.run_cli(*args, "frame.bin")
        self.assertEqual(path.read_bytes(), b"\x00\xffraw\r\n")
        self.assertEqual(result["artifacts"][0]["sha256"], hashlib.sha256(path.read_bytes()).hexdigest())
        self.run_cli(*args, "frame.bin", error="OUTPUT_EXISTS")
        self.assertEqual(self.calls().count("adb.pull"), 1)
        self.configure(scope="files", rows=[])
        self.run_cli("device", "receipt", *TARGET, "--request-id", "test-01")
        self.assertEqual(self.calls(), ["capabilities", "doctor", "job.find"])

    def test_package_rejects_invalid_app_and_existing_output(self):
        key = self.folder/"not used"
        key.touch()
        options = ["--key", key, "--source", "bench", "--out", self.folder]
        self.run_cli("package", "../menu", *options, error="BAD_ARGUMENTS")
        self.run_cli("package", "template", *options, error="OUTPUT_EXISTS")
        self.assertTrue(self.client.exists())

    def test_stage_requires_original_signed_bytes(self):
        # A metadata-only fixture exercises the existing pgs-pkg verifier.
        # Installation and ARM ELF checks are separate, not claimed here.
        sys.path.insert(0, str(ROOT/"tools"))
        self.addCleanup(sys.path.pop, 0)
        from pgs_pkg import formats, local
        self.configure(scope="files")
        key, public = self.folder/"test.key", self.folder/"test.pub"
        formats.openssl("genpkey", "-algorithm", "Ed25519", "-out", key)
        public.write_bytes(formats.openssl("pkey", "-in", key, "-pubout"))
        app = self.folder/"app file.pgsapp"
        info = formats.load(ROOT/"apps/template/base/info.json")
        core = info["dependencies"]["pgs_core"]
        core["soname"] = "libpgs_core_0123456789abcdef.so."+core["version"]
        lib = dict(id="pgs_core", **core, asset=dict(file="test.pgslib", bytes=1, unpacked_bytes=1, sha256="0"*64))
        with zipfile.ZipFile(app, "w") as bundle:
            bundle.writestr("check", b"1234")
        local.seal(app, info, "bench", lib, 4, key)
        args = ["device", "stage", app, *TARGET, "--public-key", public, "--request-id", "test-01"]
        stage = self.run_cli(*args)["result"]["transfer"]
        self.assertFalse(stage["install_attempted"])
        self.assertEqual(stage["file"], formats.sha256(app)+".pgsapp")
        self.assertEqual(self.calls().count("adb.push"), 1)
        alternate = self.folder/"other.key"
        formats.openssl("genpkey", "-algorithm", "Ed25519", "-out", alternate)
        wrong = self.folder/"wrong.pub"
        wrong.write_bytes(formats.openssl("pkey", "-in", alternate, "-pubout"))
        self.run_cli(*[wrong if value == public else value for value in args], error="BAD_PACKAGE")
        app.write_bytes(b"X"+app.read_bytes()[1:])
        self.run_cli(*args, error="BAD_PACKAGE")
        self.assertEqual(self.calls().count("adb.push"), 1)


if __name__ == "__main__":
    unittest.main()
