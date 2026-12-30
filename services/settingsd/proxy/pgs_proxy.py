"""EScreen: an unauthenticated SOCKS5 transport for urllib and a one-shot HTTPS probe."""
import errno
import http.client
import ipaddress
import socket
import ssl
import sys
import time

TARGET = "www.google.com"
SOCKET_TIMEOUT = 5


class ProxyError(OSError):
    pass


def _read(sock, size):
    data = bytearray()
    while len(data) < size:
        block = sock.recv(size - len(data))
        if not block:
            raise ProxyError("ProtocolError")
        data.extend(block)
    return data


def _socks5(sock, destination):
    """RFC 1928 CONNECT. Send DNS names unmodified; never resolve them locally."""
    host, port = destination
    try:
        address = ipaddress.ip_address(host)
    except ValueError:
        name = host.encode("idna")
        if not 0 < len(name) <= 255:
            raise ProxyError("InvalidTarget")
        field = bytes((3, len(name))) + name
    else:
        field = bytes((1 if address.version == 4 else 4,)) + address.packed
    sock.sendall(b"\x05\x01\x00")
    version, method = _read(sock, 2)
    if version != 5:
        raise ProxyError("ProtocolError")
    if method:
        raise ProxyError("AuthRequired")
    sock.sendall(b"\x05\x01\x00" + field + port.to_bytes(2, "big"))
    version, status, reserved, kind = _read(sock, 4)
    if version != 5 or reserved:
        raise ProxyError("ProtocolError")
    if status:
        raise ProxyError("ProxyDenied" if status == 2 else "TargetUnavailable")
    length = _read(sock, 1)[0] if kind == 3 else {1: 4, 4: 16}.get(kind)
    if not length:
        raise ProxyError("ProtocolError")
    _read(sock, length + 2)


def install():
    """Only called for SOCKS5 desktop apps. Preserve the caller's HTTPSHandler,
    SSLContext, redirect policy and no_proxy. Never replace socket.socket."""
    import urllib.request as request
    from urllib.parse import urlsplit

    proxy_open = request.ProxyHandler.proxy_open
    do_open = request.AbstractHTTPHandler.do_open

    def select_proxy(self, req, proxy, scheme):
        if scheme not in ("http", "https") or not proxy.startswith("socks5h://"):
            return proxy_open(self, req, proxy, scheme)
        if request.proxy_bypass(req.host):
            return None
        url = urlsplit(proxy)
        if not url.hostname or not url.port or url.username is not None or url.path or url.query or url.fragment:
            raise request.URLError("Invalid SOCKS5 endpoint")
        req._pgs_socks = (url.hostname, url.port)
        return None

    def open_request(self, http_class, req, **kwargs):
        endpoint = getattr(req, "_pgs_socks", None)
        if not endpoint:
            return do_open(self, http_class, req, **kwargs)

        def connect(destination, timeout, source_address):
            sock = socket.create_connection(endpoint, timeout, source_address)
            try:
                _socks5(sock, destination)
                return sock
            except BaseException:
                sock.close()
                raise

        def connection(*args, **options):
            conn = http_class(*args, **options)
            conn._create_connection = connect
            return conn

        return do_open(self, connection, req, **kwargs)

    request.ProxyHandler.proxy_open = select_proxy
    request.AbstractHTTPHandler.do_open = open_request


def _connect_http(sock):
    sock.sendall(f"CONNECT {TARGET}:443 HTTP/1.1\r\nHost: {TARGET}:443\r\n\r\n".encode("ascii"))
    with http.client.HTTPResponse(sock, method="CONNECT") as response:
        response.begin()
        if response.status == 407:
            raise ProxyError("AuthRequired")
        if not 200 <= response.status < 300:
            raise ProxyError("TargetUnavailable" if response.status in (502, 503, 504) else "ProxyDenied")


def _measure(tls):
    """Warm up once, then time only the second HEAD on this verified TLS socket."""
    request = f"HEAD /generate_204 HTTP/1.1\r\nHost: {TARGET}\r\n\r\n".encode("ascii")

    def head():
        tls.sendall(request)
        with http.client.HTTPResponse(tls, method="HEAD") as response:
            response.begin()
            return response.status, response.will_close

    status, closing = head()
    if status != 204:
        return "TargetUnavailable", 0, status
    if closing:
        return "TargetUnavailable", 0, 0
    start = time.monotonic_ns()
    status, _ = head()
    elapsed = (time.monotonic_ns() - start) // 1_000_000
    if status != 204:
        return "TargetUnavailable", 0, status
    return "OK", max(1, elapsed), status


def probe(kind, endpoint):
    stage = "connect"
    try:
        with socket.create_connection(endpoint, timeout=SOCKET_TIMEOUT) as sock:
            stage = "tunnel"
            if kind == 1:
                _socks5(sock, (TARGET, 443))
            else:  # HTTP and mixed ports
                _connect_http(sock)
            stage = "tls"
            with ssl.create_default_context().wrap_socket(sock, server_hostname=TARGET) as tls:
                stage = "https"
                return _measure(tls)
    except ProxyError as exc:
        return str(exc), 0, 0
    except socket.gaierror:
        return "DnsFailed", 0, 0
    except TimeoutError:
        return "Timeout", 0, 0
    except ssl.SSLCertVerificationError as exc:
        return ("ClockOrValidity" if exc.verify_code in (9, 10) else "CertificateError"), 0, 0
    except ssl.SSLError:
        return "TlsError", 0, 0
    except (http.client.HTTPException, OSError) as exc:
        if stage == "connect":
            if getattr(exc, "errno", None) in (errno.ENETDOWN, errno.ENETUNREACH, errno.EHOSTUNREACH):
                return "NetworkUnavailable", 0, 0
            return "ConnectionFailed", 0, 0
        return ("ProtocolError" if stage == "tunnel" else "TargetUnavailable"), 0, 0


if __name__ == "__main__":
    # The daemon enforces a shorter deadline. Bound even an orphaned probe.
    import signal
    signal.alarm(10)
    protocol, host, port = sys.stdin.readline(512).split()
    print(*probe(int(protocol), (host, int(port))))
