#!/usr/bin/env python3
"""VNC key/pointer injection + frame grab for debugging the PC simulator.

Connects to x11vnc (no auth), optionally sends key events, then requests a
full framebuffer update and saves it as PPM.

Usage:
  vncio.py grab <out.ppm>
  vncio.py key <down|up|left|right|return|escape> [...]
  vncio.py both <out.ppm> <key> [...]     # send keys, then grab a frame
"""
import os, socket, struct, sys, time
from pathlib import Path

HOST = "127.0.0.1"
IN_WORKTREE = (Path(__file__).resolve().parents[2] / ".git").is_file()

KEYSYM = {
    "down": 0xff54, "up": 0xff52, "left": 0xff51, "right": 0xff53,
    "return": 0xff0d, "escape": 0xff1b, "space": 0x20, "tab": 0xff09,
}


def recvn(s, n):
    buf = b""
    while len(buf) < n:
        chunk = s.recv(n - len(buf))
        if not chunk:
            raise EOFError("connection closed by peer")
        buf += chunk
    return buf


def handshake():
    port = os.environ.get("PGS_SIM_VNC_PORT")
    if IN_WORKTREE and not port:
        raise SystemExit("set PGS_SIM_VNC_PORT for this worktree; refusing implicit port 5900")
    s = socket.create_connection((HOST, int(port or "5900")), timeout=8)
    banner = recvn(s, 12)
    if not banner.startswith(b"RFB"):
        raise SystemExit("not an RFB server: %r" % banner)
    s.sendall(b"RFB 003.008\n")

    n = recvn(s, 1)[0]
    types = recvn(s, n)
    if b"\x01" not in types:
        raise SystemExit("server requires auth (no None security type)")
    # x11vnc implements the RFB 3.3 flow: after choosing a security type the
    # client sends ClientInit (shared flag) BEFORE the SecurityResult.
    s.sendall(b"\x01\x01")  # securitytype=None, then ClientInit shared=1

    result = struct.unpack(">I", recvn(s, 4))[0]
    if result != 0:
        raise SystemExit("security handshake failed: %d" % result)

    # ServerInit: w(2) h(2) pixfmt(16) name-len(4) name
    w, h = struct.unpack(">HH", recvn(s, 4))
    recvn(s, 16)                       # pixel format (assume 32bpp)
    nlen = struct.unpack(">I", recvn(s, 4))[0]
    name = recvn(s, nlen).decode(errors="replace")
    return s, w, h, name


def send_keys(s, keys):
    for k in keys:
        ks = KEYSYM.get(k)
        if ks is None:
            print("skip unknown key %s" % k)
            continue
        # KeyEvent: type=4, downflag(1), padding(2), key(4) = 8 bytes
        s.sendall(struct.pack(">BBHI", 4, 1, 0, ks))
        time.sleep(0.12)
        s.sendall(struct.pack(">BBHI", 4, 0, 0, ks))
        time.sleep(0.25)


def grab_frame(s, w, h, out_path, timeout=8):
    # Do NOT send SetEncodings: x11vnc defaults to Raw for a plain client,
    # and an incorrectly framed message makes it stall.
    deadline = time.time() + timeout
    data = b""
    while time.time() < deadline and not data:
        # FramebufferUpdateRequest: type=3, incremental=0, x=0 y=0 w h
        s.sendall(struct.pack(">BBHHHH", 3, 0, 0, 0, w, h))
        mtype = recvn(s, 1)[0]
        if mtype == 0:
            # 1 pad byte + uint16 rect count
            pre = recvn(s, 3)
            nrects = struct.unpack(">H", pre[1:3])[0]
            for _ in range(nrects):
                rx, ry, rw, rh, enc = struct.unpack(">HHHHi", recvn(s, 12))
                data += recvn(s, rw * rh * 4)  # assume 32bpp raw
        elif mtype == 2:
            continue  # bell
        else:
            print("unexpected message type %d" % mtype)
            break

    if not data:
        return False
    with open(out_path, "wb") as f:
        f.write(("P6\n%d %d\n255\n" % (w, h)).encode())
        for i in range(0, len(data), 4):
            f.write(data[i:i + 3])
    print("saved %s" % out_path)
    return True


def main():
    args = sys.argv[1:]
    if not args:
        print(__doc__)
        sys.exit(2)

    mode = args[0]
    s, w, h, name = handshake()
    print("connected %dx%d (%s)" % (w, h, name))

    try:
        if mode == "grab":
            grab_frame(s, w, h, args[1])
        elif mode == "key":
            send_keys(s, args[1:])
        elif mode == "both":
            send_keys(s, args[2:])
            grab_frame(s, w, h, args[1])
        else:
            print("unknown mode %s" % mode)
            sys.exit(2)
    finally:
        s.close()


if __name__ == "__main__":
    main()
