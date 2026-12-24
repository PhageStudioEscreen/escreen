#!/usr/bin/env python3
"""Strict A/B test: grab a frame, inject keys over the SAME connection,
grab again, and report whether the SDL window region changed."""
import hashlib
import os
import tempfile
from pathlib import Path
import struct
import time

import vncio

# SDL window region on the 1024x600 virtual screen (measured earlier)
WIN = (244, 188, 780, 415)

def grab_pixels(s, w, h):
    """Return raw RGB bytes of the full framebuffer."""
    data = b""
    deadline = time.time() + 6
    while time.time() < deadline and not data:
        s.sendall(struct.pack(">BBHHHH", 3, 0, 0, 0, w, h))
        mtype = vncio.recvn(s, 1)[0]
        if mtype != 0:
            break
        pre = vncio.recvn(s, 3)
        nrects = struct.unpack(">H", pre[1:3])[0]
        for _ in range(nrects):
            rx, ry, rw, rh, enc = struct.unpack(">HHHHi", vncio.recvn(s, 12))
            data += vncio.recvn(s, rw * rh * 4)
    return data

def region_hash(px, w):
    x0, y0, x1, y1 = WIN
    h = hashlib.md5()
    for y in range(y0, y1):
        row = px[y * w * 4:(y + 1) * w * 4]
        h.update(row[x0 * 4:x1 * 4])
    return h.hexdigest()

s, w, h, name = vncio.handshake()
print("connected", w, h)

px1 = grab_pixels(s, w, h)
print("frame A:", region_hash(px1, w), len(px1), "bytes")
s.close()

# NOTE: x11vnc serves a cached snapshot to long-lived connections when the
# screen updates continuously (e.g. the menu video background), so each grab
# MUST use a fresh connection to reflect the current framebuffer.
s, _, _, _ = vncio.handshake()
vncio.send_keys(s, ["right", "right", "return"])
time.sleep(1.0)

px2 = grab_pixels(s, w, h)
print("frame B:", region_hash(px2, w), len(px2), "bytes")
s.close()

print("REGION CHANGED:", region_hash(px1, w) != region_hash(px2, w))
# also save both for visual check
output = Path(os.environ.get("PGS_SIM_CAPTURE_DIR") or tempfile.mkdtemp(prefix="pgs-ab-"))
print("screenshots:", output)
for tag, px in (("a", px1), ("b", px2)):
    with (output / ("ab_%s.ppm" % tag)).open("wb") as f:
        f.write(("P6\n%d %d\n255\n" % (w, h)).encode())
        for i in range(0, len(px), 4):
            f.write(px[i:i + 3])
