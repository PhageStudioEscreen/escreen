#!/usr/bin/env python3
"""Rasterise Fluent System Icon SVG paths to ARGB8888 C arrays.

Pure-python: tiny SVG path parser (M L H V C Q A Z, rel/abs), non-zero
scanline fill, 4x4 supersampled coverage -> alpha. No external deps.
"""
import math
from pathlib import Path
import re
import sys
import tempfile

def tokenize(d):
    return re.findall(
        r'[MmLlHhVvCcSsQqTtAaZz]|[-+]?(?:\d*\.\d+|\d+\.?)(?:[eE][-+]?\d+)?', d)

class P:
    def __init__(self, d):
        self.t = tokenize(d); self.i = 0

    def n(self, k):
        v = [float(x) for x in self.t[self.i:self.i+k]]
        self.i += k
        return v

def arc_to_segments(x1, y1, x2, y2, rx, ry, phi_deg, large, sweep):
    """Endpoint->centre arc conversion; returns list of (cx,cy,rx,ry,ang,a1,a2)."""
    if rx == 0 or ry == 0:
        return [(x1, y1, 0, 0, 0, 0, 0)]
    phi = math.radians(phi_deg)
    cph, spv = math.cos(phi), math.sin(phi)
    dx, dy = (x1 - x2) / 2.0, (y1 - y2) / 2.0
    x1p = cph*dx + spv*dy
    y1p = -spv*dx + cph*dy
    rx, ry = abs(rx), abs(ry)
    lam = (x1p*x1p)/(rx*rx) + (y1p*y1p)/(ry*ry)
    if lam > 1:
        s = math.sqrt(lam); rx *= s; ry *= s
    num = rx*rx*ry*ry - rx*rx*y1p*y1p - ry*ry*x1p*x1p
    den = rx*rx*y1p*y1p + ry*ry*x1p*x1p
    co = 0.0 if den == 0 else max(0.0, num/den)
    sq = math.sqrt(co)
    if large == sweep:
        sq = -sq
    cxp = sq * rx*y1p/ry
    cyp = -sq * ry*x1p/rx
    cx = cph*cxp - spv*cyp + (x1+x2)/2.0
    cy = spv*cxp + cph*cyp + (y1+y2)/2.0

    # Absolute start/end angles (avoids the +/-180 antipodal ambiguity of
    # the dot-product form); direction forced by the sweep flag:
    # sweep=1 -> increasing angle, sweep=0 -> decreasing angle.
    th1 = math.degrees(math.atan2((y1p-cyp)/ry, (x1p-cxp)/rx))
    th2 = math.degrees(math.atan2((-y1p-cyp)/ry, (-x1p-cxp)/rx))
    if sweep:
        while th2 <= th1:
            th2 += 360
    else:
        while th2 >= th1:
            th2 -= 360
    return [(cx, cy, rx, ry, phi, th1, th2)]

def parse_path(d):
    p = P(d)
    polys = []
    x = y = 0.0
    sx = sy = 0.0
    cur = None
    cmd = None
    prev_c2 = None   # last cubic control point 2 (for S reflection)
    prev_q1 = None   # last quad control point   (for T reflection)
    while p.i < len(p.t):
        t = p.t[p.i]
        if re.match(r'[A-Za-z]', t):
            cmd = t; p.i += 1
        if cmd is None:
            break
        rel = cmd.islower()
        c = cmd.upper()
        if c == 'M':
            v = p.n(2)
            x, y = (v[0], v[1]) if not rel else (x+v[0], y+v[1])
            sx, sy = x, y
            cur = [(x, y)]
            polys.append(cur)
            prev_c2 = None
            prev_q1 = None
            cmd = 'l' if rel else 'L'
        elif c == 'L':
            v = p.n(2)
            x, y = v if not rel else (x+v[0], y+v[1])
            cur.append((x, y))
        elif c == 'H':
            v = p.n(1)
            x = v[0] if not rel else x+v[0]
            cur.append((x, y))
        elif c == 'V':
            v = p.n(1)
            y = v[0] if not rel else y+v[0]
            cur.append((x, y))
        elif c in ('C', 'S', 'Q', 'T'):
            # Param counts: C=6, Q=4, S=4 (first ctrl reflected), T=2.
            k = {'C': 6, 'Q': 4, 'S': 4, 'T': 2}[c]
            v = p.n(k)
            if rel:
                v = [v[j] + (x if j % 2 == 0 else y) for j in range(k)]
            if c in ('C', 'S'):
                # Smooth cubic S: first control point = reflection of the
                # previous cubic's control point 2 about the current point.
                if c == 'S':
                    p1 = ((2*x - prev_c2[0], 2*y - prev_c2[1]) if prev_c2
                          else (x, y))
                    p2, p3 = (v[0], v[1]), (v[2], v[3])
                else:
                    p1, p2, p3 = (v[0], v[1]), (v[2], v[3]), (v[4], v[5])
                for s in range(1, 17):
                    tt = s/16.0
                    ax = x + (p1[0]-x)*tt;     ay = y + (p1[1]-y)*tt
                    bx = p1[0] + (p2[0]-p1[0])*tt
                    by = p1[1] + (p2[1]-p1[1])*tt
                    cx = p2[0] + (p3[0]-p2[0])*tt
                    cy = p2[1] + (p3[1]-p2[1])*tt
                    dx2 = ax + (bx-ax)*tt;     dy2 = ay + (by-ay)*tt
                    cur.append((dx2 + (cx-dx2)*tt, dy2 + (cy-dy2)*tt))
                prev_c2, prev_q1 = p3, None
                x, y = p3
            else:
                # Q: control=(v0,v1), end=(v2,v3).
                # T: end=(v0,v1), control = reflection of the previous
                # quad control point about the current point.
                if c == 'Q':
                    p1, p2 = (v[0], v[1]), (v[2], v[3])
                else:
                    p1 = ((2*x - prev_q1[0], 2*y - prev_q1[1]) if prev_q1
                          else (x, y))
                    p2 = (v[0], v[1])
                for s in range(1, 17):
                    tt = s/16.0
                    ax = x + (p1[0]-x)*tt; ay = y + (p1[1]-y)*tt
                    bx = p1[0] + (p2[0]-p1[0])*tt
                    by = p1[1] + (p2[1]-p1[1])*tt
                    cur.append((ax + (bx-ax)*tt, ay + (by-ay)*tt))
                prev_q1, prev_c2 = p2, None
                x, y = p2
        elif c == 'A':
            v = p.n(7)
            rx, ry, rot, large, sweep = v[0], v[1], v[2], int(v[3]), int(v[4])
            ex, ey = v[5], v[6]
            if rel:
                ex += x; ey += y
            for seg in arc_to_segments(x, y, ex, ey, rx, ry, rot, large, sweep):
                cx, cy, arx, ary, aphi, a1, a2 = seg
                aphi_r = math.radians(aphi)
                n_seg = max(2, int(abs(a2-a1)/3)+1)
                for s in range(1, n_seg+1):
                    th = math.radians(a1 + (a2-a1)*s/n_seg)
                    px = arx*math.cos(th); py = ary*math.sin(th)
                    cur.append((cx + px*math.cos(aphi_r) - py*math.sin(aphi_r),
                                cy + px*math.sin(aphi_r) + py*math.cos(aphi_r)))
            x, y = ex, ey
        elif c == 'Z':
            cur.append((sx, sy))
            x, y = sx, sy
    return polys

def rasterise(svg_path, out_px, ink_rgb, ss=4):
    ds = re.findall(r'<path[^>]*\bd="([^"]+)"', svg_path)
    d = " ".join(ds)
    vb = re.search(r'viewBox="([\d.]+) ([\d.]+) ([\d.]+) ([\d.]+)"', svg_path)
    vs_w, vs_h = float(vb.group(3)), float(vb.group(4))
    polys = parse_path(d)
    # edges
    edges = []
    for poly in polys:
        pts = poly
        for j in range(len(pts)):
            x1, y1 = pts[j]
            x2, y2 = pts[(j+1) % len(pts)]
            if (x1, y1) != (x2, y2):
                edges.append((x1, y1, x2, y2))
    sx = out_px / vs_w
    sy = out_px / vs_h
    out = []
    N = out_px * out_px
    for py in range(out_px):
        for px in range(out_px):
            hits = 0
            for syy in range(ss):
                yc = (py + (syy + 0.5)/ss) / sy
                for sxx in range(ss):
                    xc = (px + (sxx + 0.5)/ss) / sx
                    wn = 0
                    for (x1, y1, x2, y2) in edges:
                        if (y1 <= yc < y2) and \
                           (xc < x1 + (yc-y1)*(x2-x1)/(y2-y1)):
                            wn += 1
                        elif (y2 <= yc < y1) and \
                             (xc < x1 + (yc-y1)*(x2-x1)/(y2-y1)):
                            wn -= 1
                    if wn != 0:
                        hits += 1
            cov = hits / (ss*ss)
            if cov <= 0:
                out.append(0)
            else:
                a = int(round(255*cov))
                out.append((a << 24) | (ink_rgb[0] << 16) |
                           (ink_rgb[1] << 8) | ink_rgb[2])
    return out

def centre_h(arr, n):
    """Shift ink horizontally so it is centred on its ink centroid.
    Fluent glyphs often have asymmetric empty margins (wifi arcs are left-
    heavy, globes symmetric); centring makes the corner icon sit evenly
    next to the text no matter the source shape."""
    cols = [sum(arr[y * n + x] for y in range(n)) for x in range(n)]
    tot = sum(cols)
    if tot == 0:
        return arr
    cx = sum(x * c for x, c in enumerate(cols)) / tot
    shift = int(round((n - 1) / 2.0 - cx))
    out = [0] * (n * n)
    for y in range(n):
        for x in range(n):
            nx = x + shift
            if 0 <= nx < n:
                out[y * n + nx] = arr[y * n + x]
    return out

def emit_c(name, arr, per_line=4):
    lines = []
    for i in range(0, len(arr), per_line):
        rows = ", ".join("0x%08Xu" % v for v in arr[i:i+per_line])
        lines.append("    " + rows + ",")
    body = "\n".join(lines)
    return "static const uint32_t %s[%d] = {\n%s\n};\n" % (name, len(arr), body)

if __name__ == "__main__":
    # An optional path to the unpacked @fluentui/svg-icons icons directory.
    base = Path(sys.argv[1]) if len(sys.argv) > 1 else Path(tempfile.gettempdir()) / "fluent_icons/package/icons"
    ink = (0xc4, 0xc8, 0xd2)     # neutral grey, matches net text colour
    out_px = 18                  # rasterised at 18px (~ text line box height);
                             # net_icons.h keeps 18px arrays, menu labels the
                             # image objects at line height with zoom scaling
    eth = centre_h(rasterise((base / "virtual_network_24_regular.svg").read_text(),
                             out_px, ink, ss=8), out_px)
    wifi = centre_h(rasterise((base / "wifi_1_24_regular.svg").read_text(),
                              out_px, ink, ss=8), out_px)
    off = centre_h(rasterise((base / "wifi_off_24_regular.svg").read_text(),
                             out_px, ink, ss=8), out_px)
    out = ["/* Generated from Microsoft Fluent System Icons (MIT License).",
           " * Source: @fluentui/svg-icons npm package (registry.npmjs.org),",
           " * icons virtual_network_24_regular.svg (wired),",
           " * wifi_1_24_regular.svg (3-arc wifi, Win11 tray glyph) and",
           " * wifi_off_24_regular.svg (struck-through wifi, disconnected).",
           " * Rasterised offline to ARGB8888 u32, " + str(out_px) + "x" +
           str(out_px) + ", ink #c4c8d2.",
           " * Regenerate rather than edit by hand. */",
           "#ifndef __NET_ICONS_H__",
           "#define __NET_ICONS_H__",
           "",
           "#define NET_ICON_W %d" % out_px,
           "#define NET_ICON_H %d" % out_px,
           "",
           emit_c("g_fluent_eth_argb", eth),
           emit_c("g_fluent_wifi_argb", wifi),
           emit_c("g_fluent_wifi_off_argb", off),
           "#endif /* __NET_ICONS_H__ */",
           ""]
    target = Path(__file__).resolve().parents[1] / "apps/menu/src/net_icons.h"
    target.write_text("\n".join(out), encoding="utf-8")
    print("written: net_icons.h", len(eth), len(wifi))