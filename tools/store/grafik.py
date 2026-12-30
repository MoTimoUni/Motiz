"""Grafiken für den Microsoft Store: Kachel-Symbol, quadratisches Bild, Hochformat und Titelbild.
Aufruf: python grafik.py <Zielordner> [Name der App]      braucht Google Chrome oder Microsoft Edge
Das Titelbild (16:9) darf laut Microsoft keinen Text enthalten, das Wichtige gehört in die oberen zwei Drittel."""
import math
import os
import subprocess
import sys
import tempfile
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
BLUE, NAVY, RED, GREEN, VIOLET, YELLOW, INK = "#3D49C4", "#1F2A6B", "#D5383B", "#1E8E5A", "#7A4BD0", "#FFC94D", "#232A4D"


def path(points, color, width, close=False, fill="none"):
    d = "M" + " L".join(f"{x:.1f} {y:.1f}" for x, y in points) + ("Z" if close else "")
    return f'<path d="{d}" fill="{fill}" stroke="{color}" stroke-width="{width}" stroke-linecap="round" stroke-linejoin="round"/>'


def scribble(x, y, words, color, size=15, width=4.2):
    """Geschwungene Zeile, die nach Handschrift aussieht, ohne ein Wort zu sein"""
    out = ""
    for w in words:
        pts, n = [], int(w * 6)
        start = x
        for i in range(n * 14 + 1):
            t = i / 14
            chance = math.sin(int(t) * 12.9898 + start * 0.37 + y) * 43758.5453
            chance -= math.floor(chance)
            tall = 1.25 if chance > 0.72 else 0.52 + 0.14 * chance  # wenige Buchstaben mit Oberlänge
            a = t * math.tau
            pts.append((start + (t * 0.86 - math.sin(a) * 0.23) * size, y - (0.5 - 0.5 * math.cos(a)) * size * tall))
        out += path(pts, color, width)
        x = pts[-1][0] + size * 0.95
    return out


def bars(x, y, widths, gap=24, color="#CDD3EE", h=9):
    return "".join(f'<rect x="{x}" y="{y + i * gap}" width="{w}" height="{h}" rx="{h / 2}" fill="{color}"/>' for i, w in enumerate(widths))


def mark(x, y, w, h=25, color="#FFE066"):
    return f'<rect x="{x}" y="{y}" width="{w}" height="{h}" rx="4" fill="{color}"/>'


def arrow(a, b, color, width=4.2):
    t = math.atan2(b[1] - a[1], b[0] - a[0])
    head = [(b[0] - 15 * math.cos(t + s), b[1] - 15 * math.sin(t + s)) for s in (0.5, -0.5)]
    return path([a, b], color, width) + path([head[0], b, head[1]], color, width)


def paper(x, y, w, h, turn, content, kind="blank"):
    lines = ""
    if kind == "grid":
        lines = "".join(f'<path d="M{i} 0V{h}" stroke="#DCE3F3" stroke-width="1.4"/>' for i in range(25, w, 25))
        lines += "".join(f'<path d="M0 {i}H{w}" stroke="#DCE3F3" stroke-width="1.4"/>' for i in range(25, h, 25))
    elif kind == "lined":
        lines = "".join(f'<path d="M0 {i}H{w}" stroke="#D5DDF1" stroke-width="1.6"/>' for i in range(70, h, 34))
    elif kind == "dots":
        lines = "".join(f'<circle cx="{i}" cy="{j}" r="1.7" fill="#C5CDE6"/>' for i in range(25, w, 25) for j in range(25, h, 25))
    return (f'<g transform="translate({x} {y}) rotate({turn} {w / 2} {h / 2})"><rect x="0" y="0" width="{w}" height="{h}" rx="16" fill="#fff" filter="url(#shadow)"/>'
            f'{lines}{content}</g>')


def pen(x, y, scale, turn=0):
    """Der gelbe Stift aus dem Symbol; (x, y) ist die Spitze"""
    return f'''<g transform="translate({x} {y}) rotate({turn}) scale({scale}) translate(-67 -85)" filter="url(#penshadow)">
      <path d="M67 85l4.500-16.500L98 42a8.500 8.500 0 0 1 12 12L83.500 80.500z" fill="{YELLOW}" stroke="#fff" stroke-width="2.6" stroke-linejoin="round"/>
      <path d="M92.500 47.500l12 12" stroke="#fff" stroke-width="2.6"/><path d="M67 85l3-11 8 8z" fill="{INK}"/></g>'''


def page_pdf():
    """Bedruckte Seite mit Markierung, Kreis und Randnotiz"""
    c = f'<rect x="46" y="52" width="230" height="20" rx="10" fill="{NAVY}"/>' + mark(42, 134, 268) + bars(46, 118, [296, 260, 310, 180], color="#C3CAE6")
    c += mark(42, 280, 190, color="#A9EBB9") + bars(46, 240, [310, 284, 182, 300, 220], color="#C3CAE6")
    c += '<rect x="46" y="392" width="310" height="190" rx="14" fill="#EEF1FC"/>'
    for i, (h, col) in enumerate(((52, "#8EA0F0"), (84, "#6F7DF2"), (140, BLUE), (104, "#6F7DF2"), (64, "#8EA0F0"))):
        c += f'<rect x="{78 + i * 52}" y="{562 - h}" width="36" height="{h}" rx="6" fill="{YELLOW if i == 2 else col}"/>'
    c += path([(232 + 84 * math.cos(t), 268 + 24 * math.sin(t)) for t in (k * 0.12 for k in range(55))], RED, 4.2)
    c += scribble(398, 160, [0.9], RED, 24, 4.4) + scribble(398, 200, [1.0], RED, 24, 4.4) + arrow((388, 176), (330, 150), RED)
    c += scribble(398, 470, [0.8], GREEN, 24, 4.4) + arrow((390, 474), (262, 440), GREEN)
    return c


def page_math():
    """Kariertes Blatt mit Koordinatensystem"""
    c = scribble(50, 92, [1.0, 1.3], INK, 34, 5.4) + path([(48, 112), (330, 106)], "#E08A00", 5)
    c += arrow((275, 500), (275, 160), INK, 4.6) + arrow((60, 350), (505, 350), INK, 4.6)
    curve = [(275 + 75 * t, 350 - 46 * (t ** 3 - 3 * t)) for t in (k / 24 for k in range(-52, 53))]
    c += path(curve, BLUE, 7)
    for t in (-1, 0, 1):
        c += f'<circle cx="{275 + 75 * t}" cy="{350 - 46 * (t ** 3 - 3 * t)}" r="9" fill="{RED}"/>'
    c += scribble(62, 580, [0.9, 0.7, 1.0], BLUE, 26, 4.6) + scribble(62, 632, [1.1, 0.8], VIOLET, 26, 4.6)
    return c


FOLD = 540  # hier endet die bedruckte Seite, rechts davon ist sie breiter geworden


def page_wide():
    """Bis zum Rand bedruckte Seite, die nach rechts breiter wird: 1220 × 760"""
    h, w = 760, 1220
    grid = "".join(f'<path d="M{i} 0V{h}" stroke="#CBD5F2" stroke-width="1.6"/>' for i in range(FOLD + 28, w, 28))
    grid += "".join(f'<path d="M{FOLD} {i}H{w}" stroke="#CBD5F2" stroke-width="1.6"/>' for i in range(28, h, 28))
    c = f'<clipPath id="sheet"><rect width="{w}" height="{h}" rx="16"/></clipPath><g clip-path="url(#sheet)"><rect x="{FOLD}" width="{w - FOLD}" height="{h}" fill="#F3F6FF"/>{grid}</g>'
    # gedruckt, ohne freien Rand
    c += f'<rect x="26" y="40" width="270" height="24" rx="12" fill="{NAVY}"/>' + mark(22, 121, 330)
    c += bars(26, 104, [486, 470, 488, 480, 300], color="#B4BDDF", h=10) + bars(26, 248, [482, 488, 462, 180], color="#B4BDDF", h=10) + mark(22, 289, 250, color="#A9EBB9")
    c += bars(26, 248, [482, 488, 462, 180], color="#B4BDDF", h=10)
    c += '<rect x="26" y="362" width="488" height="200" rx="14" fill="#EEF1FC"/>'
    for i, (q, col) in enumerate(((58, "#8EA0F0"), (92, "#6F7DF2"), (150, YELLOW), (112, "#6F7DF2"), (72, "#8EA0F0"), (44, "#8EA0F0"))):
        c += f'<rect x="{62 + i * 72}" y="{542 - q}" width="48" height="{q}" rx="7" fill="{col}"/>'
    c += bars(26, 592, [486, 474, 488, 482, 470, 240], color="#B4BDDF", h=10)
    c += path([(330 + 92 * math.cos(t), 277 + 24 * math.sin(t)) for t in (k * 0.12 for k in range(55))], RED, 5)
    # die alte Kante
    c += f'<path d="M{FOLD} 6V{h - 6}" stroke="{BLUE}" stroke-width="5" stroke-dasharray="16 13" stroke-linecap="round"/>'
    # Notizen auf dem neuen Platz
    x = FOLD + 46
    c += scribble(x, 218, [1.0, 1.4], INK, 36, 6.4) + path([(x - 2, 240), (x + 330, 234)], "#E08A00", 6)
    ox, oy, k, v = x + 176, 440, 62, 38
    c += arrow((ox, oy + 142), (ox, oy - 156), INK, 5) + arrow((x, oy), (x + 372, oy), INK, 5)
    c += path([(ox + k * t, oy - v * (t ** 3 - 3 * t)) for t in (j / 24 for j in range(-50, 51))], BLUE, 8)
    for t in (-1, 0, 1):
        c += f'<circle cx="{ox + k * t}" cy="{oy - v * (t ** 3 - 3 * t)}" r="10" fill="{RED}"/>'
    c += scribble(x + 398, 372, [0.8], RED, 30, 5.4) + scribble(x + 398, 424, [1.0], RED, 30, 5.4)
    c += scribble(x, 654, [0.9, 0.7, 1.1], GREEN, 32, 5.6) + scribble(x, 716, [1.2, 0.8], VIOLET, 32, 5.6)
    return c


def pull(tip):
    """Dicker gelber Pfeil von der alten Kante nach außen"""
    a, b = (FOLD + 26, 92), (tip, 84)
    q = [(a[0] + (b[0] - a[0]) * t / 20, a[1] + (b[1] - a[1]) * t / 20 - 14 * math.sin(math.pi * t / 20)) for t in range(21)]
    head = [(b[0] - 46, b[1] - 40), b, (b[0] - 42, b[1] + 44)]
    return path(q, INK, 27) + path(head, INK, 27) + path(q, YELLOW, 17) + path(head, YELLOW, 17)


def page_shapes():
    """Gepunktetes Blatt mit Formen und Pfeilen"""
    box = lambda x, y, w, h, line, fill: f'<rect x="{x}" y="{y}" width="{w}" height="{h}" rx="18" fill="{fill}" stroke="{line}" stroke-width="4.4"/>'
    c = scribble(56, 84, [1.4, 0.8], INK, 30, 5)
    c += f'<ellipse cx="130" cy="188" rx="82" ry="46" fill="#FCE4A8" stroke="#C98A12" stroke-width="4.4"/>' + scribble(92, 197, [0.7], "#8A5A00", 22, 4)
    c += box(300, 142, 190, 92, "#2F6FDE", "#DCE8FD") + scribble(342, 198, [0.95], "#1C4DA8", 22, 4)
    c += box(300, 316, 190, 92, VIOLET, "#EBE0FC") + scribble(342, 372, [0.95], "#5A31A6", 22, 4)
    c += box(300, 490, 190, 92, GREEN, "#D5F3E0") + scribble(342, 546, [0.95], "#0F5C38", 22, 4)
    c += arrow((216, 188), (292, 188), INK) + arrow((395, 240), (395, 308), INK) + arrow((395, 414), (395, 482), INK) + arrow((292, 536), (206, 536), INK)
    star = [(130 + (72 if i % 2 == 0 else 32) * math.sin(i * math.pi / 5), 540 - (72 if i % 2 == 0 else 32) * math.cos(i * math.pi / 5)) for i in range(10)]
    return c + path(star, "#D9601F", 4.4, True, "#FFD5B0")


def page_list():
    """Liniertes Blatt mit Abhakliste"""
    c = scribble(50, 62, [1.3, 0.9], INK, 30, 5)
    for i, words in enumerate(([1.2], [0.8, 0.7], [1.5], [0.9, 0.5], [1.1])):
        y = 138 + i * 68
        c += path([(54, y - 24), (80, y - 24), (80, y), (54, y)], INK, 3.6, True) + scribble(104, y - 2, words, BLUE, 26, 4.4)
        if i in (0, 1, 3):
            c += path([(58, y - 14), (66, y - 4), (90, y - 34)], GREEN, 5.4)
    return c


DEFS = '''<defs>
  <linearGradient id="bg" x1="0" y1="0" x2="1" y2="1"><stop offset="0" stop-color="#7F8CF8"/><stop offset=".55" stop-color="#4C59D6"/><stop offset="1" stop-color="#2C36A0"/></linearGradient>
  <linearGradient id="deep" x1="0" y1="0" x2=".6" y2="1"><stop offset="0" stop-color="#4F5CDA"/><stop offset="1" stop-color="#2A349C"/></linearGradient>
  <radialGradient id="glow" cx=".3" cy=".2" r=".8"><stop offset="0" stop-color="#fff" stop-opacity=".28"/><stop offset="1" stop-color="#fff" stop-opacity="0"/></radialGradient>
  <filter id="shadow" x="-20%" y="-20%" width="140%" height="150%"><feDropShadow dx="0" dy="18" stdDeviation="22" flood-color="#10175A" flood-opacity=".38"/></filter>
  <filter id="penshadow" x="-40%" y="-40%" width="200%" height="200%"><feDropShadow dx="1.2" dy="2.6" stdDeviation="2.2" flood-color="#10175A" flood-opacity=".4"/></filter>
</defs>'''


def picture(w, h, body, bg="bg"):
    return (f'<svg xmlns="http://www.w3.org/2000/svg" width="{w}" height="{h}" viewBox="0 0 {w} {h}">{DEFS}'
            f'<rect width="{w}" height="{h}" fill="url(#{bg})"/>'
            + (f'<rect width="{w}" height="{h}" fill="url(#glow)"/>' if bg == "bg" else "") + f'{body}</svg>')


def title(x, y, size, name):
    return f'<text x="{x}" y="{y}" text-anchor="middle" font-family="Inter" font-weight="700" font-size="{size}" letter-spacing="{-size * 0.03:.1f}" fill="#fff">{name}</text>'


def main():
    out, name = Path(sys.argv[1]), (sys.argv[2:] or ["Motiz"])[0]
    out.mkdir(parents=True, exist_ok=True)
    symbol = (ROOT / "packaging/motiz.svg").read_text(encoding="utf8").replace('viewBox="0 0 128 128"', 'viewBox="8 8 112 112" width="300" height="300"')
    # Der Stift sitzt immer am Ende der Kurve
    tip = pen(275 + 75 * 53 / 24, 350 - 46 * ((53 / 24) ** 3 - 3 * 53 / 24), 5.4)
    wide = page_wide() + pull(1130) + pen(1146, 80, 5.2, 14)
    hero = (paper(64, 330, 520, 660, -10, page_list(), "lined") + paper(1340, 350, 520, 660, 9, page_shapes(), "dots") + paper(330, 190, 1220, 760, -2, wide))
    small = lambda x, y, s, body: f'<g transform="translate({x} {y}) scale({s})">{body}</g>'
    # Im unteren Drittel kann im Store Text darüberliegen, der Name steht deshalb oben
    box = title(540, 205, 170, name) + small(88, 330, 0.76, paper(0, 0, 1220, 760, -4, wide))
    poster = (title(360, 190, 150, name) + small(-40, 300, 0.84, paper(20, 20, 560, 660, -9, page_pdf())) + small(104, 440, 0.86, paper(20, 20, 560, 690, 5, page_math() + tip, "grid")))
    pictures = {"symbol-300": (300, 300, 1, symbol), "titelbild-3840x2160": (1920, 1080, 2, picture(1920, 1080, hero)),
                "quadrat-2160": (1080, 1080, 2, picture(1080, 1080, box, "deep")), "hochformat-1440x2160": (720, 1080, 2, picture(720, 1080, poster, "deep"))}
    browsers = [os.path.expandvars(p) for p in (r"%ProgramFiles%\Google\Chrome\Application\chrome.exe", r"%ProgramFiles(x86)%\Microsoft\Edge\Application\msedge.exe")]
    chrome = next(p for p in browsers if os.path.exists(p))
    font = (ROOT / "packaging/windows/fonts/Inter-Bold.otf").as_uri()
    with tempfile.TemporaryDirectory(ignore_cleanup_errors=True) as tmp:
        for key, (w, h, scale, svg) in pictures.items():
            page = Path(tmp) / f"{key}.html"
            page.write_text(f'<!doctype html><meta charset="utf-8"><style>@font-face{{font-family:Inter;font-weight:700;src:url("{font}")}}'
                            f'html,body{{margin:0;background:transparent;overflow:hidden}}svg{{display:block}}</style>{svg}', encoding="utf8")
            subprocess.run([chrome, "--headless=new", "--disable-gpu", f"--user-data-dir={tmp}/profil", "--allow-file-access-from-files", "--hide-scrollbars",
                            "--default-background-color=00000000", f"--force-device-scale-factor={scale}", f"--window-size={w},{h}",
                            f"--screenshot={(out / (key + '.png')).resolve()}", page.as_uri()], check=True, capture_output=True, timeout=90)
            print(key)


main()
