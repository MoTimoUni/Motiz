"""Fertige Bilder für den Microsoft Store: echte Aufnahmen der App in einem Tablet-Rahmen, darüber in einem Satz, was man sieht.

Aufruf: python plakate.py <Ordner mit den Aufnahmen> <Zielordner> <de|en> [Bilder …]      braucht Google Chrome oder Microsoft Edge
Die Aufnahmen macht store_bilder … plakat (siehe bilder.sh). Größe 3840 × 2160.
Microsoft legt manchmal Text über das untere Drittel, deshalb steht alles Wichtige in den oberen zwei Dritteln.
Die Sätze beschreiben Funktionen, Werbesprüche und Logos sieht Microsoft in Bildern nicht gern.
"""
import json
import math
import os
import subprocess
import sys
import tempfile
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
RAW, OUT, EN, ONLY = Path(sys.argv[1]), Path(sys.argv[2]), sys.argv[3] == "en", sys.argv[4:]
INK, YELLOW = "#232A4D", "#FFC94D"
W, X, Y, RIM = 1640, 140, 258, 15  # Tablet: Breite, Lage, Rand
SIZE = (1180, 760)                 # Fenstergröße der Aufnahmen


def L(german, english):
    return english if EN else german


# Name, Farbe (die Farben der Stifte in der App), Überschrift mit [markierter Stelle], Zeile darunter
POSTERS = (
    ("breiter", "#3D49C4", L("Rand voll? Zieh die Seite [breiter].", "Margins full? Pull the page [wider]."),
     L("Dein Skript bleibt, wie es ist. Daneben ist Platz für deine Notizen.", "Your PDF stays as it is, with room for your notes right beside it.")),
    ("schreiben", "#C03A2F", L("Schreib [direkt in die PDF].", "Write [right on the PDF]."),
     L("Markieren, einkreisen, notieren. Gespeichert wird von selbst, sichtbar in jedem PDF-Programm.", "Highlight, circle, take notes. It saves by itself and shows up in every PDF app.")),
    ("folien", "#1B7A4B", L("Links die Folien, rechts die [Mitschrift].", "Slides on the left, [notes] on the right."),
     L("Motiz legt zwei, drei oder vier Folien auf ein Blatt.", "Motiz puts two, three or four slides on one sheet.")),
    ("stifte", "#6A3BB0", L("Alle Stifte [neben der Hand].", "Every pen [next to your hand]."),
     L("Der Schnellkreis liegt da, wo du ihn brauchst.", "Put the quick wheel wherever you need it.")),
    ("formen", "#0B7285", L("Schnell skizziert, [sauber] gezeichnet.", "Rough sketch in, [clean shape] out."),
     L("Am Ende kurz stillhalten, dann lostippen: Der Text steht in der Form.", "Hold still at the end, then type: the text goes right inside.")),
    ("infinity", "#2B3288", L("Infinity: ein Blatt [ohne Rand].", "Infinity: a sheet [without edges]."),
     L("Zoome so weit hinein und hinaus, wie du willst.", "Zoom in and out as far as you like.")),
    ("startseite", "#B4520E", L("Papier antippen und [losschreiben].", "Tap a paper and [start writing]."),
     L("Kariert, liniert, gepunktet, Cornell oder Noten. Ohne Konto, ohne Werbung.", "Grid, lines, dots, Cornell or music staves. No account, no ads.")),
    ("suche", "#3D49C4", L("[Ein Wort] suchen, in allen PDFs.", "Search [one word] in all your PDFs."),
     L("Dazu Lesezeichen und ein Inhaltsverzeichnis.", "Plus bookmarks and a table of contents.")),
)


def pen(x, y, scale, turn=0):
    """Der gelbe Stift aus dem Symbol; (x, y) ist die Spitze"""
    return f'''<g transform="translate({x:.1f} {y:.1f}) rotate({turn}) scale({scale}) translate(-67 -85)" filter="url(#pen)">
      <path d="M67 85l4.500-16.500L98 42a8.500 8.500 0 0 1 12 12L83.500 80.500z" fill="{YELLOW}" stroke="#fff" stroke-width="2.2" stroke-linejoin="round"/>
      <path d="M92.500 47.500l12 12" stroke="#fff" stroke-width="2.200"/><path d="M67 85l3-11 8 8z" fill="{INK}"/></g>'''


def page(name, color, head, sub):
    spots = json.loads((RAW / f"{name}.json").read_text()) if (RAW / f"{name}.json").exists() else {}
    at = lambda s: (X + spots[s][0] * W, Y + spots[s][1] * W * SIZE[1] / SIZE[0])
    url = lambda n: (RAW / f"{n}.png").resolve().as_uri()
    font = lambda n: (ROOT / f"packaging/windows/fonts/Inter-{n}.otf").as_uri()
    over, under = "", ""
    if name == "breiter":
        x, y = at("griff")
        over = pen(x + 24, y + 38, 5.2, 74)  # von unten rechts, damit Griff und Maß zu sehen bleiben
    elif name in ("schreiben", "folien", "formen", "startseite"):
        over = pen(*at("stift"), 4.6)
    elif name == "infinity":
        # Lupe: dieselbe Fläche, in die Erde hineingezoomt. Zwei Linien zeigen, woher der Ausschnitt kommt
        (ex, ey), (rx, _) = at("erde"), at("rand")
        r, cx, cy, small = 264, 1572, 716, rx - ex + 7
        d = math.hypot(cx - ex, cy - ey)
        a, b = math.atan2(cy - ey, cx - ex), math.acos((small - r) / d)
        lines = "".join(f'<path d="M{ex + small * math.cos(a + s * b):.1f} {ey + small * math.sin(a + s * b):.1f}L{cx + r * math.cos(a + s * b):.1f} {cy + r * math.sin(a + s * b):.1f}" '
                        f'stroke="{YELLOW}" stroke-width="3.5"/>' for s in (1, -1))
        under = f'{lines}<circle cx="{ex}" cy="{ey}" r="{small}" fill="none" stroke="{YELLOW}" stroke-width="4"/>'
        # In der Nahaufnahme ist die Erde 660 Punkte hoch in die Zeichenfläche eingepasst; hier füllt sie die Lupe
        zoom = 2.02
        iw, ih = SIZE[0] * zoom * 0.62, SIZE[1] * zoom * 0.62
        over = (f'<defs><clipPath id="lens"><circle cx="{cx}" cy="{cy}" r="{r}"/></clipPath></defs><circle cx="{cx}" cy="{cy}" r="{r}" fill="#12183C" filter="url(#lift)"/>'
                f'<g clip-path="url(#lens)"><image href="{url("infinity-nah")}" x="{cx - iw / 2:.1f}" y="{cy - ih * NEAR:.1f}" width="{iw:.1f}" height="{ih:.1f}"/></g>'
                f'<circle cx="{cx}" cy="{cy}" r="{r}" fill="none" stroke="{YELLOW}" stroke-width="9"/>')
    wheel = f'<img class="wheel" src="{url("kreis")}">' if name == "stifte" else ""
    title = head.replace("[", '<span class="mark">').replace("]", "</span>")
    return f'''<!doctype html><meta charset="utf-8"><style>
@font-face{{font-family:Inter;font-weight:700;src:url("{font("Bold")}")}} @font-face{{font-family:Inter;font-weight:500;src:url("{font("Medium")}")}}
*{{margin:0;box-sizing:border-box}} body{{width:1920px;height:1080px;overflow:hidden;position:relative;font-family:Inter;color:#fff;background-color:{color};
background-image:linear-gradient(#ffffff12 2px,transparent 2px),linear-gradient(90deg,#ffffff12 2px,transparent 2px);background-size:48px 48px;background-position:-2px 20px}}
h1{{position:absolute;left:{X}px;top:46px;font-size:96px;line-height:1.16;font-weight:700;letter-spacing:-.032em;white-space:nowrap}}
.mark{{position:relative;color:{INK};padding:0 .13em;margin:0 .02em;z-index:0;display:inline-block}}
.mark:before{{content:"";position:absolute;inset:.05em -.02em .02em -.03em;background:{YELLOW};border-radius:.14em .3em .12em .26em/.3em .12em .26em .16em;transform:rotate(-1.1deg);z-index:-1}}
p{{position:absolute;left:{X + 3}px;top:170px;font-size:37px;line-height:1.3;font-weight:500;letter-spacing:-.012em;white-space:nowrap;color:#ffffffeb}}
.tablet{{position:absolute;left:{X - RIM}px;top:{Y - RIM}px;width:{W + 2 * RIM}px;height:1200px;background:#12162B;border-radius:38px;box-shadow:0 0 0 2px #ffffff2e,0 34px 80px -10px #0a0f3a99}}
.shot{{position:absolute;left:{X}px;top:{Y}px;width:{W}px;border-radius:22px 22px 0 0;display:block}}
.wheel{{position:absolute;right:4px;top:476px;width:566px;filter:drop-shadow(0 26px 40px #10175a66)}}
svg{{position:absolute;left:0;top:0;width:1920px;height:1080px}}</style>
<h1>{title}</h1><p>{sub}</p><div class="tablet"></div><img class="shot" src="{url(name)}">
<svg viewBox="0 0 1920 1080"><defs><filter id="pen" x="-40%" y="-40%" width="200%" height="200%"><feDropShadow dx="1.6" dy="3" stdDeviation="2.200" flood-color="#10175A" flood-opacity=".45"/></filter>
<filter id="lift" x="-30%" y="-30%" width="160%" height="170%"><feDropShadow dx="0" dy="22" stdDeviation="26" flood-color="#050822" flood-opacity=".7"/></filter></defs>{under}{over}</svg>{wheel}
<script>document.fonts.ready.then(()=>{{for(const [s,m] of [["h1",{W}],["p",{W}]]){{const e=document.querySelector(s);let f=parseFloat(getComputedStyle(e).fontSize);while(e.scrollWidth>m&&f>20)e.style.fontSize=--f+"px"}}}})</script>'''


NEAR = 0.545  # so weit unten liegt die Mitte der Zeichenfläche in der Aufnahme (oben sitzen die Leisten)


def main():
    OUT.mkdir(parents=True, exist_ok=True)
    browsers = [os.path.expandvars(p) for p in (r"%ProgramFiles%\Google\Chrome\Application\chrome.exe", r"%ProgramFiles(x86)%\Microsoft\Edge\Application\msedge.exe")]
    chrome = next(p for p in browsers if os.path.exists(p))
    with tempfile.TemporaryDirectory(ignore_cleanup_errors=True) as tmp:
        def make(job):
            n, (name, *rest) = job
            html = Path(tmp) / f"{name}.html"
            html.write_text(page(name, *rest), encoding="utf8")
            target = (OUT / f"{n}-{name}.png").resolve()
            subprocess.run([chrome, "--headless=new", "--disable-gpu", f"--user-data-dir={tmp}/{name}", "--allow-file-access-from-files", "--hide-scrollbars",
                            "--force-device-scale-factor=2", "--window-size=1920,1080", "--virtual-time-budget=3000", f"--screenshot={target}", html.as_uri()],
                           check=True, capture_output=True, timeout=90)
            return target.name

        jobs = [(n, p) for n, p in enumerate(POSTERS, 1) if not ONLY or p[0] in ONLY]
        with ThreadPoolExecutor(3) as pool:
            print(*pool.map(make, jobs))


main()
