"""Offline transport contract: a single synthetic origin, no Internet or system CA writes."""
from concurrent.futures import ThreadPoolExecutor
from contextlib import contextmanager
import os
from pathlib import Path
import socket
import ssl
import subprocess
import sys
import tempfile
import unittest
from unittest.mock import patch
import urllib.error
import urllib.request

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "proxy"))
import pgs_proxy as proxy

HOST = "origin.invalid"


def negotiate(conn, kind):
    def read(n):
        return conn.recv(n, socket.MSG_WAITALL)

    if kind == 1:
        assert read(3) == b"\x05\x01\x00"
        conn.sendall(b"\x05\x00")
        assert read(4) == b"\x05\x01\x00\x03"
        assert read(read(1)[0]) == HOST.encode()
        assert read(2) == b"\x01\xbb"
        conn.sendall(b"\x05\x00\x00\x03\x01a\x00\x00")
    else:
        with conn.makefile("rb") as stream:
            assert stream.readline() == f"CONNECT {HOST}:443 HTTP/1.1\r\n".encode()
            assert stream.readline() == f"Host: {HOST}:443\r\n".encode()
            assert stream.readline() == b"\r\n"
        conn.sendall(b"HTTP/1.1 200 OK\r\n\r\n")


def origin(listener, kind, context, fail):
    conn, _ = listener.accept()
    with conn:
        conn.settimeout(3)
        negotiate(conn, kind)
        try:
            with context.wrap_socket(conn, server_side=True) as tls:
                with tls.makefile("rb") as stream:
                    assert stream.readline() == b"HEAD / HTTP/1.1\r\n"
                    while True:
                        line = stream.readline()
                        assert line
                        if line == b"\r\n":
                            break
                        assert b"authorization" not in line.lower()
                tls.sendall(b"HTTP/1.1 403 Forbidden\r\nContent-Length: 0\r\n\r\n")
        except ssl.SSLError:
            if not fail:
                raise


class Transport(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.tmp = tempfile.TemporaryDirectory()
        directory = Path(cls.tmp.name)
        cls.cert = directory / "cert.pem"
        key = directory / "key.pem"
        subprocess.run(["openssl", "req", "-x509", "-newkey", "rsa:2048", "-nodes", "-days", "1",
                        "-subj", "/CN=" + HOST, "-addext", "subjectAltName=DNS:" + HOST,
                        "-keyout", key, "-out", cls.cert], check=True, stderr=subprocess.PIPE)
        cls.server = ssl.SSLContext(ssl.PROTOCOL_TLS_SERVER)
        cls.server.load_cert_chain(cls.cert, key)
        proxy.TARGET = HOST
        proxy.install()

    @classmethod
    def tearDownClass(cls):
        cls.tmp.cleanup()

    @contextmanager
    def server_at(self, kind, fail=False):
        with socket.socket() as listener, ThreadPoolExecutor(1) as pool:
            listener.bind(("127.0.0.1", 0))
            listener.listen()
            listener.settimeout(4)
            future = pool.submit(origin, listener, kind, self.server, fail)
            yield listener.getsockname()
            future.result(timeout=5)

    def test_probe_https(self):
        for kind in (0, 1, 2):
            with self.subTest(kind=kind), self.server_at(kind) as endpoint:
                with patch.dict(os.environ, {"SSL_CERT_FILE": str(self.cert)}, clear=True):
                    self.assertEqual(proxy.probe(kind, endpoint), ("OK", 403))

    def test_untrusted_certificate(self):
        with self.server_at(1, fail=True) as endpoint:
            self.assertEqual(proxy.probe(1, endpoint), ("CertificateError", 0))

    def test_urllib_preserves_caller_tls_and_redirect_policy(self):
        class NoRedirect(urllib.request.HTTPRedirectHandler):
            def redirect_request(self, *args):
                return None

        for trusted in (False, True):
            ctx = ssl.create_default_context(cafile=str(self.cert) if trusted else None)
            with self.server_at(1, fail=not trusted) as (host, port):
                with patch.dict(os.environ, {"https_proxy": f"socks5h://{host}:{port}"}, clear=True):
                    client = urllib.request.build_opener(NoRedirect(), urllib.request.HTTPSHandler(context=ctx))
                    with self.assertRaises(urllib.error.URLError) as result:
                        client.open(urllib.request.Request(f"https://{HOST}/", method="HEAD"), timeout=3)
                    if trusted:
                        self.assertEqual(result.exception.code, 403)
                        result.exception.close()
                    else:
                        self.assertIsInstance(result.exception.reason, ssl.SSLCertVerificationError)

    def test_local_exception_and_explicit_direct(self):
        with patch.dict(os.environ, {"https_proxy": "socks5h://192.0.2.1:1080", "no_proxy": "localhost"}, clear=True):
            for handler in (urllib.request.ProxyHandler(), urllib.request.ProxyHandler({})):
                req = urllib.request.Request("https://localhost/")
                opener = urllib.request.build_opener(handler)
                with patch("socket.getaddrinfo", side_effect=socket.gaierror) as resolver:
                    with self.assertRaises(urllib.error.URLError):
                        opener.open(req, timeout=1)
                    self.assertEqual(resolver.call_args.args[0], "localhost")

    def test_no_direct_fallback(self):
        with patch("socket.getaddrinfo", side_effect=socket.gaierror) as resolver:
            self.assertEqual(proxy.probe(1, ("bad.invalid", 8080)), ("DnsFailed", 0))
            self.assertEqual(resolver.call_count, 1)
            self.assertEqual(resolver.call_args.args[0], "bad.invalid")


if __name__ == "__main__":
    unittest.main()
