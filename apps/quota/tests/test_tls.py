"""Offline checks for time, trust store and network error handling."""
from pathlib import Path
import ssl
import sys
import unittest
from unittest.mock import patch

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "resources"))
import codex_limits as api


class TLSTest(unittest.TestCase):
    def test_default_https_handler_and_no_redirect(self):
        # No CA override or custom HTTPS handler, even after verification fails.
        failure = ssl.SSLCertVerificationError()
        failure.verify_code = 20
        with patch.object(api.urllib.request, "build_opener") as build:
            opener = build.return_value
            opener.open.side_effect = api.urllib.error.URLError(failure)
            with self.assertRaisesRegex(api.QueryError, "^ca$"):
                api.request(api.USAGE)
            build.assert_called_once()
            self.assertEqual(len(build.call_args.args), 1)
            self.assertIsInstance(build.call_args.args[0], api.NoRedirect)
            opener.open.assert_called_once()

    def test_failure_reasons(self):
        for code, tag in [(9, "clock"), (10, "clock"), (20, "ca"), (21, "ca"), (62, "hostname"), (7, "tls")]:
            error = ssl.SSLCertVerificationError()
            error.verify_code = code
            self.assertEqual(api.connection_error(error, api.USAGE), tag)
        self.assertEqual(api.connection_error(TimeoutError(), api.USAGE), "usage_network")
        self.assertEqual(api.connection_error(TimeoutError(), api.AUTH), "timeout")
        self.assertEqual(api.connection_error(ssl.SSLError(), api.AUTH), "tls")
