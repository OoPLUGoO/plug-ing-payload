#!/usr/bin/env python3
"""Generate frameless Retro Vector 'pl[plug=u]g / [cord=i]ng' PNG icons for PS5 Media Tab & PWA."""

from __future__ import annotations

from pathlib import Path
from PIL import Image, ImageDraw, ImageFilter, ImageFont

APP_ROOT = Path(__file__).resolve().parent.parent
STATIC_ICONS = APP_ROOT / "static" / "icons"
PS5_ASSETS = APP_ROOT / "ps5-payload" / "assets"


def load_font(size: int) -> ImageFont.FreeTypeFont:
    candidates = [
        r"C:\Windows\Fonts\ARLRDBD.TTF",   # Arial Rounded MT Bold
        r"C:\Windows\Fonts\arialbd.ttf",
        r"C:\Windows\Fonts\seguib.ttf",
        r"C:\Windows\Fonts\trebucbd.ttf",
        r"C:\Windows\Fonts\calibrib.ttf",
    ]
    for p in candidates:
        if Path(p).exists():
            return ImageFont.truetype(p, size=size)
    return ImageFont.load_default()


def render_frameless_retro_icon(out_size: int = 512) -> Image.Image:
    # Render at 1024x1024 for silky anti-aliasing
    S = 1024
    img = Image.new("RGBA", (S, S), (8, 9, 13, 255))

    # Subtle radial OLED carbon glow in center (completely frameless - zero border!)
    glow = Image.new("RGBA", (S, S), (0, 0, 0, 0))
    gd = ImageDraw.Draw(glow)
    gd.ellipse((110, 80, S - 110, S - 140), fill=(229, 231, 235, 34))
    glow = glow.filter(ImageFilter.GaussianBlur(radius=140))
    img = Image.alpha_composite(img, glow)

    # Subtle retro silver-amber prong glow
    pglow = Image.new("RGBA", (S, S), (0, 0, 0, 0))
    pd = ImageDraw.Draw(pglow)
    pd.ellipse((430, 220, 620, 420), fill=(255, 226, 150, 52))
    pglow = pglow.filter(ImageFilter.GaussianBlur(radius=52))
    img = Image.alpha_composite(img, pglow)

    f_big = load_font(312)
    f_small = load_font(256)

    def draw_mark(draw: ImageDraw.ImageDraw, dx: int, dy: int, main_col, prong_col):
        # "pl" on the left
        draw.text((132 + dx, 230 + dy), "pl", font=f_big, fill=main_col)

        # Two plug prongs forming the top of "u"
        p_w, p_h = 40, 114
        p1_x = 466 + dx
        p2_x = 554 + dx
        p_y = 286 + dy
        draw.rounded_rectangle((p1_x, p_y, p1_x + p_w, p_y + p_h), radius=14, fill=prong_col)
        draw.rounded_rectangle((p2_x, p_y, p2_x + p_w, p_y + p_h), radius=14, fill=prong_col)

        # Plug body (rounded bottom forming "u")
        bx0, by0, bx1, by1 = 434 + dx, 386 + dy, 626 + dx, 558 + dy
        draw.rounded_rectangle((bx0, by0, bx1, by1), radius=72, fill=main_col)
        # Flatten top shoulders of plug body cleanly
        draw.rounded_rectangle((bx0, by0, bx1, by0 + 78), radius=16, fill=main_col)

        # Vertical cord forming the "i" of "ing"
        cx0, cy0, cx1, cy1 = 505 + dx, 542 + dy, 555 + dx, 892 + dy
        draw.rounded_rectangle((cx0, cy0, cx1, cy1), radius=20, fill=main_col)

        # "g" on the right of top word ("plug")
        draw.text((650 + dx, 230 + dy), "g", font=f_big, fill=main_col)

        # "ng" next to vertical cord ("ing")
        draw.text((586 + dx, 560 + dy), "ng", font=f_small, fill=main_col)

    # Layer 1: Retro 3D extrusion shadow (warm muted titanium/amber retro offset)
    layer_sh = Image.new("RGBA", (S, S), (0, 0, 0, 0))
    d_sh = ImageDraw.Draw(layer_sh)
    draw_mark(d_sh, 26, 28, (148, 163, 184, 145), (148, 163, 184, 145))
    img = Image.alpha_composite(img, layer_sh)

    # Layer 2: Crisp creamy off-white retro foreground + metallic silver/gold prongs
    layer_fg = Image.new("RGBA", (S, S), (0, 0, 0, 0))
    d_fg = ImageDraw.Draw(layer_fg)
    draw_mark(d_fg, 0, 0, (255, 249, 238, 255), (214, 220, 230, 255))
    img = Image.alpha_composite(img, layer_fg)

    return img.convert("RGB").resize((out_size, out_size), Image.Resampling.LANCZOS)


def main() -> int:
    STATIC_ICONS.mkdir(parents=True, exist_ok=True)
    PS5_ASSETS.mkdir(parents=True, exist_ok=True)

    icon512 = render_frameless_retro_icon(512)
    icon512.save(PS5_ASSETS / "icon0.png", format="PNG", optimize=True)
    icon512.save(STATIC_ICONS / "icon-512.png", format="PNG", optimize=True)

    icon512.resize((192, 192), Image.Resampling.LANCZOS).save(STATIC_ICONS / "icon-192.png", format="PNG", optimize=True)
    icon512.resize((180, 180), Image.Resampling.LANCZOS).save(STATIC_ICONS / "apple-touch-icon.png", format="PNG", optimize=True)
    icon512.resize((64, 64), Image.Resampling.LANCZOS).save(STATIC_ICONS / "favicon.png", format="PNG", optimize=True)

    print(f"[OK] Generated frameless Retro plug-ing icons:")
    print(f"     - {PS5_ASSETS / 'icon0.png'} ({(PS5_ASSETS / 'icon0.png').stat().st_size:,} bytes)")
    print(f"     - {STATIC_ICONS / 'icon-512.png'}")
    print(f"     - {STATIC_ICONS / 'icon-192.png'}")
    print(f"     - {STATIC_ICONS / 'apple-touch-icon.png'}")
    print(f"     - {STATIC_ICONS / 'favicon.png'}")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
