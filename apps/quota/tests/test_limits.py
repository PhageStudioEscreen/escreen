"""Offline protocol tests: python3 -B -m unittest discover -s apps/quota/tests"""
import base64
import json
import os
from pathlib import Path
import socket
import subprocess
import sys
import tempfile
import unittest
from unittest.mock import patch

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "resources"))
import codex_limits as api


class LimitsTest(unittest.TestCase):
    def test_single_week_redacts_extra_fields(self):
        reply = {"account_id": "ignored", "rate_limit": {"primary_window": {
            "used_percent": 34, "reset_at": 1800000000, "limit_window_seconds": 604800},
            "secondary_window": None}, "credits": {"balance": "ignored"}}
        self.assertEqual(api.windows(reply), [{"left": 66, "minutes": 10080, "reset": 1800000000}])

    def test_plan_is_optional_and_only_known_names_are_forwarded(self):
        data = {"rate_limit": {"primary_window": {"used_percent": 34}},
                "account_id": "ignored", "credits": {"balance": "ignored"}}
        expected = {"windows": [{"left": 66, "minutes": 0, "reset": 0}]}
        self.assertEqual(api.usage_summary(data), expected)
        for value in (None, "unknown", "unrecognized", "x" * 600, {}, 42):
            self.assertEqual(api.usage_summary({**data, "plan_type": value}), expected)
        for name in ("Plus", "Pro", "Free", "Business", "Enterprise", "Edu"):
            self.assertEqual(api.usage_summary({**data, "plan_type": name.lower()}), {**expected, "plan": name})

    def test_plan_without_rate_window(self):
        self.assertEqual(api.usage_summary({"plan_type": "plus"}), {"plan": "Plus", "error": "empty"})
        with self.assertRaisesRegex(api.QueryError, "invalid"):
            api.usage_summary({"plan_type": "plus", "rate_limit": {"primary_window": {"used_percent": -1}}})

    def test_two_windows(self):
        result = {"rate_limit": {
            "primary_window": {"used_percent": 100, "limit_window_seconds": 18000},
            "secondary_window": {"used_percent": 0}}}
        self.assertEqual(api.windows(result), [{"left": 0, "minutes": 300, "reset": 0},
                                               {"left": 100, "minutes": 0, "reset": 0}])

    def test_no_fallback_to_other_product(self):
        with self.assertRaisesRegex(api.QueryError, "empty"):
            api.windows({"rate_limit": None, "additional_rate_limits": [{"other": {}}]})

    def test_rejects_invalid_and_partial_data(self):
        for field in ([{"used_percent": v} for v in (-1, 101, None, True, "2", 99.7)] +
                      [{"limit_window_seconds": -1}, {"reset_at": -1}, {"reset_at": 10**15}]):
            with self.subTest(field=field), self.assertRaisesRegex(api.QueryError, "invalid"):
                api.windows({"rate_limit": {"primary_window": {"used_percent": 23},
                                           "secondary_window": {"used_percent": 1, **field}}})


class DeviceTest(unittest.TestCase):
    def setUp(self):
        tmp = tempfile.TemporaryDirectory()
        self.addCleanup(tmp.cleanup)
        self.path = Path(tmp.name) / "session.json"
        self.session = {"account": "workspace", "access_token": "old", "refresh_token": "before"}
        self.calls = []
        self.events = []
        self.responses = []
        self.now = 0
        for mock in [patch.object(api, "request", self.respond),
                     patch.object(api.time, "sleep", self.sleep),
                     patch.object(api.time, "monotonic", lambda: self.now)]:
            mock.start()
            self.addCleanup(mock.stop)
        self.code = (200, {"user_code": "DEMO-ONLY", "device_auth_id": "private", "interval": "5"})
        self.grant = (200, {"authorization_code": "unused", "code_verifier": "private"})
        self.limits = (200, {"plan_type": "pro", "rate_limit": {"primary_window": {"used_percent": 25}}})

    def sleep(self, seconds):
        self.now += seconds

    def respond(self, url, body=None, **options):
        self.calls.append((url, body, options))
        return self.responses.pop(0)

    def invoke(self, action):
        return api.run(action, self.path, self.events.append)

    def test_pair_then_restart(self):
        claims = {"https://api.openai.com/auth": {"chatgpt_account_id": "workspace"}}
        hint = base64.urlsafe_b64encode(json.dumps(claims).encode()).decode().rstrip("=")
        tokens = {**self.session, "id_token": "header." + hint + ".signature"}
        self.responses = [self.code, (403, {}), (404, {}), self.grant, (200, tokens), self.limits, self.limits]
        summary = self.invoke("pair")
        self.assertEqual(summary["plan"], "Pro")
        self.assertEqual(summary["windows"][0]["left"], 75)
        self.assertEqual(self.now, 15)
        self.assertEqual(self.events, [{"code": "DEMO-ONLY", "seconds": 900}, {"approved": True}])
        self.assertEqual(self.calls[4][0], api.TOKEN)
        self.assertTrue(self.calls[4][2]["form"])
        self.assertEqual(self.calls[4][1]["redirect_uri"], api.AUTH + "/deviceauth/callback")
        self.assertEqual(self.calls[5][2]["headers"]["ChatGPT-Account-Id"], "workspace")
        self.assertEqual(self.path.stat().st_mode & 0o777, 0o600)
        self.assertEqual(api.load(self.path), self.session)
        self.assertEqual(self.invoke("query")["windows"][0]["left"], 75)
        self.assertFalse(self.responses)

    def test_cancel_before_exchange(self):
        self.responses = [self.code, self.grant]
        def cancel(msg):
            if msg.get("approved"):
                raise BrokenPipeError
        with self.assertRaises(BrokenPipeError):
            api.run("pair", self.path, cancel)
        self.assertFalse(self.path.exists())
        self.assertEqual(len(self.calls), 2)

    def test_expiry_and_pending_do_not_store(self):
        self.responses = [(200, {**self.code[1], "expires_in": 8}), (403, {})]
        with self.assertRaisesRegex(api.QueryError, "expired"):
            self.invoke("pair")
        self.assertEqual(self.now, 8)
        self.assertFalse(self.path.exists())

    def test_invalid_and_disabled(self):
        for response, reason in [((404, {}), "denied"), ((429, {}), "busy"),
                                 ((200, {**self.code[1], "user_code": "a\nb"}), "invalid")]:
            self.responses = [response]
            with self.assertRaisesRegex(api.QueryError, reason):
                self.invoke("pair")
            self.assertFalse(self.events)
            self.assertFalse(self.path.exists())

    def test_refresh_once_and_rotate(self):
        api.save(self.path, self.session)
        self.responses = [(401, {}), (200, {"access_token": "new", "refresh_token": "after"}), self.limits]
        self.assertEqual(self.invoke("query")["windows"][0]["left"], 75)
        self.assertEqual(api.load(self.path)["refresh_token"], "after")
        self.assertEqual(self.calls[1][1]["grant_type"], "refresh_token")
        self.assertEqual(self.calls[2][2]["headers"]["Authorization"], "Bearer new")

    def test_expired_authorization_removed_but_transient_error_kept(self):
        api.save(self.path, self.session)
        self.responses = [(401, {}), (503, {}), (401, {}), (400, {})]
        with self.assertRaisesRegex(api.QueryError, "offline"):
            self.invoke("query")
        self.assertTrue(self.path.exists())
        with self.assertRaisesRegex(api.QueryError, "login"):
            self.invoke("query")
        self.assertFalse(self.path.exists())

    def test_logout_even_offline(self):
        for status, result in [(200, "login"), (500, "local")]:
            api.save(self.path, self.session)
            self.responses = [(status, {})]
            self.assertEqual(self.invoke("logout"), {"error": result})
            self.assertFalse(self.path.exists())

    def test_reject_insecure_or_broken_storage(self):
        api.save(self.path, self.session)
        self.path.chmod(0o644)
        with self.assertRaisesRegex(api.QueryError, "storage"):
            self.invoke("query")
        self.path.unlink()
        self.path.symlink_to(__file__)
        with self.assertRaisesRegex(api.QueryError, "storage"):
            self.invoke("query")
        self.assertFalse(self.calls)

    def test_no_credentials_on_stdout(self):
        script = api.__file__
        child = subprocess.run([sys.executable, "-I", "-B", script, "pair", str(self.path)], capture_output=True)
        self.assertNotEqual(child.returncode, 0)
        self.assertEqual(child.stdout + child.stderr, b"")
        parent, worker = socket.socketpair(socket.AF_UNIX, socket.SOCK_SEQPACKET)
        with parent, worker:
            parent.settimeout(2)
            child = subprocess.run([sys.executable, "-I", "-B", script, "query", str(self.path)],
                                   stdin=worker, stdout=worker, stderr=subprocess.PIPE, timeout=5)
            self.assertEqual(child.returncode, 0)
            self.assertEqual(child.stderr, b"")
            self.assertEqual(json.loads(parent.recv(512)), {"error": "login"})

    def test_atomic_write_failure(self):
        api.save(self.path, self.session)
        with patch.object(os, "replace", side_effect=OSError):
            with self.assertRaisesRegex(api.QueryError, "storage"):
                api.save(self.path, {**self.session, "refresh_token": "new"})
        self.assertEqual(api.load(self.path), self.session)
        self.assertEqual(list(self.path.parent.iterdir()), [self.path])


if __name__ == "__main__":
    unittest.main()
