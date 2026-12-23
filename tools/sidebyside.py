"""Setzt Bilder nebeneinander (Hilfe beim Prüfen). Aufruf: sidebyside.py aus.png a.png b.png [...]"""
import sys
from PIL import Image

ims = [Image.open(f).convert("RGB") for f in sys.argv[2:]]
h = max(i.height for i in ims)
out = Image.new("RGB", (sum(i.width for i in ims) + 10 * (len(ims) - 1), h), (90, 90, 90))
x = 0
for i in ims:
    out.paste(i, (x, 0))
    x += i.width + 10
k = min(1.0, 2000 / out.width)
out.resize((int(out.width * k), int(out.height * k)), Image.LANCZOS).save(sys.argv[1])
