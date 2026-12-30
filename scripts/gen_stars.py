#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""
gen_stars.py —— 程序化生成等距柱状投影星空贴图（黑底 + 稀疏随机恒星 + 暗淡银河带）。

用法：
    python gen_stars.py                          # 生成到脚本同目录 stars_space_generated.png
    python gen_stars.py -o out.png               # 指定输出路径
    python gen_stars.py --width 1024 --height 512 --seed 7

说明：
    - 只依赖 Python 标准库（math / random / struct / zlib），不需要安装 PIL 等第三方库。
    - 默认输出在脚本所在目录，不会改动或覆盖 assets/stars_space.png；确实要替换场景贴图时，
      请自行备份原文件后再手动复制/改名。
    - 风格对应原场景贴图：2048x1024 等距柱状、黑底、稀疏星点沿一条倾斜的暗淡银河带聚集，
      随机种子固定时结果完全可复现。
"""

from __future__ import annotations

import argparse
import math
import os
import random
import struct
import time
import zlib


def write_png(path: str, width: int, height: int, rgb: bytearray) -> None:
    """把紧凑排列的 RGB 字节缓冲写成 8-bit RGB PNG（仅用标准库）。"""
    stride = width * 3
    raw = bytearray((stride + 1) * height)
    for y in range(height):
        dst = y * (stride + 1)
        raw[dst] = 0  # PNG 行过滤类型 0（None）
        raw[dst + 1:dst + 1 + stride] = rgb[y * stride:(y + 1) * stride]

    def chunk(tag: bytes, data: bytes) -> bytes:
        return (struct.pack(">I", len(data)) + tag + data +
                struct.pack(">I", zlib.crc32(tag + data) & 0xFFFFFFFF))

    png = (b"\x89PNG\r\n\x1a\n" +
           chunk(b"IHDR", struct.pack(">IIBBBBB", width, height, 8, 2, 0, 0, 0)) +
           chunk(b"IDAT", zlib.compress(bytes(raw), 9)) +
           chunk(b"IEND", b""))
    with open(path, "wb") as f:
        f.write(png)


def generate(width: int, height: int, seed: int = 20261217) -> bytearray:
    rng = random.Random(seed)
    buf = bytearray(width * height * 3)

    # ---------- 1. 暗淡银河带：一条随经度起伏的亮带 + 云状明暗变化 ----------
    inv_h = 1.0 / height
    band_center = [0.0] * width   # 每个经度上银河带中心的归一化纬度（0 上、1 下）
    band_cloud = [0.0] * width    # 云状明暗系数（0.22 ~ 1.0）
    for x in range(width):
        u = (x + 0.5) / width
        a = 2.0 * math.pi * u
        band_center[x] = 0.50 + 0.16 * math.sin(a - 0.7) + 0.05 * math.sin(2.0 * a + 0.9)
        cloud = (0.55 + 0.22 * math.sin(3.0 * a + 0.4) + 0.14 * math.sin(7.0 * a + 1.7) +
                 0.09 * math.sin(13.0 * a + 2.3))
        band_cloud[x] = max(0.22, min(1.0, cloud))

    band_sigma = 0.065
    inv_two_sigma2 = 1.0 / (2.0 * band_sigma * band_sigma)
    peak = (30.0, 32.0, 41.0)   # 带芯亮度，略偏冷白（0~255）

    for y in range(height):
        v = (y + 0.5) * inv_h
        row = y * width * 3
        for x in range(width):
            d = v - band_center[x]
            if abs(d) > 0.145:      # 距带中心超过约 2.2 个 sigma，保持纯黑（也省去 exp 计算）
                continue
            gauss = math.exp(-d * d * inv_two_sigma2) * band_cloud[x]
            if gauss < 0.004:
                continue
            i = row + x * 3
            buf[i] = int(peak[0] * gauss)
            buf[i + 1] = int(peak[1] * gauss)
            buf[i + 2] = int(peak[2] * gauss)

    # ---------- 2. 恒星：球面均匀 + 银河带附近加密，按亮度画成小光斑 ----------
    def star_color() -> tuple:
        t = rng.random()
        if t < 0.62:
            return (235, 240, 255)      # 冷白
        if t < 0.82:
            return (255, 246, 224)      # 暖白
        if t < 0.93:
            return (205, 222, 255)      # 偏蓝
        return (255, 226, 190)          # 偏黄

    def add_star(u: float, lat_rad: float, brightness: float, color: tuple) -> None:
        # 等距柱状映射：经度 u -> x（左右边界环绕相连）；纬度 -pi/2..pi/2 -> y（上为 0，北在上）
        px = u * width
        py = (0.5 - lat_rad / math.pi) * height
        sigma_px = 0.55 if brightness < 0.75 else (0.78 if brightness < 1.0 else 0.95)
        radius = 2 if brightness < 0.85 else 3
        inv2 = 1.0 / (2.0 * sigma_px * sigma_px)
        x0 = int(math.floor(px)) - radius
        y0 = int(math.floor(py)) - radius
        for yy in range(y0, y0 + 2 * radius + 1):
            if yy < 0 or yy >= height:
                continue
            dy = yy + 0.5 - py
            base = yy * width * 3
            for xx in range(x0, x0 + 2 * radius + 1):
                dx = xx + 0.5 - px
                xxw = xx % width   # 允许光斑跨越左右边界环绕
                fall = math.exp(-(dx * dx + dy * dy) * inv2) * brightness
                if fall < 0.02:
                    continue
                i = base + xxw * 3
                for c in range(3):
                    val = buf[i + c] + int(color[c] * fall)
                    buf[i + c] = 255 if val > 255 else val

    # 带外星（球面均匀采样）：约 1500 颗，多数偏暗、少数亮星
    for _ in range(1500):
        u = rng.random()
        lat = math.asin(1.0 - 2.0 * rng.random())
        brightness = 0.30 + 0.70 * (rng.random() ** 3)
        add_star(u, lat, brightness, star_color())

    # 银河带内加密：约 1600 颗，沿带中心 ±0.10 纬度呈高斯分布
    for _ in range(1600):
        u = rng.random()
        x = min(width - 1, int(u * width))
        lat_center = (0.5 - band_center[x]) * math.pi
        lat = lat_center + rng.gauss(0.0, 0.055)
        lat = max(-math.pi * 0.5, min(math.pi * 0.5, lat))
        brightness = 0.22 + 0.55 * (rng.random() ** 2)
        add_star(u, lat, brightness, star_color())

    return buf


def average_luma(buf: bytearray) -> float:
    """RGB 三通道平均亮度（0~255），用于对照“均亮约 2~3/255”的星空风格。"""
    n = len(buf) // 3
    if n == 0:
        return 0.0
    total = 0
    for i in range(0, len(buf), 3):
        total += buf[i] + buf[i + 1] + buf[i + 2]
    return total / (3.0 * n)


def main() -> int:
    parser = argparse.ArgumentParser(
        description="程序化生成等距柱状投影星空贴图（黑底 + 稀疏恒星 + 暗淡银河带，仅用 Python 标准库）")
    parser.add_argument("-o", "--output", default=None,
                        help="输出 PNG 路径（默认：脚本同目录 stars_space_generated.png，不改动 assets/stars_space.png）")
    parser.add_argument("--width", type=int, default=2048, help="输出宽度，默认 2048")
    parser.add_argument("--height", type=int, default=1024, help="输出高度，默认 1024")
    parser.add_argument("--seed", type=int, default=20261217, help="随机种子，默认 20261217（固定种子结果可复现）")
    args = parser.parse_args()

    if args.width < 64 or args.height < 32:
        parser.error("width 至少 64，height 至少 32")

    script_dir = os.path.dirname(os.path.abspath(__file__))
    out = os.path.abspath(args.output) if args.output else os.path.join(script_dir, "stars_space_generated.png")
    protected = os.path.normcase(os.path.join(script_dir, "..", "assets", "stars_space.png"))
    if os.path.normcase(out) == protected:
        parser.error("默认不覆盖 assets/stars_space.png；如确实要替换，请先自行备份，或输出到其它路径")

    t0 = time.time()
    buf = generate(args.width, args.height, args.seed)
    write_png(out, args.width, args.height, buf)
    avg = average_luma(buf)
    print("生成完成：%s" % out)
    print("  尺寸 %dx%d，文件 %.1f KB，平均亮度 %.2f/255，耗时 %.1f s" %
          (args.width, args.height, os.path.getsize(out) / 1024.0, avg, time.time() - t0))
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
