"""Interrupted HTTPS response fixtures. No live network, installer or user cache."""
from contextlib import ExitStack
import hashlib
import io
from pathlib import Path
import ssl
import sys
import tempfile
import unittest
from unittest.mock import patch

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
from pgs_pkg import client, formats


class Response(io.BytesIO):
    def __init__(self, data, status=200, tag='"first"', start=0, total=10):
        super().__init__(data)
        self.status = status
        self.headers = {"ETag": tag, "Content-Length": str(total - start)}
        if status == 206:
            self.headers["Content-Range"] = f"bytes {start}-{total - 1}/{total}"


class Download(unittest.TestCase):
    def setUp(self):
        tmp = tempfile.TemporaryDirectory()
        self.addCleanup(tmp.cleanup)
        self.cache = client.Client.__new__(client.Client)
        self.cache.objects = Path(tmp.name)
        self.data = b"0123456789"
        self.asset = dict(file="clock.pgsapp", url="clock.pgsapp", bytes=len(self.data),
                          sha256=hashlib.sha256(self.data).hexdigest())
        stack = ExitStack()
        self.addCleanup(stack.close)
        self.open = stack.enter_context(patch.object(client.urllib.request, "build_opener")).return_value.open
        self.pause = stack.enter_context(patch.object(client.time, "sleep"))

    def get(self):
        return self.cache.cached({"url": "https://example.invalid/index.json"}, self.asset, False, quiet=True)

    def test_resume_strong_etag(self):
        self.open.side_effect = [Response(self.data[:3]), TimeoutError(),
                                 Response(self.data[3:], 206, start=3)]
        self.assertEqual(self.get().read_bytes(), self.data)
        self.assertEqual(self.pause.call_count, 2)
        for call in self.open.call_args_list[1:]:
            request = call.args[0]
            self.assertEqual(request.get_header("Range"), "bytes=3-")
            self.assertEqual(request.get_header("If-range"), '"first"')
        self.assertFalse(list(self.cache.objects.glob("*.part")))

    def test_weak_validator_and_ignored_range_restart(self):
        self.open.side_effect = [Response(b"bad", tag='W/"old"'), Response(b"bad"), Response(self.data)]
        self.assertEqual(self.get().read_bytes(), self.data)
        self.assertIsNone(self.open.call_args_list[1].args[0].get_header("Range"))
        self.assertEqual(self.open.call_args.args[0].get_header("Range"), "bytes=3-")

    def test_mismatched_response_and_corruption_do_not_publish(self):
        for bad in (Response(self.data[3:], 206, tag='"other"', start=3),
                    Response(self.data[3:], 206, start=2), Response(b"wrong data")):
            self.open.side_effect = [Response(self.data[:3]), bad]
            with self.assertRaises(formats.PackageError):
                self.get()
            self.assertFalse(list(self.cache.objects.iterdir()))

    def test_tls_failure_and_retry_limit(self):
        self.open.side_effect = ssl.SSLCertVerificationError()
        with self.assertRaises(ssl.SSLError):
            self.get()
        self.pause.assert_not_called()
        self.open.side_effect = TimeoutError()
        with self.assertRaises(TimeoutError):
            self.get()
        self.assertTrue(0 < self.pause.call_count <= 6)
        self.assertFalse(list(self.cache.objects.iterdir()))


if __name__ == "__main__":
    unittest.main()
