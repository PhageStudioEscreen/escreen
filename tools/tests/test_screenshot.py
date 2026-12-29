"""Synthetic scanouts; never contact a workstation, display or live ADB device."""
import base64
import hashlib
from pathlib import Path
import tempfile
from types import SimpleNamespace
import unittest
from unittest.mock import Mock
import zlib

from tools.escreen_cli import CommandError, screenshot


def frame(fmt="XR24"):
    step, pitch = (4, 1024) if fmt == "XR24" else (2, 512)
    data = bytearray(b"\xab" * (pitch*536))
    for x, y, value in [(0, 0, 0xf800), (535, 0, 0x07e0), (0, 239, 0x001f), (535, 239, 0xffff), (12, 43, 0)]:
        pos = x*pitch + (239-y)*step
        if step == 4:
            data[pos:pos+4] = bytes([255 if value & 31 else 0, 255 if value & 2016 else 0, 255 if value >> 11 else 0, 7])
        else:
            data[pos:pos+2] = value.to_bytes(2, "little")
    return dict(width=240, height=536, format=fmt, planes=1, stride=pitch, bytes=len(data), request_id="test-01",
                recipient="agent", sha256=hashlib.sha256(data).hexdigest(), data=base64.b64encode(data).decode())


class Screenshot(unittest.TestCase):
    def setUp(self):
        tmp = tempfile.TemporaryDirectory()
        self.addCleanup(tmp.cleanup)
        self.out = Path(tmp.name)/"test.png"
        args = SimpleNamespace(out=self.out, inline=False, request_id="test-01", timeout=120)
        self.device = SimpleNamespace(args=args, call=Mock(return_value=frame()))

    def test_inverse_rotation_and_color(self):
        for fmt in ("XR24", "RG16"):
            png = screenshot.encode(frame(fmt))
            self.assertEqual(png[:8], b"\x89PNG\r\n\x1a\n")
            self.assertEqual(png[16:24], b"\0\0\x02\x18\0\0\0\xf0")
            rgb = zlib.decompress(png[41:-16])
            self.assertEqual(len(rgb), 1609*240)
            for x, y, color in [(0, 0, "ff0000"), (535, 0, "00ff00"), (0, 239, "0000ff"),
                                (535, 239, "ffffff"), (12, 43, "000000")]:
                pos = y*1609 + 1 + x*3
                self.assertEqual(rgb[pos:pos+3].hex(), color)

    def test_rejects_malformed_frames_and_wrong_recipient(self):
        data = frame()
        for override, error in [({"planes": 2}, "FRAME_LAYERS"), ({"stride": 8}, "FRAME_STRIDE"),
                                ({"format": "NV12"}, "FRAME_MODE"), ({"height": 240}, "FRAME_MODE"),
                                ({"recipient": "compiler"}, "BAD_REPLY"), ({"request_id": "old"}, "BAD_REPLY"),
                                ({"sha256": "0"*64}, "FRAME_HASH"), ({"data": data["data"][:-4]}, "FRAME_SIZE")]:
            self.device.call.return_value = dict(data, **override)
            with self.assertRaises(CommandError) as caught:
                screenshot.capture(self.device, dict(can_request_screen=True))
            self.assertEqual(caught.exception.code, error)
            self.assertFalse(self.out.exists())

    def test_private_output_never_overwritten_or_inline_by_default(self):
        with self.assertRaises(CommandError):
            screenshot.capture(self.device, dict(can_request_screen=False))
        self.device.call.assert_not_called()
        result, artifacts = screenshot.capture(self.device, dict(can_request_screen=True))
        self.assertNotIn("png", result["screenshot"])
        self.assertEqual(hashlib.sha256(self.out.read_bytes()).hexdigest(), artifacts[0]["sha256"])
        self.assertFalse(self.out.stat().st_mode & 0o077)
        with self.assertRaises(CommandError) as caught:
            screenshot.capture(self.device, dict(can_request_screen=True))
        self.assertEqual(caught.exception.code, "OUTPUT_EXISTS")
        self.device.call.assert_called_once()
        self.assertEqual(list(self.out.parent.iterdir()), [self.out])
