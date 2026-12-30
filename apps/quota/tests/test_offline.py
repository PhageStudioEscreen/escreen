"""Isolated history and connectivity checks; no network, account or wall clock needed."""
from datetime import datetime
from pathlib import Path
import socket
import ssl
import sys
import tempfile
import unittest
from unittest.mock import patch
import urllib.error

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "resources"))
import codex_limits as api


class OfflineTest(unittest.TestCase):
    def setUp(self):
        directory = tempfile.TemporaryDirectory()
        self.addCleanup(directory.cleanup)
        self.history = Path(directory.name) / "history.json"
        self.session = self.history.with_name("session.json")
        self.start = int(datetime(2026, 12, 30, 10, 0).timestamp())
        api.save(self.session, {"account": "fixture", "access_token": "first", "refresh_token": "second"})
        for tick, value in ((0, 30), (300, 20)):
            self.last = api.monitor({"windows": [
                {"left": value, "minutes": 300, "reset": self.start + 3600},
                {"left": 90, "minutes": 10080, "reset": self.start + 3 * 86400}]},
                self.history, self.start + tick)

    def query(self, elapsed, reason="offline"):
        with patch.object(api.time, "time", return_value=self.start + elapsed), \
                patch.object(api, "usage", side_effect=api.QueryError(reason)):
            return api.run("query", self.session, None)

    def test_offline_restart_keeps_real_time_and_never_alerts(self):
        self.assertEqual(self.last["alert"], 1)
        before = self.history.read_bytes()
        for problem in ("offline", "timeout", "usage_network"):
            cached = self.query(600, problem)
            self.assertEqual(set(cached), {"cached_at", "windows"})
            self.assertEqual(cached["cached_at"], self.start + 300)
            self.assertEqual([r["left"] for r in cached["windows"]], [20, 90])
            self.assertEqual(cached["windows"][0]["periods"][0][10], 10)
            self.assertNotIn("level", cached["windows"][0])
            self.assertNotIn("eta", cached["windows"][0])
        self.assertEqual(self.history.read_bytes(), before)

    def test_expired_window_retains_only_calendar(self):
        short, week = self.query(3600)["windows"]
        self.assertNotIn("points", short)
        self.assertEqual(short["periods"][0][10], 10)
        self.assertEqual(week["left"], 90)
        self.assertEqual(len(week["points"]), 2)
        with self.assertRaisesRegex(api.QueryError, "offline"):
            self.query(70 * 86400)
        self.assertEqual(api.read_history(self.history), {})

    def test_previous_version_history_without_latest(self):
        data = api.read_history(self.history)
        del data["latest"]
        api.save(self.history, data)
        self.assertEqual(self.query(500)["cached_at"], self.start + 300)

    def test_reconnection_preserves_alarm_deduplication(self):
        self.query(400)
        fresh = {"rate_limit": {"primary_window": {
            "limit_window_seconds": 18000, "used_percent": 80, "reset_at": self.start + 3600}}}
        with patch.object(api.time, "time", return_value=self.start + 500), \
                patch.object(api, "usage", return_value=(200, fresh)):
            result = api.run("query", self.session, None)
        self.assertNotIn("cached_at", result)
        self.assertNotIn("alert", result)
        self.assertEqual(result["windows"][0]["periods"][0][10], 10)

    def test_clock_rollback_does_not_destroy_history(self):
        before = self.history.read_bytes()
        with self.assertRaisesRegex(api.QueryError, "clock_skew"):
            self.query(-86400 * 100)
        result = api.monitor({"windows": [{"left": 0, "minutes": 300, "reset": 0}]},
                             self.history, self.start - 600)
        self.assertEqual(result, {"error": "clock_skew"})
        self.assertEqual(self.history.read_bytes(), before)
        self.assertEqual(self.query(600)["windows"][0]["left"], 20)

    def test_security_errors_and_signed_out_state_never_use_cached_quota(self):
        for reason in ("ca", "clock", "hostname", "tls", "login", "denied", "busy"):
            with self.assertRaisesRegex(api.QueryError, reason):
                self.query(500, reason)
        self.session.unlink()
        with self.assertRaisesRegex(api.QueryError, "login"):
            self.query(500)

    def test_check_does_not_read_account_or_send_tokens(self):
        before = self.history.read_bytes()
        with patch.object(api, "load", side_effect=AssertionError), \
                patch.object(api.urllib.request, "build_opener") as build:
            opener = build.return_value
            opener.open.side_effect = [urllib.error.HTTPError("", code, "test", {}, None) for code in (302, 401)]
            self.assertEqual(api.run("check", self.session, None), {"network": [302, 401]})
            requests = [call.args[0] for call in opener.open.call_args_list]
            self.assertEqual([r.full_url for r in requests], [api.AUTH + "/codex/device", api.USAGE])
            for req in requests:
                self.assertIsNone(req.data)
                self.assertIsNone(req.get_header("Authorization"))
                self.assertIsNone(req.get_header("Cookie"))
            self.assertEqual(self.history.read_bytes(), before)

    def test_check_reports_each_service_independently(self):
        with patch.object(api.urllib.request, "build_opener") as build:
            build.return_value.open.side_effect = [
                urllib.error.URLError(socket.gaierror()), TimeoutError(),
                urllib.error.URLError(ssl.SSLCertVerificationError()), ConnectionError()]
            self.assertEqual(api.run("check", None, None), {"network": [-3, -2]})
            self.assertEqual(api.run("check", None, None), {"network": [-1, 0]})
