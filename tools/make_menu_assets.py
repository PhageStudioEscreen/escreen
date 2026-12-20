#!/usr/bin/env python3
"""menu v2 运行素材生成器:极光视频背景 + 选中光环 + 渐隐分割线。

产物写入 $PGS_SHARE_DIR/apps/menu/resources/(默认指向 Buildroot target):
  aurora_536x240.mp4    191 屏视频背景(无缝循环,H.264 baseline yuv420p)
  aurora_800x480.mp4    229 屏视频背景
  ring.png              选中卡光环(渐变描边+外发光,168x168 RGBA)
  divider_536.png       顶部/底部渐隐分割线(粉→紫,alpha 两端渐隐,5px 高)
  divider_800.png       同上(800px 宽)

极光参数复刻自 Figma "menu v2 (optimized)"(= logo v14 同款 aurora):
  暗色渐变底 #040407→#09090e,4 个品牌色椭圆 blob 重模糊(0.13W)后
  screen 叠加,亮度 0.42。视频里每个 blob 以不同周期/相位的正弦漂移,
  周期取整循环数保证首尾帧无缝。

用法:
  python3 tools/make_menu_assets.py [--out DIR] [--fps 10] [--seconds 24]
需要:PIL + 宿主机 ffmpeg(CLI)。
"""
import argparse
import math
import os
import subprocess
import sys

from PIL import Image, ImageChops, ImageDraw, ImageEnhance, ImageFilter

HERE = os.path.dirname(os.path.abspath(__file__))
DEFAULT_SHARE = os.path.abspath(os.path.join(
    HERE, "../../sdk/buildroot/output/rockchip_rk3506_pgs/target/usr/lib/pgs"))

# (x0, y0, x1, y1) 相对屏幕宽高;颜色为 v14 的 blob 色
BLOBS = [
    (-0.28, 0.45, 0.50, 1.55, (120, 32, 88)),
    (0.58, -0.60, 1.32, 0.52, (38, 64, 122)),
    (-0.18, -0.40, 0.32, 0.32, (58, 36, 96)),
    (0.62, 0.62, 1.25, 1.40, (24, 40, 78)),
]
# 每个 blob 的漂移参数:振幅(px@536,按 W 缩放)、x/y 循环周期数、相位
DRIFT = [
    (0.07, 1, 2, 0.00),
    (0.055, 2, 1, 0.33),
    (0.08, 1, 1, 0.66),
    (0.06, 2, 2, 0.50),
]
BLOB_BRIGHTNESS = 0.55
MARGIN = 64          # blob 层出帧边距(px),足够覆盖最大漂移
PULSE_PERIOD = 2     # 整体亮度慢脉冲周期数(整循环保证无缝)
PULSE_AMOUNT = 0.08  # 脉冲幅度(相对亮度)


def dark_base(W, H, top=(4, 4, 7), bot=(9, 9, 14)):
    img = Image.new("RGB", (1, H))
    px = img.load()
    for y in range(H):
        t = y / max(1, H - 1)
        px[0, y] = tuple(int(top[i] + (bot[i] - top[i]) * t) for i in range(3))
    return img.resize((W, H), Image.BILINEAR)


def blob_layer(W, H, x0, y0, x1, y1, color):
    """单个 blob 的预渲染层(带 MARGIN 边距、已模糊+调亮)。"""
    LW, LH = W + 2 * MARGIN, H + 2 * MARGIN
    layer = Image.new("RGB", (LW, LH), (0, 0, 0))
    dr = ImageDraw.Draw(layer)
    dr.ellipse([MARGIN + x0 * W, MARGIN + y0 * H,
                MARGIN + x1 * W, MARGIN + y1 * H], fill=color)
    layer = layer.filter(ImageFilter.GaussianBlur(W * 0.13))
    return ImageEnhance.Brightness(layer).enhance(BLOB_BRIGHTNESS)


def render_frame(base, layers, W, H, t):
    """t∈[0,1):按相位平移各 blob 层并 screen 叠加到暗底上,
    最后乘整体慢脉冲(整周期数,首尾帧一致)。"""
    frame = base.copy()
    for layer, (amp, kx, ky, ph) in zip(layers, DRIFT):
        a = amp * W
        dx = int(round(a * math.sin(2 * math.pi * (kx * t + ph))))
        dy = int(round(a * math.cos(2 * math.pi * (ky * t + ph * 0.7))))
        x0, y0 = MARGIN - dx, MARGIN - dy
        crop = layer.crop((x0, y0, x0 + W, y0 + H))
        frame = ImageChops.screen(frame, crop)
    pulse = 1.0 + PULSE_AMOUNT * math.sin(2 * math.pi * PULSE_PERIOD * t)
    return ImageEnhance.Brightness(frame).enhance(pulse)


def make_aurora_mp4(W, H, out_path, fps, n_frames):
    base = dark_base(W, H)
    layers = [blob_layer(W, H, *b[:4], b[4]) for b in BLOBS]

    cmd = ["ffmpeg", "-y", "-loglevel", "error",
           "-f", "rawvideo", "-pix_fmt", "rgb24", "-s", f"{W}x{H}",
           "-r", str(fps), "-i", "-",
           "-c:v", "libx264", "-preset", "slow", "-crf", "23",
           "-pix_fmt", "yuv420p", out_path]
    proc = subprocess.Popen(cmd, stdin=subprocess.PIPE)
    for i in range(n_frames):
        frame = render_frame(base, layers, W, H, i / n_frames)
        proc.stdin.write(frame.tobytes())
        if i % 40 == 0:
            print(f"  {out_path}: frame {i}/{n_frames}")
    proc.stdin.close()
    if proc.wait() != 0:
        raise SystemExit(f"ffmpeg failed for {out_path}")
    print(f"  wrote {out_path}")


def make_ring(out_path, size=168):
    """选中卡光环:圆角方描边(粉→橙→紫角度渐变)+高斯外发光。"""
    cx = cy = (size - 1) / 2.0
    half, radius = 55.0, 24.0          # 描边中心线:110px 方、圆角 24
    stroke = 1.6                        # 描边半宽
    stops = [(236, 72, 153), (249, 115, 22), (168, 85, 247)]  # 粉/橙/紫

    def grad(theta01):
        """theta01∈[0,1) 沿周长取渐变颜色。"""
        f = theta01 * 3.0
        i = int(f) % 3
        j = (i + 1) % 3
        u = f - math.floor(f)
        return tuple(int(stops[i][k] + (stops[j][k] - stops[i][k]) * u)
                     for k in range(3))

    def sd_rounded_box(px, py):
        qx, qy = abs(px - cx) - (half - radius), abs(py - cy) - (half - radius)
        ox, oy = max(qx, 0.0), max(qy, 0.0)
        return math.hypot(ox, oy) + min(max(qx, qy), 0.0) - radius

    img = Image.new("RGBA", (size, size), (0, 0, 0, 0))
    px = img.load()
    for y in range(size):
        for x in range(size):
            d = sd_rounded_box(x, y)
            theta = (math.atan2(y - cy, x - cx) / (2 * math.pi)) % 1.0
            r_g, g_g, b_g = grad(theta)
            # 描边:|d|<stroke 的平滑带
            a_stroke = max(0.0, min(1.0, (stroke - abs(d)) / stroke + 0.5))
            # 外发光:距描边越远越淡
            glow = 0.5 * math.exp(-(max(d, 0.0) / 9.0) ** 2) if d > 0 else 0.0
            a = max(a_stroke, glow)
            if a <= 0.01:
                continue
            # 发光偏白一点,描边用渐变原色
            mix = 0.18 * glow / a if a > 0 else 0.0
            r = int(r_g + (255 - r_g) * mix)
            g = int(g_g + (255 - g_g) * mix)
            b = int(b_g + (255 - b_g) * mix)
            px[x, y] = (r, g, b, int(255 * min(1.0, a)))
    img.save(out_path)
    print(f"  wrote {out_path}")


def make_divider(W, out_path, height=5, peak=170):
    """两端渐隐的粉→紫渐变分割线。

    高度 5px(原 3px):屏外壳会遮挡最外缘行,3px 贴边条只剩半截;
    5px 加粗后即使边缘 1-2 行被遮,仍留有实色核心行完整可读。"""
    pink, purple = (236, 72, 153), (124, 58, 237)
    img = Image.new("RGBA", (W, height), (0, 0, 0, 0))
    px = img.load()
    for x in range(W):
        u = x / max(1, W - 1)
        alpha = int(peak * (math.sin(math.pi * u) ** 0.7))
        col = tuple(int(pink[k] + (purple[k] - pink[k]) * u) for k in range(3))
        for y in range(height):
            # 竖向也柔化:中间行实、上下行半透明
            vy = 1.0 if height == 1 else 1.0 - abs(y - (height - 1) / 2) / (height / 2) * 0.6
            px[x, y] = (*col, int(alpha * vy))
    img.save(out_path)
    print(f"  wrote {out_path}")


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--out", default=os.path.join(os.getenv("PGS_SHARE_DIR", DEFAULT_SHARE), "apps/menu/resources"))
    ap.add_argument("--fps", type=int, default=10)
    ap.add_argument("--seconds", type=int, default=24)
    args = ap.parse_args()

    os.makedirs(args.out, exist_ok=True)
    n = args.fps * args.seconds

    print(f"输出目录: {args.out}")
    print("生成极光视频(无缝循环)...")
    make_aurora_mp4(536, 240, os.path.join(args.out, "aurora_536x240.mp4"),
                    args.fps, n)
    make_aurora_mp4(800, 480, os.path.join(args.out, "aurora_800x480.mp4"),
                    args.fps, n)

    print("生成光环/分割线...")
    make_ring(os.path.join(args.out, "ring.png"))
    make_divider(536, os.path.join(args.out, "divider_536.png"))
    make_divider(800, os.path.join(args.out, "divider_800.png"))
    print("完成。")


if __name__ == "__main__":
    sys.exit(main())