#!/usr/bin/env python3
"""Draws the app icon (the same mark as theme::logo) into assets/icon.png and assets/icon.ico."""
import math, os
from PIL import Image, ImageDraw, ImageFilter

S = 1024
ACCENT = (224, 53, 63, 255)
ACCENT_HI = (255, 77, 87, 255)
PANEL = (20, 24, 34, 255)
TEXT = (232, 234, 240, 255)

img = Image.new("RGBA", (S, S), (0, 0, 0, 0))
c = S / 2
r = S * 0.44
glow = Image.new("RGBA", (S, S), (0, 0, 0, 0))
ImageDraw.Draw(glow).ellipse([c - r * 1.05, c - r * 1.05, c + r * 1.05, c + r * 1.05], fill=(224, 53, 63, 110))
img = Image.alpha_composite(img, glow.filter(ImageFilter.GaussianBlur(S * 0.03)))
d = ImageDraw.Draw(img)
d.ellipse([c - r, c - r, c + r, c + r], fill=PANEL)
w = S * 0.055
rr = r * 0.92
d.ellipse([c - rr, c - rr, c + rr, c + rr], outline=ACCENT, width=int(w))
t = r * 0.42
d.polygon([(c - t * 0.62, c - t), (c - t * 0.62, c + t), (c + t * 0.95, c)], fill=TEXT)
ox, oy = c + r * 0.62, c - r * 0.62
for i in range(3):
    ar = r * (0.16 + 0.15 * i)
    a = 255 - 60 * i
    d.arc([ox - ar, oy - ar, ox + ar, oy + ar], start=-171, end=-99,
          fill=(ACCENT_HI[0], ACCENT_HI[1], ACCENT_HI[2], a), width=int(S * 0.04))

here = os.path.join(os.path.dirname(__file__), "..", "assets")
img.resize((256, 256), Image.LANCZOS).save(os.path.join(here, "icon.png"))
img.save(os.path.join(here, "icon.ico"), sizes=[(16, 16), (24, 24), (32, 32), (48, 48), (64, 64), (128, 128), (256, 256)])
print("icon written")
