"""An empty device can enroll one account before its first application exists."""
import base64
import json
import shutil
import subprocess
import unittest

from tools.tests import test_development as dev


class Enrollment(unittest.TestCase):
    def setUp(self):
        self.lab = dev.Grants()
        self.lab.setUp()
        self.addCleanup(self.lab.doCleanups)

    def public(self, prepare=False, ok=True):
        cmd = [dev.TOOLS/"escreen", "developer-key", "--challenge", "4"*32, "--json"]
        result = subprocess.run(cmd + (["--prepare"] if prepare else []), env=self.lab.env,
                                capture_output=True, text=True, timeout=10)
        self.assertEqual(result.returncode == 0, ok, result.stderr)
        self.assertNotIn(str(self.lab.home), result.stdout)
        self.assertNotIn("PRIVATE KEY", result.stdout)
        return json.loads(result.stdout)["result"]

    def request(self, info, ok=True, **updates):
        encoded = base64.b64encode(json.dumps(dict(info, **updates)).encode()).decode()
        result = self.lab.pkg("source", "developer", encoded, ok=ok)
        if ok:
            return json.loads(result)

    def test_install_two_apps_one_preflight_no_broad_scope(self):
        self.public(ok=False)
        info = self.public(prepare=True)
        self.assertEqual(info, self.public())
        first = self.request(info)
        self.assertEqual(first["state"], "missing")
        self.assertFalse(self.lab.config.exists())
        confirm = dict(fingerprint=first["fingerprint"], revision=first["revision"], apps=[], system=[])
        self.request(info, ok=False, confirm=dict(confirm, system=["menu"]))
        self.request(info, ok=False, confirm=dict(confirm, apps=["setting"]))
        self.request(info, ok=False, confirm=dict(confirm, fingerprint="1"*64))
        self.request(info, ok=False, confirm=confirm, proof=dict(info["proof"], challenge="3"*32))
        self.assertFalse(self.lab.config.exists())
        self.assertEqual(self.request(info, confirm=confirm)["state"], "trusted")
        self.request(info, ok=False, confirm=confirm)
        original = self.lab.config.read_bytes()
        archive = self.lab.build("template")
        pick = self.lab.stage(archive)
        self.lab.rejected(pick)  # a new shared runtime wasn't approved
        runtime = self.lab.root/self.lab.library.relative_to(self.lab.home/"stage")
        runtime.parent.mkdir(parents=True)
        shutil.copyfile(self.lab.library, runtime)
        self.lab.install(pick)
        self.lab.install(self.lab.stage(self.lab.build("pomodoro")))
        self.assertEqual(original, self.lab.config.read_bytes())
        self.assertEqual(self.request(info)["apps"], [])
        self.lab.pkg("source", "disable", "dev-" + first["fingerprint"][:24])
        disabled = self.request(info)
        self.assertEqual(disabled["state"], "disabled")
        self.request(info, ok=False, confirm=dict(confirm, revision=disabled["revision"]))
        self.assertEqual(self.request(info)["state"], "disabled")

    def test_installed_app_scope_and_review_drift(self):
        info = self.public(prepare=True)
        self.lab.build("pomodoro")
        self.lab.build("setting")
        for name in ("pomodoro", "setting"):
            shutil.copytree(self.lab.share/"apps"/name, self.lab.apps/name)
        origin = self.lab.apps/"pomodoro/.pgs-origin.json"
        origin.write_text(json.dumps({"source": "other"}))
        review = self.request(info)
        self.assertEqual(review["apps"], ["pomodoro"])
        self.assertEqual(review["system"], ["setting"])
        confirm = dict(fingerprint=review["fingerprint"], revision=review["revision"], apps=["pomodoro"], system=[])
        self.request(info, ok=False, confirm=dict(confirm, apps=["setting"]))
        origin.unlink()
        self.request(info, ok=False, confirm=confirm)
        self.assertFalse(self.lab.config.exists())
        review = self.request(info)
        result = self.request(info, confirm=dict(confirm, revision=review["revision"], apps=[], system=["setting"]))
        self.assertEqual(result["systems"], ["setting"])
        self.assertEqual(result["system"], ["pomodoro"])
        self.assertEqual(result["granted"], ["setting"])
