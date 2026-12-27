"""Turn one approved DRM scanout into a landscape EScreen 1.91 screenshot."""
import base64
import hashlib
import os
import struct
import tempfile
import zlib

from . import CommandError, check

WIDTH, HEIGHT = 536, 240


def chunk(kind, data):
    return struct.pack(">I", len(data)) + kind + data + struct.pack(">I", zlib.crc32(kind + data))


def encode(frame):
    """Inverse of LVGL rotate270_argb8888: logical (x,y) -> scanout (239-y,x)."""
    fmt = frame.get("format")
    check(type(frame.get("planes")) is int and frame["planes"] == 1,
          "FRAME_LAYERS", "只支持单层全屏显示，请关闭叠加图层")
    check(frame.get("width") == HEIGHT and frame.get("height") == WIDTH and fmt in ("XR24", "RG16"),
          "FRAME_MODE", "只支持 ESCREEN 1.91 的 240 × 536 线性 XRGB8888 或 RGB565 帧")
    pitch = frame.get("stride")
    step = 4 if fmt == "XR24" else 2
    check(type(pitch) is int and HEIGHT * step <= pitch <= 1280 and pitch % step == 0,
          "FRAME_STRIDE", "扫描行跨度与像素格式不匹配")
    size = WIDTH * pitch
    check(frame.get("bytes") == size and isinstance(frame.get("data"), str)
          and len(frame["data"]) == (size + 2) // 3 * 4, "FRAME_SIZE", "帧长度不正确或数据不完整")
    try:
        data = base64.b64decode(frame["data"], validate=True)
    except ValueError as exc:
        raise CommandError("FRAME_SIZE", "帧数据编码无效") from exc
    check(len(data) == size and hashlib.sha256(data).hexdigest() == frame.get("sha256"),
          "FRAME_HASH", "收到的帧与设备回执不匹配")
    # PNG filter byte 0 followed by tightly packed RGB. Never copy scanline padding.
    rows = bytearray((1 + WIDTH * 3) * HEIGHT)
    for y in range(HEIGHT):
        start = (HEIGHT - 1 - y) * step
        pos = y * (1 + WIDTH * 3) + 1
        if step == 4:
            for channel in range(3):
                rows[pos+channel:pos+WIDTH*3:3] = data[start+2-channel::pitch]
        else:
            for src in range(start, size, pitch):
                pixel = data[src] | data[src+1] << 8
                r, g, b = pixel >> 11, (pixel >> 5) & 63, pixel & 31
                rows[pos] = (r << 3) | (r >> 2)
                rows[pos+1] = (g << 2) | (g >> 4)
                rows[pos+2] = (b << 3) | (b >> 2)
                pos += 3
    header = struct.pack(">IIBBBBB", WIDTH, HEIGHT, 8, 2, 0, 0, 0)
    return b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", header) + chunk(b"IDAT", zlib.compress(rows)) + chunk(b"IEND", b"")


def capture(device, result):
    args = device.args
    check(result["can_request_screen"], "DENIED", "请使用支持单次截图的客户端和独立截图授权")
    if args.out is not None:
        check(args.out.parent.is_dir() and not os.path.lexists(args.out), "OUTPUT_EXISTS", "指定一个新文件，不覆盖旧截图")
    frame = device.call("adb", "frame", "--request-id="+args.request_id,
                        "--timeout", str(args.timeout), timeout=args.timeout+60)
    check(frame.get("request_id") == args.request_id and
          (frame.get("recipient") in ("keyboard", "compiler") if args.inline else frame.get("recipient") == "agent"),
          "BAD_REPLY", "截图请求号或接收方不匹配")
    png = encode(frame)
    info = dict(width=WIDTH, height=HEIGHT, bytes=len(png), sha256=hashlib.sha256(png).hexdigest(),
                frame_sha256=frame["sha256"], request_id=args.request_id, recipient=frame["recipient"])
    result["screenshot"] = info
    if args.inline:
        info["png"] = base64.b64encode(png).decode("ascii")
        return result, []
    with tempfile.NamedTemporaryFile(dir=args.out.parent) as output:
        output.write(png)
        output.flush()
        os.link(output.name, args.out)
    return result, [dict(file=args.out.name, bytes=len(png), sha256=info["sha256"])]
