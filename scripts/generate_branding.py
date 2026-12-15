# SPDX-FileCopyrightText: 2026 Pinho
# SPDX-License-Identifier: GPL-3.0-or-later

"""Generate clean monochrome icon and Inno Setup wizard images."""
from __future__ import annotations

from pathlib import Path
from PIL import Image, ImageDraw, ImageFont

ROOT = Path(__file__).resolve().parent.parent
ASSETS = ROOT / "packaging/assets"
FONT_PATH = ROOT / "ui/qml/fonts/Inter.ttf"


def draw_emblem(draw: ImageDraw.ImageDraw, cx: float, cy: float, size: float, fg: tuple[int, int, int, int]) -> None:
    """Draw the geometric bar + play triangle logo matching Main.qml."""
    half = size / 2.0
    x0 = cx - half
    y0 = cy - half
    bar_w = size * (4.0 / 14.0)
    bar_r = max(1.0, size * 0.04)
    draw.rounded_rectangle([x0, y0, x0 + bar_w, y0 + size], radius=bar_r, fill=fg)
    tri_x0 = x0 + size * (7.0 / 14.0)
    tri_x1 = x0 + size
    tri_y0 = y0 + size * (2.0 / 14.0)
    tri_ym = y0 + size * 0.5
    tri_y1 = y0 + size * (12.0 / 14.0)
    draw.polygon([(tri_x0, tri_y0), (tri_x1, tri_ym), (tri_x0, tri_y1)], fill=fg)


def render_app_badge(canvas_px: int, dark_badge: bool = True, pad_ratio: float = 0.08, supersample: int = 4) -> Image.Image:
    s = canvas_px * supersample
    img = Image.new("RGBA", (s, s), (0, 0, 0, 0))
    draw = ImageDraw.Draw(img)
    pad = s * pad_ratio
    box = [pad, pad, s - pad, s - pad]
    radius = s * 0.22
    bg = (22, 22, 22, 255) if dark_badge else (245, 245, 245, 255)
    border = (52, 52, 52, 255) if dark_badge else (212, 212, 212, 255)
    fg = (242, 242, 242, 255) if dark_badge else (23, 23, 23, 255)
    draw.rounded_rectangle(box, radius=radius, fill=bg, outline=border, width=max(1, int(round(s * 0.022))))
    draw_emblem(draw, s * 0.5, s * 0.5, s * 0.44, fg)
    return img.resize((canvas_px, canvas_px), Image.Resampling.LANCZOS)


def make_sidebar(dark: bool) -> Image.Image:
    w, h = 328, 628
    scale = 3
    sw, sh = w * scale, h * scale
    bg = (0, 0, 0, 255) if dark else (255, 255, 255, 255)
    divider = (48, 48, 48, 255) if dark else (214, 214, 214, 255)
    title_col = (255, 255, 255, 255) if dark else (0, 0, 0, 255)
    sub_col = (170, 170, 170, 255) if dark else (84, 84, 84, 255)
    meta_col = (120, 120, 120, 255) if dark else (128, 128, 128, 255)

    img = Image.new("RGBA", (sw, sh), bg)
    draw = ImageDraw.Draw(img)

    draw.rectangle([sw - scale, 0, sw, sh], fill=divider)

    badge_size = 84
    badge = render_app_badge(badge_size * scale, dark_badge=not dark, pad_ratio=0.04, supersample=2)
    bx = (sw - badge.width) // 2
    by = 172 * scale
    img.alpha_composite(badge, (bx, by))

    font_title = ImageFont.truetype(str(FONT_PATH), 26 * scale)
    font_sub = ImageFont.truetype(str(FONT_PATH), 13 * scale)
    font_meta = ImageFont.truetype(str(FONT_PATH), 11 * scale)

    title = "Editor"
    tb = draw.textbbox((0, 0), title, font=font_title)
    draw.text(((sw - (tb[2] - tb[0])) // 2, by + badge.height + 24 * scale), title, font=font_title, fill=title_col)

    sub = "por Pinho"
    sb = draw.textbbox((0, 0), sub, font=font_sub)
    sub_y = by + badge.height + 60 * scale
    draw.text(((sw - (sb[2] - sb[0])) // 2, sub_y), sub, font=font_sub, fill=sub_col)

    div_y = sub_y + 34 * scale
    div_half = 24 * scale
    draw.line([(sw // 2 - div_half, div_y), (sw // 2 + div_half, div_y)], fill=divider, width=scale)

    meta = "Windows x64 · GPLv3"
    mb = draw.textbbox((0, 0), meta, font=font_meta)
    draw.text(((sw - (mb[2] - mb[0])) // 2, sh - 46 * scale), meta, font=font_meta, fill=meta_col)

    return img.resize((w, h), Image.Resampling.LANCZOS).convert("RGB")


def main() -> int:
    ASSETS.mkdir(parents=True, exist_ok=True)
    if not FONT_PATH.is_file():
        raise FileNotFoundError(f"Font not found: {FONT_PATH}")

    ico_base = render_app_badge(256, dark_badge=True, pad_ratio=0.06, supersample=4)
    ico_sizes = [(16, 16), (24, 24), (32, 32), (48, 48), (64, 64), (128, 128), (256, 256)]
    ico_base.save(ASSETS / "editor.ico", format="ICO", sizes=ico_sizes)

    make_sidebar(dark=False).save(ASSETS / "wizard-sidebar-light.png", format="PNG")
    make_sidebar(dark=True).save(ASSETS / "wizard-sidebar-dark.png", format="PNG")

    small_light = render_app_badge(110, dark_badge=True, pad_ratio=0.14, supersample=4)
    small_dark = render_app_badge(110, dark_badge=False, pad_ratio=0.14, supersample=4)
    small_light.save(ASSETS / "wizard-small-light.png", format="PNG")
    small_dark.save(ASSETS / "wizard-small-dark.png", format="PNG")
    print(f"Generated branding assets in {ASSETS}")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
