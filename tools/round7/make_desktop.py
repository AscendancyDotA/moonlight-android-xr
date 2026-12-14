#!/usr/bin/env python3
#
# A 2560x1440 still of a desktop with small text, the kind of picture the
# owner found unreadable in the round 6 diorama, for the round 7 checks.
#   python tools/round7/make_desktop.py <out.png>
import sys

from PIL import Image, ImageDraw, ImageFont

W, H = 2560, 1440


def font(size):
    for name in ("DejaVuSans.ttf", "/usr/share/fonts/truetype/dejavu/DejaVuSans.ttf",
                 "C:/Windows/Fonts/segoeui.ttf", "arial.ttf"):
        try:
            return ImageFont.truetype(name, size)
        except OSError:
            continue
    return ImageFont.load_default()


def main():
    img = Image.new("RGB", (W, H), (32, 72, 120))
    d = ImageDraw.Draw(img)
    # Wallpaper gradient
    for y in range(H):
        c = int(40 + 60 * y / H)
        d.line([(0, y), (W, y)], fill=(c // 2, c, 120 + c // 2))
    # Taskbar
    d.rectangle([0, H - 60, W, H], fill=(24, 24, 28))
    f16, f20, f28 = font(16), font(20), font(28)
    for i, label in enumerate(("Start", "Files", "Browser", "Terminal", "Mail", "Music")):
        d.text((24 + i * 140, H - 44), label, fill=(230, 230, 230), font=f20)
    d.text((W - 220, H - 44), "14:07  14.12.2026", fill=(230, 230, 230), font=f20)
    # A text window
    x0, y0, x1, y1 = 180, 140, 1460, 1180
    d.rectangle([x0 + 8, y0 + 8, x1 + 8, y1 + 8], fill=(10, 10, 20))
    d.rectangle([x0, y0, x1, y1], fill=(250, 250, 248))
    d.rectangle([x0, y0, x1, y0 + 44], fill=(60, 64, 72))
    d.text((x0 + 16, y0 + 8), "notes.txt - Editor", fill=(240, 240, 240), font=f20)
    text = ("The quick brown fox jumps over the lazy dog 0123456789. "
            "Sphinx of black quartz, judge my vow! Pack my box with five dozen liquor jugs.")
    y = y0 + 64
    size = 14
    while y < y1 - 40:
        f = font(size)
        d.text((x0 + 20, y), f"{size}px  " + text[: 120 - size * 2], fill=(20, 20, 20), font=f)
        y += size + 12
        size = size + 1 if size < 30 else 14
    # A second window with a grid of icons and small labels
    x0, y0, x1, y1 = 1560, 240, 2400, 1000
    d.rectangle([x0, y0, x1, y1], fill=(236, 240, 246))
    d.rectangle([x0, y0, x1, y0 + 44], fill=(40, 90, 160))
    d.text((x0 + 16, y0 + 8), "Pictures", fill=(255, 255, 255), font=f20)
    colours = ((220, 80, 60), (60, 160, 90), (70, 110, 210), (230, 180, 40), (150, 80, 180))
    for r in range(4):
        for c in range(5):
            bx = x0 + 30 + c * 160
            by = y0 + 70 + r * 170
            d.rectangle([bx, by, bx + 120, by + 100], fill=colours[(r + c) % 5])
            d.text((bx, by + 108), f"IMG_{r * 5 + c + 1024}.jpg", fill=(30, 30, 30), font=f16)
    d.text((1560, 1060), "Small print: 11px text below", fill=(255, 255, 255), font=f28)
    d.text((1560, 1110), "Lorem ipsum dolor sit amet, consectetur adipiscing elit.",
           fill=(255, 255, 255), font=font(11))
    img.save(sys.argv[1])


if __name__ == "__main__":
    main()
