"""Zeichnet aus packaging/motiz.svg die Logos für das Store-Paket (packaging/windows/store/Assets) und packaging/windows/motiz.ico.
Nur nötig, wenn sich das Symbol ändert; die fertigen Bilder liegen im Projekt. Braucht Pillow und Chrome oder Edge."""
import os
import subprocess
import tempfile
from pathlib import Path

from PIL import Image

ROOT = Path(__file__).resolve().parents[2]
OUT = ROOT / "packaging/windows/store/Assets"
BIG = 1488
svg = (ROOT / "packaging/motiz.svg").read_text(encoding="utf8").replace('viewBox="0 0 128 128"', f'viewBox="8 8 112 112" width="{BIG}" height="{BIG}"')
browsers = [os.path.expandvars(p) for p in (r"%ProgramFiles%\Google\Chrome\Application\chrome.exe", r"%ProgramFiles(x86)%\Microsoft\Edge\Application\msedge.exe")]
with tempfile.TemporaryDirectory(ignore_cleanup_errors=True) as tmp:
    (Path(tmp) / "symbol.html").write_text(f'<!doctype html><meta charset="utf-8"><style>body{{margin:0}}svg{{display:block}}</style>{svg}', encoding="utf8")
    subprocess.run([next(p for p in browsers if os.path.exists(p)), "--headless=new", "--disable-gpu", f"--user-data-dir={tmp}/profil", "--hide-scrollbars",
                    "--default-background-color=00000000", f"--window-size={BIG},{BIG}", f"--screenshot={tmp}/symbol.png", (Path(tmp) / "symbol.html").as_uri()],
                   check=True, capture_output=True, timeout=60)
    big = Image.open(Path(tmp) / "symbol.png").convert("RGBA")
assert big.size == (BIG, BIG) and big.getpixel((0, 0))[3] == 0 and big.getpixel((BIG // 2, 20))[2] > 150, "Das Symbol wurde nicht richtig gezeichnet"


def logo(name, w, h, share):
    """Symbol in der Mitte, share: Anteil an der kürzeren Seite"""
    side = max(1, round(min(w, h) * share))
    im = Image.new("RGBA", (w, h))
    # „RGBa“: Farben mit der Deckkraft verrechnet, sonst bekommen die runden Ecken einen dunklen Saum
    im.paste(big.convert("RGBa").resize((side, side), Image.LANCZOS).convert("RGBA"), ((w - side) // 2, (h - side) // 2))
    im.save(OUT / name, optimize=True)


OUT.mkdir(parents=True, exist_ok=True)
for scale in (100, 125, 150, 200, 400):
    for name, w, h, share in (("StoreLogo", 50, 50, 1), ("Square44x44Logo", 44, 44, 0.92), ("Square71x71Logo", 71, 71, 0.62),
                              ("Square150x150Logo", 150, 150, 0.5), ("Wide310x150Logo", 310, 150, 0.5), ("Square310x310Logo", 310, 310, 0.45)):
        k = scale / 100
        logo(f"{name}.scale-{scale}.png", int(w * k + 0.5), int(h * k + 0.5), share)
for size in (16, 20, 24, 30, 32, 36, 40, 48, 60, 64, 72, 80, 96, 256):
    for form in ("", "_altform-unplated", "_altform-lightunplated"):
        logo(f"Square44x44Logo.targetsize-{size}{form}.png", size, size, 1 if size <= 24 else 0.94)
sizes = [16, 20, 24, 32, 40, 48, 64, 128, 256]
icons = [big.convert("RGBa").resize((s, s), Image.LANCZOS).convert("RGBA") for s in sizes]
icons[-1].save(ROOT / "packaging/windows/motiz.ico", sizes=[(s, s) for s in sizes], append_images=icons[:-1])
print(len(list(OUT.glob("*.png"))), "Bilder und motiz.ico")
