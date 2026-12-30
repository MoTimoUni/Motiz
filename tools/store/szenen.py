"""Beispielinhalte für die Store-Bilder: zwei PDFs und alles, was in der App darauf gezeichnet ist.

Aufruf: python szenen.py <Zielordner> [de|en]     (braucht pymupdf, numpy, Pillow, scikit-image)
Alle Texte sind selbst geschrieben. Koordinaten sind Seitenpunkte.
"""
import json
import math
import random
import sys
from pathlib import Path

import pymupdf

from handschrift import width, write

OUT = Path(sys.argv[1])
EN = sys.argv[2:] == ["en"]
FONTS = Path(__file__).resolve().parents[2] / "packaging/windows/fonts"
BLUE, RED, GREEN, VIOLET, INK = "#1B3FA0", "#C62F2F", "#1E7D4F", "#6A35A8", "#222A3A"


def L(german, english):
    return english if EN else german


# ---------------------------------------------------------------- Objekte der App


def hand(text, x, y, size=19, color=BLUE, pen="Fountain", w=None, seed=0, slope=0.0):
    return [{"t": "stroke", "pen": pen, "color": color, "w": w or size * 0.075, "pts": s} for s in write(text, x, y, size, seed, slope)]


def line(points, color=BLUE, w=1.5, pen="Fountain", press=0.5, op=1.0, taper=True):
    """Zug durch die Punkte, mit leichtem Zittern wie von Hand"""
    r = random.Random(str(points))
    out = []
    n = len(points)
    for i, (x, y) in enumerate(points):
        t = i / max(1, n - 1)
        p = press * ((0.6 + 0.4 * min(1, 8 * t)) * (0.55 + 0.45 * min(1, 6 * (1 - t))) if taper else 1)
        out.append([round(x + r.uniform(-1, 1) * 0.12, 3), round(y + r.uniform(-1, 1) * 0.12, 3), round(p, 3)])
    return [{"t": "stroke", "pen": pen, "color": color, "w": w, "op": op, "pts": out}]


def bow(a, b, bend=0.0, n=26):
    mx, my = (a[0] + b[0]) / 2 - (b[1] - a[1]) * bend, (a[1] + b[1]) / 2 + (b[0] - a[0]) * bend
    return [((1 - t) ** 2 * a[0] + 2 * t * (1 - t) * mx + t * t * b[0], (1 - t) ** 2 * a[1] + 2 * t * (1 - t) * my + t * t * b[1])
            for t in (i / (n - 1) for i in range(n))]


def arrow(a, b, bend=0.0, color=BLUE, w=1.5, head=8):
    p = bow(a, b, bend)
    d = math.atan2(p[-1][1] - p[-4][1], p[-1][0] - p[-4][0])
    tip = [(b[0] + head * math.cos(d + s * 2.6), b[1] + head * math.sin(d + s * 2.6)) for s in (1, -1)]
    return line(p, color, w) + line(bow(tip[0], b, 0.05, 8) + bow(b, tip[1], 0.05, 8)[1:], color, w)


def ring(cx, cy, rx, ry, color=RED, w=1.8):
    """Von Hand eingekringelt: die Enden laufen übereinander"""
    p = [(cx + rx * (1 + 0.03 * math.sin(2 * t) + 0.012 * t) * math.cos(t - 2.2), cy + ry * (1 + 0.012 * t) * math.sin(t - 2.2))
         for t in (i * 0.13 for i in range(53))]
    return line(p, color, w)


def under(x0, x1, y, color=BLUE, w=1.8):
    return line(bow((x0, y + 0.6), (x1, y - 0.6), 0.008), color, w)


def shape(kind, x, y, w, h, color=INK, fill=None, lw=1.6, text=None, size=14, bold=False, tcolor=None, dash=None):
    return [{"t": "shape", "kind": kind, "r": [x, y, w, h], "color": color, "fill": fill, "w": lw, "text": text, "size": size,
             "bold": bold, "tcolor": tcolor, "dash": dash}]


def mark(quads, color="#FFE03B", kind="Highlight"):
    return [{"t": "mark", "kind": kind, "color": color, "quads": [[q.x0, q.y0, q.width, q.height] for q in quads]}]


# ---------------------------------------------------------------- Skript als PDF
DARK, MID, TEXT = (0.10, 0.20, 0.42), (0.42, 0.47, 0.56), (0.13, 0.15, 0.2)


def fonts(page):
    for n, f in (("R", "Inter-Regular.otf"), ("B", "Inter-Bold.otf"), ("S", "Inter-SemiBold.otf"), ("T", "NotoSerif-Regular.ttf"), ("I", "NotoSerif-Italic.ttf")):
        page.insert_font(fontname=n, fontfile=str(FONTS / f))


_metrics = {n: pymupdf.Font(fontfile=str(FONTS / f)) for n, f in (("R", "Inter-Regular.otf"), ("B", "Inter-Bold.otf"), ("S", "Inter-SemiBold.otf"),
                                                                  ("T", "NotoSerif-Regular.ttf"), ("I", "NotoSerif-Italic.ttf"))}


def para(page, x, y, w, text, font="T", size=11, lead=1.55, color=TEXT):
    """Absatz mit Zeilenumbruch, liefert die y-Lage darunter"""
    row = ""
    for word in text.split() + [None]:
        new = f"{row} {word}".strip() if word else None
        if word is None or _metrics[font].text_length(new, size) > w:
            page.insert_text((x, y), row, fontname=font, fontsize=size, color=color)
            y += size * lead
            row = word
        else:
            row = new
    return y


def head(page, n):
    fonts(page)
    page.insert_text((56, 44), L("Biologie  ·  Stoffwechsel", "Biology  ·  Metabolism"), fontname="R", fontsize=8.5, color=MID)
    page.insert_text((506, 44), L("Seite", "Page") + f" {n}", fontname="R", fontsize=8.5, color=MID)
    page.draw_line((56, 52), (539, 52), color=(0.8, 0.83, 0.88), width=0.7)


def mitochondrion(page, x, y, w, h):
    s = page.new_shape()

    def blob(rx, ry, cx, cy):
        return [(cx + rx * math.copysign(abs(math.cos(t)) ** 0.8, math.cos(t)), cy + ry * math.copysign(abs(math.sin(t)) ** 0.8, math.sin(t)))
                for t in (i * math.tau / 120 for i in range(121))]

    cx, cy, rx, ry = x + w / 2, y + h / 2, w / 2, h / 2
    s.draw_polyline(blob(rx, ry, cx, cy))
    s.finish(color=(0.72, 0.36, 0.2), fill=(0.98, 0.86, 0.76), width=1.6, closePath=True)
    # innere Membran mit Falten, abwechselnd von oben und unten
    ix, iy = rx - 8, ry - 8
    edge = lambda u: iy * max(0.0, 1 - abs((u - cx) / ix) ** 2.5) ** 0.4
    n, pts, low = 7, [], []
    for i in range(n):
        u = cx - ix * 0.80 + i * ix * 1.6 / (n - 1)
        top = i % 2 == 0
        a = 5.2
        e = edge(u)
        deep = e * 0.42
        side = -1 if top else 1
        fold = [(u - a - 3, cy + side * edge(u - a - 3)), (u - a, cy + side * (e - 5)), (u - a, cy - side * (deep - a))]
        fold += [(u - a * math.cos(t), cy - side * (deep - a + a * math.sin(t))) for t in (k * math.pi / 8 for k in range(9))]
        fold += [(u + a, cy + side * (e - 5)), (u + a + 3, cy + side * edge(u + a + 3))]
        (pts if top else low).append((u, fold))
    path = [(cx - ix, cy)]
    k = 0
    for u, f in pts:
        path += [(v, cy - edge(v)) for v in [path[-1][0] + (f[0][0] - path[-1][0]) * j / 6 for j in range(1, 6)]] + f
    path += [(v, cy - edge(v)) for v in [path[-1][0] + (cx + ix - path[-1][0]) * j / 8 for j in range(1, 8)]] + [(cx + ix, cy)]
    for u, f in reversed(low):
        f = f[::-1]
        path += [(v, cy + edge(v)) for v in [path[-1][0] + (f[0][0] - path[-1][0]) * j / 6 for j in range(1, 6)]] + f
    path += [(v, cy + edge(v)) for v in [path[-1][0] + (cx - ix - path[-1][0]) * j / 8 for j in range(1, 8)]]
    s.draw_polyline(path)
    s.finish(color=(0.8, 0.42, 0.2), fill=(1.0, 0.95, 0.86), width=1.4, closePath=True)
    r = random.Random(4)
    for _ in range(26):
        a, q = r.uniform(0, math.tau), r.uniform(0.1, 0.9)
        px, py = cx + ix * 0.8 * q * math.cos(a), cy + 7 * math.sin(a)
        s.draw_circle((px, py), 1.2)
    s.finish(color=None, fill=(0.35, 0.55, 0.75))
    s.commit()


TASK_LINES = []  # erste Schreiblinie jeder Aufgabe


def script():
    d = pymupdf.open()
    p = d.new_page(width=595, height=842)
    head(p, 31)
    p.insert_text((56, 92), L("3  Zellatmung", "3  Cell Respiration"), fontname="B", fontsize=25, color=DARK)
    y = para(p, 56, 120, 340, L("Zellen brauchen ständig Energie: zum Wachsen, zum Bewegen und um Stoffe zu transportieren. Diese Energie gewinnen sie, "
                                "indem sie Glucose schrittweise mit Sauerstoff abbauen. Dabei entstehen Kohlenstoffdioxid und Wasser.",
                                "Cells need energy all the time: to grow, to move and to transport substances. They gain this energy by breaking down "
                                "glucose step by step with the help of oxygen. Carbon dioxide and water are left over."))
    p.insert_text((56, y + 16), L("3.1  Das Mitochondrium", "3.1  The Mitochondrion"), fontname="S", fontsize=15, color=DARK)
    y = para(p, 56, y + 38, 340, L("Der größte Teil der Zellatmung läuft in den Mitochondrien ab. Sie sind von zwei Membranen umgeben. Die innere Membran ist "
                                   "stark gefaltet. Diese Falten heißen Cristae. Sie vergrößern die Oberfläche, an der ATP gebildet wird.",
                                   "Most of cell respiration takes place in the mitochondria. Two membranes surround them. The inner membrane is heavily "
                                   "folded. These folds are called cristae. They enlarge the surface where ATP is made."))
    fy = y + 8
    mitochondrion(p, 146, fy, 216, 100)
    for t, a, b, right in ((L("äußere Membran", "outer membrane"), (136, fy + 18), (170, fy + 16), True), (L("Matrix", "matrix"), (136, fy + 52), (186, fy + 50), True),
                           (L("innere Membran", "inner membrane"), (136, fy + 86), (175, fy + 86), True)):
        n = _metrics["R"].text_length(t, 8)
        p.insert_text((a[0] - n, a[1] + 3), t, fontname="R", fontsize=8, color=TEXT)
        p.draw_line((a[0] + 3, a[1]), b, color=MID, width=0.6)
    p.insert_text((56, fy + 122), L("Abb. 3.1  Aufbau eines Mitochondriums", "Fig. 3.1  Structure of a mitochondrion"), fontname="I", fontsize=9, color=MID)
    y = fy + 152
    p.insert_text((56, y), L("3.2  Die vier Schritte", "3.2  The Four Steps"), fontname="S", fontsize=15, color=DARK)
    y += 14
    rows = L([("Schritt", "Ort"), ("1  Glykolyse", "Zellplasma"), ("2  Oxidative Decarboxylierung", "Matrix"), ("3  Citratzyklus", "Matrix"),
              ("4  Atmungskette", "innere Membran")],
             [("Step", "Place"), ("1  Glycolysis", "cytoplasm"), ("2  Pyruvate oxidation", "matrix"), ("3  Citric acid cycle", "matrix"),
              ("4  Electron transport chain", "inner membrane")])
    for i, (a, b) in enumerate(rows):
        r = pymupdf.Rect(56, y + 22 * i, 396, y + 22 * i + 22)
        p.draw_rect(r, color=(0.8, 0.83, 0.88), fill=(0.91, 0.94, 0.99) if i == 0 else None, width=0.6)
        for x, t in ((66, a), (266, b)):
            p.insert_text((x, r.y0 + 14.6), t, fontname="S" if i == 0 else "R", fontsize=9.5, color=DARK if i == 0 else TEXT)
    y += 22 * 5 + 28
    p.insert_text((56, y), L("Gesamtgleichung", "Overall equation"), fontname="S", fontsize=11, color=DARK)
    x = 56
    for part, sub in (("C", ""), ("", "6"), ("H", ""), ("", "12"), ("O", ""), ("", "6"), ("  +  6 O", ""), ("", "2"), ("   →   6 CO", ""), ("", "2"),
                      ("  +  6 H", ""), ("", "2"), (L("O  +  Energie (ATP)", "O  +  energy (ATP)"), "")):
        t, size, dy = (sub, 7.5, 3) if sub else (part, 12, 0)
        p.insert_text((x, y + 24 + dy), t, fontname="R", fontsize=size, color=TEXT)
        x += _metrics["R"].text_length(t, size)

    p = d.new_page(width=595, height=842)
    head(p, 32)
    p.insert_text((56, 92), L("3.3  Die Atmungskette", "3.3  The Electron Transport Chain"), fontname="S", fontsize=17, color=DARK)
    y = para(p, 56, 118, 483, L("In der inneren Membran sitzen mehrere Proteinkomplexe hintereinander. Sie reichen Elektronen weiter und pumpen dabei Protonen "
                                "in den Raum zwischen den Membranen. So entsteht ein Gefälle, ähnlich wie bei einem Stausee.",
                                "Several protein complexes sit side by side in the inner membrane. They pass on electrons and pump protons into the space "
                                "between the membranes. This builds up a gradient, much like water behind a dam."))
    y = para(p, 56, y + 8, 483, L("Die Protonen strömen durch die ATP-Synthase zurück in die Matrix. Das Enzym dreht sich dabei wie eine Turbine und bildet "
                                  "aus ADP und Phosphat neues ATP. Am Ende nimmt Sauerstoff die Elektronen auf und es entsteht Wasser.",
                                  "The protons flow back into the matrix through ATP synthase. The enzyme spins like a turbine and makes new ATP from ADP "
                                  "and phosphate. In the end, oxygen takes up the electrons and water is formed."))
    base = y + 170
    p.insert_text((56, y + 18), L("ATP je Molekül Glucose (gerundet)", "ATP per glucose molecule (rounded)"), fontname="S", fontsize=11, color=DARK)
    for i, (n, v) in enumerate(((L("Glykolyse", "Glycolysis"), 2), (L("Citratzyklus", "Citric acid cycle"), 2), (L("Atmungskette", "Transport chain"), 26))):
        x = 110 + i * 130
        p.draw_rect(pymupdf.Rect(x, base - v * 4.4, x + 70, base), color=None, fill=(0.35, 0.52, 0.86) if i < 2 else (0.95, 0.62, 0.25))
        p.insert_text((x + 35 - _metrics["S"].text_length(str(v), 11) / 2, base - v * 4.4 - 5), str(v), fontname="S", fontsize=11, color=TEXT)
        p.insert_text((x + 35 - _metrics["R"].text_length(n, 9) / 2, base + 14), n, fontname="R", fontsize=9, color=TEXT)
    p.draw_line((80, base), (470, base), color=MID, width=0.8)

    p = d.new_page(width=595, height=842)
    head(p, 33)
    p.insert_text((56, 92), L("Aufgaben", "Exercises"), fontname="S", fontsize=17, color=DARK)
    y = 122
    for i, t in enumerate(L(("Beschreibe den Aufbau eines Mitochondriums. Verwende die Fachbegriffe aus Abbildung 3.1.",
                             "Erkläre, warum Muskelzellen besonders viele Mitochondrien enthalten.",
                             "Bei starker Anstrengung fehlt den Muskeln Sauerstoff. Welche Schritte der Zellatmung sind betroffen?"),
                            ("Describe the structure of a mitochondrion. Use the terms from figure 3.1.", "Explain why muscle cells contain so many mitochondria.",
                             "During hard exercise, muscles run short of oxygen. Which steps of cell respiration are affected?"))):
        p.insert_text((56, y), f"{i + 1}", fontname="B", fontsize=12, color=DARK)
        y = para(p, 78, y, 460, t) + 6
        TASK_LINES.append(y + 22)
        for _ in range(5):
            y += 22
            p.draw_line((78, y), (539, y), color=(0.8, 0.83, 0.88), width=0.6)
        y += 34
    d.set_toc([[1, L("3  Zellatmung", "3  Cell Respiration"), 1], [2, L("3.1  Das Mitochondrium", "3.1  The Mitochondrion"), 1], [2, L("3.2  Die vier Schritte", "3.2  The Four Steps"), 1],
               [2, L("3.3  Die Atmungskette", "3.3  The Electron Transport Chain"), 2], [1, L("Aufgaben", "Exercises"), 3]])
    d.save(OUT / "skript.pdf")
    return d


# ---------------------------------------------------------------- Folien als PDF
def slides():
    d = pymupdf.open()
    navy, teal, sand = (0.09, 0.16, 0.32), (0.05, 0.55, 0.55), (0.96, 0.62, 0.2)

    def slide(title, n):
        p = d.new_page(width=960, height=540)
        fonts(p)
        p.draw_rect(pymupdf.Rect(0, 0, 14, 540), color=None, fill=teal)
        p.insert_text((60, 88), title, fontname="B", fontsize=40, color=navy)
        p.insert_text((900, 512), str(n), fontname="R", fontsize=16, color=MID)
        return p

    p = d.new_page(width=960, height=540)
    fonts(p)
    p.draw_rect(p.rect, color=None, fill=navy)
    p.insert_text((80, 250), L("Beschreibende Statistik", "Descriptive Statistics"), fontname="B", fontsize=60, color=(1, 1, 1))
    p.insert_text((82, 310), L("Daten ordnen, zusammenfassen und zeigen", "Sorting, summarizing and showing data"), fontname="R", fontsize=26, color=(0.7, 0.82, 0.95))
    for i, h in enumerate((40, 75, 120, 90, 55, 28)):
        p.draw_rect(pymupdf.Rect(640 + i * 40, 500 - h, 672 + i * 40, 500), color=None, fill=teal if i != 2 else sand)

    p = slide(L("Lagemaße", "Measures of Center"), 2)
    for i, (a, b) in enumerate(L((("Mittelwert", "Summe aller Werte geteilt durch ihre Anzahl"), ("Median", "Wert in der Mitte der geordneten Liste"),
                                  ("Modus", "Wert, der am häufigsten vorkommt")),
                                 (("Mean", "Sum of all values divided by how many there are"), ("Median", "Value in the middle of the sorted list"),
                                  ("Mode", "Value that appears most often")))):
        y = 150 + i * 118
        p.draw_rect(pymupdf.Rect(60, y, 900, y + 96), color=None, fill=(0.93, 0.96, 0.98))
        p.draw_rect(pymupdf.Rect(60, y, 68, y + 96), color=None, fill=sand)
        p.insert_text((92, y + 42), a, fontname="S", fontsize=28, color=navy)
        p.insert_text((92, y + 76), b, fontname="R", fontsize=22, color=TEXT)

    p = slide(L("Streuung", "Spread"), 3)
    p.insert_text((60, 136), L("Wie weit liegen die Werte vom Mittelwert entfernt?", "How far are the values from the mean?"), fontname="R", fontsize=24, color=TEXT)
    for s0, col, name in ((0.6, sand, L("kleine Streuung", "small spread")), (1.25, teal, L("große Streuung", "large spread"))):
        s = p.new_shape()
        s.draw_polyline([(480 + u * 100, 460 - 170 * (0.6 / s0) * math.exp(-u * u / (2 * s0 * s0))) for u in (i / 25 - 4 for i in range(201))])
        s.finish(color=col, width=5, closePath=False)
        s.commit()
        p.insert_text((640 if s0 > 1 else 565, 385 if s0 > 1 else 250), name, fontname="S", fontsize=22, color=col)
    p.draw_line((80, 460), (880, 460), color=navy, width=2)
    p.draw_line((480, 270), (480, 470), color=MID, width=1.5, dashes="[6 5]")

    p = slide(L("Boxplot", "Box Plot"), 4)
    q = [130, 300, 420, 600, 830]
    p.draw_line((q[0], 280), (q[4], 280), color=navy, width=3)
    for x in (q[0], q[4]):
        p.draw_line((x, 250), (x, 310), color=navy, width=3)
    p.draw_rect(pymupdf.Rect(q[1], 215, q[3], 345), color=navy, fill=(0.8, 0.92, 0.92), width=3)
    p.draw_line((q[2], 215), (q[2], 345), color=sand, width=6)
    for x, t in zip(q, ("Minimum", L("unteres Quartil", "lower quartile"), "Median", L("oberes Quartil", "upper quartile"), "Maximum")):
        p.insert_text((x - _metrics["R"].text_length(t, 20) / 2, 395 if t != "Median" else 190), t, fontname="R", fontsize=20, color=TEXT)

    p = slide(L("Histogramm", "Histogram"), 5)
    for i, h in enumerate((38, 82, 150, 238, 190, 120, 60, 24)):
        p.draw_rect(pymupdf.Rect(150 + i * 84, 440 - h, 230 + i * 84, 440), color=None, fill=teal if i != 3 else sand)
        p.insert_text((178 + i * 84, 470), f"{150 + 5 * i}", fontname="R", fontsize=16, color=TEXT)
    p.draw_line((130, 440), (840, 440), color=navy, width=2)
    p.insert_text((370, 506), L("Körpergröße in cm", "Height in cm"), fontname="R", fontsize=20, color=TEXT)

    p = slide(L("Zusammenhang", "Correlation"), 6)
    r = random.Random(11)
    for _ in range(46):
        u = r.uniform(0, 1)
        p.draw_circle((140 + 660 * u, 430 - 260 * u + r.gauss(0, 26)), 7, color=None, fill=teal)
    p.draw_line((130, 440), (820, 165), color=sand, width=4)
    p.draw_line((110, 470), (860, 470), color=navy, width=2)
    p.draw_line((110, 470), (110, 130), color=navy, width=2)
    d.save(OUT / "folien.pdf")


# ---------------------------------------------------------------- Seiten mit Notizen
def notes_script(d):
    p = d[0]
    find = lambda t: p.search_for(t)
    items = mark(find(L("Glucose schrittweise mit Sauerstoff abbauen", "glucose step by step with the help of oxygen")))
    items += mark(find(L("vergrößern die Oberfläche", "enlarge the surface")), "#8BE28B")
    c = find(L("Cristae", "cristae"))[0]
    items += ring((c.x0 + c.x1) / 2, (c.y0 + c.y1) / 2, c.width / 2 + 7, 10.5)
    g = find(L("Glucose schrittweise", "glucose step"))[0]
    x = 418
    items += hand(L("Traubenzucker!", "grape sugar!"), x, 124, 20, BLUE) + arrow((x - 4, 121), (402, g.y0 + 1), -0.16, BLUE, 1.4, 7)
    items += hand(L("Falten = mehr", "folds = more"), x, 208, 20, RED) + hand(L("Platz → mehr ATP", "room → more ATP"), x, 232, 20, RED, seed=2)
    m = find("Matrix")[0]
    items += hand(L("Kraftwerk", "power plant"), x, 300, 22, GREEN) + hand(L("der Zelle", "of the cell"), x + 8, 325, 22, GREEN) + under(x, x + 88, 333, GREEN) + arrow((x - 5, 304), (368, 316), 0.1, GREEN, 1.5)
    r = find(L("Atmungskette", "Electron transport"))
    y = r[0].y0
    items += hand(L("hier am meisten", "most of the"), x, y - 10, 19, BLUE) + hand(L("ATP!", "ATP is made here!"), x, y + 12, 19, BLUE) + arrow((x - 4, y - 2), (401, y + 6), 0.1, BLUE, 1.4, 7)
    e = find(L("Energie (ATP)", "energy (ATP)"))[0]
    items += under(e.x0 - 2, e.x1 + 2, e.y1 + 1, RED) + under(e.x0 + 1, e.x1, e.y1 + 4, RED)
    items += hand(L("auswendig lernen", "learn by heart"), x, e.y1, 19, RED)
    return items


def notes_script2(d):
    p = d[1]
    items = mark(p.search_for(L("Gefälle, ähnlich wie bei einem Stausee", "gradient, much like water behind a dam"))) + mark(p.search_for(L("wie eine Turbine", "like a turbine")), "#8BE28B")
    items += hand(L("Gefälle = gespeicherte Energie", "gradient = stored energy"), 70, 452, 21) + hand(L("je mehr Protonen, desto mehr ATP", "more protons, more ATP"), 70, 484, 21, GREEN)
    items += shape("RoundRect", 60, 520, 470, 90, "#6A35A8", "#6A35A81E", 1.6, L("Merke: Ohne Sauerstoff steht die Atmungskette still.", "Remember: no oxygen, no transport chain."), 17, True, "#4B2380")
    return items


def notes_task():
    a, b, _ = TASK_LINES
    return (hand(L("Zwei Membranen, die innere ist gefaltet (Cristae),", "Two membranes, the inner one is folded (cristae),"), 82, a - 3, 18.5) +
            hand(L("innen liegt die Matrix.", "the matrix is inside."), 82, a + 19, 18.5) +
            hand(L("Sie brauchen viel ATP zum Zusammenziehen.", "They need a lot of ATP to contract."), 82, b - 3, 18.5))


def notes_slides():
    x = 336
    i = hand(L("Daten", "Data") + ": 4, 5, 5, 6, 7, 9", x, 326, 19, INK)
    i += hand(L("Mittelwert = 36 : 6 = 6", "Mean = 36 / 6 = 6"), x, 356, 19) + hand(L("Median = 5,5", "Median = 5.5"), x, 384, 19, GREEN) + hand(L("Modus = 5", "Mode = 5"), x, 412, 19, VIOLET)
    i += ring(x + width("Median = ", 19) + 13, 378, 18, 12, RED, 1.5) + hand(L("Mitte von 5 und 6", "between 5 and 6"), x + 104, 446, 16.5, RED) + arrow((x + 140, 431), (x + width("Median = ", 19) + 30, 386), 0.2, RED, 1.3, 6)
    i += hand(L("Statistik I", "Statistics I"), x, 74, 27, INK) + under(x, x + width(L("Statistik I", "Statistics I"), 27), 83, "#F0A020", 2.4)
    i += hand(L("− Klausur am 12. Februar", "− Exam on February 12"), x, 112, 19) + hand(L("− Taschenrechner erlaubt", "− Calculator allowed"), x, 138, 19) + hand(L("− Übung immer Mi, 10 Uhr", "− Tutorial: Wed, 10 am"), x, 164, 19)
    i += hand(L("σ klein: Werte liegen eng", "small σ: close together"), x, 596, 19) + hand(L("σ groß: breit verteilt", "large σ: spread out"), x, 624, 19)
    i += hand(L("→ Bild merken!", "→ remember this!"), x, 660, 19, RED)
    return i


def notes_math():
    s = 14.17
    i = hand(L("Kurvendiskussion", "Curve Sketching"), 57, 68, 34, INK, w=2.3) + under(57, 57 + width(L("Kurvendiskussion", "Curve Sketching"), 34), 79, "#E08A00", 2.6)
    i += hand("f(x) = x³ − 3x", 60, 122, 25, BLUE)
    i += hand(L("Nullstellen", "Zeros"), 60, 162, 20, VIOLET) + hand("x · (x² − 3) = 0", 60, 189, 20) + hand(L("⇒ x = 0  und  x ≈ ±1,73", "⇒ x = 0  and  x ≈ ±1.73"), 60, 216, 20)
    i += hand(L("Extrempunkte", "Extrema"), 60, 258, 20, VIOLET) + hand("f′(x) = 3x² − 3 = 0", 60, 285, 20) + hand("⇒ x = ±1", 60, 312, 20)
    i += hand(L("H(−1 | 2)", "Max(−1, 2)"), 60, 344, 22, RED) + hand(L("T(1 | −2)", "Min(1, −2)"), L(160, 168), 344, 22, RED)
    i += shape("RoundRect", 52, 322, L(194, 210), 33, RED, None, 1.4)
    i += hand(L("Wendepunkt", "Inflection point"), 60, 392, 20, VIOLET) + hand(L("f′′(x) = 6x = 0  ⇒  W(0 | 0)", "f′′(x) = 6x = 0  ⇒  P(0, 0)"), 60, 419, 20)
    # Achsenkreuz genau auf den Kästchen
    ox, oy, k = s * 29, s * 15, s * 2
    i += [{"t": "line", "kind": "Arrow", "a": [ox - 4.4 * s * 1.35, oy], "b": [ox + 4.6 * s * 1.35, oy], "color": INK, "w": 1.4},
          {"t": "line", "kind": "Arrow", "a": [ox, oy + 6.4 * s], "b": [ox, oy - 6.9 * s], "color": INK, "w": 1.4}]
    for n in (-2, -1, 1, 2):
        i += line([(ox + n * k, oy - 3), (ox + n * k, oy + 3)], INK, 1.2) + line([(ox - 3, oy - n * k), (ox + 3, oy - n * k)], INK, 1.2)
    for n in (-2, 1):
        i += hand(str(n).replace("-", "−"), ox + n * k - (9 if n < 0 else 3), oy + 17, 14, INK)
    i += hand("2", ox + 7, oy - 2 * k + 5, 14, INK) + hand("−2", ox - 21, oy + 2 * k + 5, 14, INK)
    f = [(-2.14 + 4.28 * t / 80) for t in range(81)]
    i += line([(ox + u * k, oy - (u ** 3 - 3 * u) * k) for u in f], BLUE, 2.4, press=0.55)
    for u, v, t, dx, dy in ((-1, 2, L("H", "Max"), L(-17, -40), -7), (1, -2, L("T", "Min"), 5, 17), (0, 0, L("W", "P"), 6, -8)):
        i += shape("Ellipse", ox + u * k - 3.4, oy - v * k - 3.4, 6.8, 6.8, RED, RED, 1) + hand(t, ox + u * k + dx, oy - v * k + dy, 18, RED)
    i += hand(L("punktsymmetrisch", "symmetric about"), ox - 58, oy + 7.7 * s, 20, GREEN) + hand(L("zum Ursprung", "the origin"), ox - 40, oy + 7.7 * s + 24, 20, GREEN)
    return i


def notes_map():
    i = [{"t": "text", "r": [48, 34, 400, 40], "text": L("Vom Zucker zum ATP", "From Sugar to ATP"), "size": 26, "bold": True, "color": "#1A2A55"}]
    i += shape("Ellipse", 48, 112, 104, 62, "#B7791F", "#FCE7B2", 1.8, L("Glucose", "Glucose"), 16, True, "#6B4500")
    boxes = ((L("Glykolyse", "Glycolysis"), 206, "#2F6FDE", "#DCE9FF", "#173E8C"), (L("Citratzyklus", "Citric acid cycle"), 206, "#7A4BD0", "#EBE1FF", "#43218A"), (L("Atmungskette", "Transport chain"), 206, "#1E8E5A", "#D6F5E4", "#0E5434"))
    for n, (t, x, c, f, tc) in enumerate(boxes):
        i += shape("RoundRect", x, 112 + n * 126, 156, 62, c, f, 1.8, t, 17, True, tc)
    i += [{"t": "line", "kind": "Arrow", "a": [156, 143], "b": [202, 143], "color": INK, "w": 1.8},
          {"t": "line", "kind": "Arrow", "a": [284, 178], "b": [284, 234], "color": INK, "w": 1.8},
          {"t": "line", "kind": "Arrow", "a": [284, 304], "b": [284, 360], "color": INK, "w": 1.8}]
    i += shape("Star", 58, 344, 96, 92, "#D9480F", "#FFD8A8", 1.8, None)
    i += hand("ATP!", 82, 396, 22, "#A83200", w=1.9)
    i += [{"t": "line", "kind": "Arrow", "a": [202, 395], "b": [158, 395], "color": INK, "w": 1.8}]
    i += hand(L("im Zellplasma", "in the cytoplasm"), 384, 150, 21, "#2F6FDE") + hand(L("in der Matrix", "in the matrix"), 384, 276, 21, "#7A4BD0") + hand(L("innere Membran", "inner membrane"), 384, 402, 21, "#1E8E5A")
    i += [{"t": "table", "r": [48, 474, 500, 108], "rows": 4, "cols": 3, "size": 12, "color": "#5B6780",
           "cells": L(["Schritt", "Ort", "ATP", "Glykolyse", "Zellplasma", "2", "Citratzyklus", "Matrix", "2", "Atmungskette", "innere Membran", "etwa 26"],
                     ["Step", "Place", "ATP", "Glycolysis", "cytoplasm", "2", "Citric acid cycle", "matrix", "2", "Transport chain", "inner membrane", "about 26"])}]
    return i


def notes_garden():
    G, B = "#2F7D32", "#7A4A1E"
    i = hand(L("Gartenplan Frühjahr", "Garden Plan, Spring"), 60, 62, 32, INK, w=2.2) + under(60, 60 + width(L("Gartenplan Frühjahr", "Garden Plan, Spring"), 32), 73, "#59A14F", 2.6)
    r = random.Random(3)

    def bed(x, y, w, h, name, col, fill):
        o = shape("RoundRect", x, y, w, h, col, fill, 1.7)
        for a in range(int(x + 16), int(x + w - 8), 22):
            for b in range(int(y + 38), int(y + h - 6), 20):
                cx, cy = a + r.uniform(-2, 2), b + r.uniform(-2, 2)
                o += line([(cx - 5, cy - 3), (cx, cy + 3), (cx + 6, cy - 5)], col, 1.5)
        return o + hand(name, x + 10, y + 24, 20, INK)

    i += bed(60, 100, 150, 120, L("Tomaten", "Tomatoes"), "#C0392B", "#FADBD8")
    i += bed(226, 100, 120, 120, L("Salat", "Lettuce"), G, "#D5F0D6")
    i += bed(60, 238, 286, 84, L("Erdbeeren", "Strawberries"), "#C2185B", "#FBD9E7")
    i += shape("RoundRect", 60, 352, 200, 92, B, "#EAD9C5", 1.7) + hand(L("Terrasse", "Terrace"), 118, 405, 22, B)
    for cx, cy, q in ((452, 152, 44), (506, 262, 33)):
        i += line([(cx + (q + 4 * math.sin(7 * t)) * math.cos(t), cy + (q + 4 * math.sin(7 * t)) * math.sin(t)) for t in (k * 0.06 for k in range(107))], G, 2.2)
        i += line([(cx + 0.62 * q * math.cos(t) * (1 - t / 14), cy + 0.62 * q * math.sin(t) * (1 - t / 14)) for t in (k * 0.12 for k in range(80))], "#7CB87F", 1.6)
    i += hand(L("Apfelbaum", "Apple tree"), 418, 220, 19, G) + hand(L("Birne", "Pear"), 488, 316, 19, G)
    path = [(278, 398), (330, 392), (374, 360), (384, 300), (380, 220), (384, 150), (394, 106)]
    from handschrift import _curve
    for d in (-9, 9):
        i += line([(x + d, y + d * 0.7) for x, y in _curve(*path)], "#8A8F98", 1.6)
    i += hand(L("Noch kaufen:", "To buy:"), 408, 366, 20, RED)
    for n, t in enumerate(L(("Erde, 4 Säcke", "Rankhilfe", "Gießkanne"), ("Soil, 4 bags", "Trellis", "Watering can"))):
        y = 392 + n * 25
        i += shape("Rect", 408, y - 11, 11, 11, INK, None, 1.2) + hand(t, 427, y, 19)
        if n == 1:
            i += line([(409, y - 6), (413, y - 1), (423, y - 15)], G, 2.2)
    return i


def notes_list():
    i = hand(L("Packliste Wanderung", "Hiking Checklist"), 62, 70, 32, INK, w=2.2)
    i += under(62, 62 + width(L("Packliste Wanderung", "Hiking Checklist"), 32), 81, "#2F6FDE", 2.6)
    things = L(("Regenjacke", "Wasser, 2 Liter", "Brote und Äpfel", "Karte", "Pflaster", "Taschenlampe", "Sonnencreme"),
               ("Rain jacket", "Water, 2 liters", "Sandwiches, apples", "Map", "Band-aids", "Flashlight", "Sunscreen"))
    for n, t in enumerate(things):
        y = 130 + n * 44
        i += shape("Rect", 66, y - 18, 20, 20, INK, None, 1.6) + hand(t, 102, y, 26)
        if n in (0, 1, 3):
            i += line([(68, y - 9), (75, y - 1), (93, y - 26)], GREEN, 3)
    # Berge mit Sonne
    i += line([(330, 330), (392, 212), (420, 262), (462, 172), (540, 330)], INK, 2.4) + line([(441, 214), (456, 226), (468, 208), (484, 222)], INK, 1.8)
    i += line([(372 + 24 * math.cos(t), 150 + 24 * math.sin(t)) for t in (k * 0.13 for k in range(50))], "#E08A00", 2.4)
    for k in range(8):
        a = k * math.tau / 8
        i += line([(372 + 33 * math.cos(a), 150 + 33 * math.sin(a)), (372 + 44 * math.cos(a), 150 + 44 * math.sin(a))], "#E08A00", 2.4)
    return i


# ---------------------------------------------------------------- Skript ohne Platz am Rand: hier wird die Seite breiter
FULL_W = 595


def full_script():
    d = pymupdf.open()
    p = d.new_page(width=FULL_W, height=842)
    fonts(p)
    x0, w = 34, 527
    p.insert_text((x0, 30), L("Psychologie  ·  Lernen und Gedächtnis", "Psychology  ·  Learning and Memory"), fontname="R", fontsize=8.5, color=MID)
    p.insert_text((x0 + w - 33, 30), L("Seite", "Page") + " 52", fontname="R", fontsize=8.5, color=MID)
    p.draw_line((x0, 37), (x0 + w, 37), color=(0.8, 0.83, 0.88), width=0.7)
    p.insert_text((x0, 70), L("4  Wie das Gedächtnis arbeitet", "4  How Memory Works"), fontname="B", fontsize=24, color=DARK)

    def section(y, title, *texts):
        p.insert_text((x0, y), title, fontname="S", fontsize=14.5, color=DARK)
        y += 21
        for t in texts:
            y = para(p, x0, y, w, t, size=11.2, lead=1.5) + 5
        return y + 8

    y = section(98, L("4.1  Drei Speicher", "4.1  Three Stores"),
                L("Was wir sehen und hören, landet zuerst im sensorischen Gedächtnis. Dort bleibt es nur einen Augenblick. Worauf wir achten, gelangt weiter in das "
                  "Kurzzeitgedächtnis. Es hält wenige Eindrücke für etwa 20 bis 30 Sekunden fest, danach gehen sie verloren oder neue verdrängen sie.",
                  "What we see and hear first lands in sensory memory. It stays there for just a moment. Whatever we pay attention to moves on to short-term memory. "
                  "It holds a few items for about 20 to 30 seconds. After that they are lost, or new ones push them out."),
                L("Erst durch Wiederholen und durch das Verknüpfen mit Bekanntem kommt Wissen in das Langzeitgedächtnis. Sein Platz gilt als praktisch unbegrenzt. "
                  "Dass wir uns trotzdem nicht an alles erinnern, liegt oft am Abrufen: Das Wissen ist da, aber der passende Hinweis fehlt.",
                  "Only by repeating it and linking it to what we already know does knowledge reach long-term memory. Its capacity is considered practically unlimited. "
                  "If we still cannot remember everything, retrieval is often to blame: the knowledge is there, but the right cue is missing."))
    y = section(y, L("4.2  Vergessen", "4.2  Forgetting"),
                L("Hermann Ebbinghaus lernte sinnlose Silben auswendig und prüfte später, wie viel Mühe er beim erneuten Lernen sparte. Das meiste ging gleich am "
                  "Anfang verloren, danach verlief die Kurve immer flacher. Abbildung 4.1 zeigt seine Werte aus dem Jahr 1885.",
                  "Hermann Ebbinghaus memorized nonsense syllables and later checked how much effort he saved when learning them again. Most was lost right at the "
                  "start, then the curve became flatter and flatter. Figure 4.1 shows his results from 1885."))
    # Vergessenskurve mit den Werten von Ebbinghaus
    data = ((0, 100), (0.014, 58.2), (0.0417, 44.2), (0.375, 35.8), (1, 33.7), (2, 27.8), (6, 25.4), (31, 21.1))
    gx, gy, gw, gh = x0 + 34, y + 104, w - 60, 96
    at = lambda day, v: (gx + gw * math.log1p(day * 24) / math.log1p(31 * 24), gy - gh * v / 100)
    for v in (0, 50, 100):
        q = gy - gh * v / 100
        p.draw_line((gx, q), (gx + gw, q), color=(0.84, 0.87, 0.92), width=0.7)
        t = f"{v} %"
        p.insert_text((gx - 6 - _metrics["R"].text_length(t, 8), q + 3), t, fontname="R", fontsize=8, color=TEXT)
    s = p.new_shape()
    s.draw_polyline([at(*v) for v in data])
    s.finish(color=(0.24, 0.35, 0.75), width=2.2, closePath=False)
    s.commit()
    for v in data:
        p.draw_circle(at(*v), 2.6, color=None, fill=(0.24, 0.35, 0.75))
    for day, t in ((0.0417, L("1 Stunde", "1 hour")), (1, L("1 Tag", "1 day")), (6, L("6 Tage", "6 days")), (31, L("31 Tage", "31 days"))):
        n = _metrics["R"].text_length(t, 8)
        p.insert_text((min(at(day, 0)[0] - n / 2, gx + gw - n), gy + 12), t, fontname="R", fontsize=8, color=TEXT)
    p.insert_text((x0, gy + 32), L("Abb. 4.1  So viel Mühe spart das erneute Lernen (Ebbinghaus, 1885)", "Fig. 4.1  Effort saved when learning again (Ebbinghaus, 1885)"),
                  fontname="I", fontsize=9, color=MID)
    y = section(gy + 60, L("4.3  Wiederholen mit Abstand", "4.3  Spaced Repetition"),
                L("Wer den Stoff auf mehrere Tage verteilt, behält mehr als jemand, der dieselbe Zeit am Stück lernt. Am meisten bringt eine Wiederholung, kurz bevor "
                  "das Gelernte verblasst. Noch besser ist es, sich selbst abzufragen, statt den Text nur ein weiteres Mal zu lesen.",
                  "People who spread their studying over several days remember more than those who spend the same time in one go. A repetition helps most shortly before "
                  "the memory fades. Testing yourself works even better than just reading the text one more time."),
                L("Auch Schlaf gehört zum Lernen. In der Nacht festigt das Gehirn, was am Tag neu war. Eine Pause ist deshalb keine verlorene Zeit, sondern ein Teil "
                  "der Arbeit.",
                  "Sleep is part of learning, too. At night, the brain strengthens what was new during the day. A break is therefore not lost time, but part of the work."))
    # Zweite Seite, damit die Datei nach einem richtigen Skript aussieht
    q = d.new_page(width=FULL_W, height=842)
    fonts(q)
    q.insert_text((x0, 70), L("4.4  Merkhilfen", "4.4  Memory Aids"), fontname="S", fontsize=14.5, color=DARK)
    para(q, x0, 92, w, L("Bilder, Geschichten und Reime geben dem Gedächtnis zusätzliche Hinweise. Je ungewöhnlicher ein Bild ist, desto leichter fällt das Abrufen.",
                         "Pictures, stories and rhymes give memory extra cues. The more unusual a picture is, the easier it is to recall."), size=11.2, lead=1.5)
    d.set_toc([[1, L("4  Wie das Gedächtnis arbeitet", "4  How Memory Works"), 1], [2, L("4.4  Merkhilfen", "4.4  Memory Aids"), 2]])
    d.save(OUT / "voll.pdf")
    return d


def notes_full(d):
    """Notizen auf dem neuen Platz rechts neben der Seite, dazu Markierungen im gedruckten Text"""
    p = d[0]
    find = lambda t: p.search_for(t)
    i = mark(find(L("Wiederholen und durch das Verknüpfen mit Bekanntem", "repeating it and linking it to what we already know")))
    i += mark(find(L("sich selbst abzufragen", "Testing yourself")), "#8BE28B")
    x = FULL_W + 34
    i += hand(L("Kurz gesagt", "In short"), x, 78, 44, INK, w=3) + under(x, x + width(L("Kurz gesagt", "In short"), 44), 92, "#E08A00", 3.4)
    # Drei Speicher
    for n, (t, sub, c, f, tc) in enumerate(((L("Sinne", "Senses"), L("ein Moment", "a moment"), "#B7791F", "#FCE7B2", "#6B4500"),
                                            (L("Kurzzeit", "Short-term"), L("≈ 30 Sekunden", "≈ 30 seconds"), "#2F6FDE", "#DCE9FF", "#173E8C"),
                                            (L("Langzeit", "Long-term"), L("fast ohne Ende", "almost endless"), "#1E8E5A", "#D6F5E4", "#0E5434"))):
        bx = x + n * 183
        i += shape("RoundRect", bx, 122, 134, 54, c, f, 2, t, 19, True, tc) + hand(sub, bx + 4, 194, 20, c)
        if n < 2:
            i += [{"t": "line", "kind": "Arrow", "a": [bx + 138, 149], "b": [bx + 179, 149], "color": INK, "w": 2}]
    i += arrow((x + 255, 116), (x + 425, 116), -0.17, RED, 2.2, 10) + hand(L("wiederholen!", "repeat!"), x + L(286, 306), 92, 26, RED, w=2.2)
    # Vergessenskurve: mit und ohne Wiederholen
    ox, oy, gw, gh = x + 14, 482, 500, 196
    i += [{"t": "line", "kind": "Arrow", "a": [ox, oy], "b": [ox + gw + 14, oy], "color": INK, "w": 2}, {"t": "line", "kind": "Arrow", "a": [ox, oy], "b": [ox, oy - gh - 14], "color": INK, "w": 2}]
    fall = lambda t, k, rest: rest + (1 - rest) * math.exp(-k * t)
    i += line([(ox + 4 + t * 480 / 60, oy - gh * 0.95 * fall(t / 10, 1.5, 0.2)) for t in range(61)], RED, 3, press=0.55)
    reps = ((0, 110, 1.3, 0.42), (110, 240, 0.9, 0.56), (240, 480, 0.55, 0.68))
    for a, b, k, rest in reps:
        i += line([(ox + 4 + a + (b - a) * t / 30, oy - gh * 0.95 * fall(t / 30 * (b - a) / 100, k * 1.6, rest)) for t in range(31)], GREEN, 3, press=0.55)
        if a:
            i += line([(ox + 4 + a, oy - gh * L(0.62, 0.62)), (ox + 4 + a, oy - gh * 0.93)], GREEN, 1.8)
    i += hand(L("mit Wiederholen", "with repetition"), ox + 284, oy - gh * 0.95 - 0, 24, GREEN) + hand(L("ohne", "without"), ox + 330, oy - 56, 24, RED)
    i += hand(L("Zeit", "time"), ox + gw - 34, oy + 24, 20, INK)
    # Merksatz
    i += shape("RoundRect", x, 540, 510, 66, VIOLET, "#6A35A81A", 2, L("Abfragen schlägt nochmal lesen.", "Testing beats rereading."), 22, True, "#4B2380")
    i += hand(L("Plan: nach 1 Tag, 1 Woche, 1 Monat", "Plan: after 1 day, 1 week, 1 month"), x, 654, 25, BLUE)
    for n, t in enumerate(L(("Kapitel 4 lesen", "Karten schreiben", "abfragen"), ("read chapter 4", "write flash cards", "test myself"))):
        y = 700 + n * 38
        i += shape("Rect", x + 2, y - 17, 18, 18, INK, None, 1.6) + hand(t, x + 34, y, 24, BLUE)
        if n < 2:
            i += line([(x + 4, y - 8), (x + 10, y - 1), (x + 27, y - 25)], GREEN, 3)
    return i


# ---------------------------------------------------------------- Infinity: das Sonnensystem, und in der Erde steckt noch mehr
def dot(cx, cy, r, color, fill, w=1.6):
    return shape("Ellipse", cx - r, cy - r, 2 * r, 2 * r, color, fill, w)


def space():
    """Überblick. Mitte der Fläche = Ursprung"""
    white, soft = "#EEF1FF", "#A9B4E8"
    i = []
    # Bahnen als Bögen um die Sonne, die links halb im Bild steht
    sx, sy = -560, 30
    planets = ((L("Merkur", "Mercury"), 215, 11, "#B9A58F", -34), (L("Venus", "Venus"), 290, 19, "#E9B872", 28), (L("Erde", "Earth"), 392, 34, "#3E8EE8", -11),
               (L("Mars", "Mars"), 505, 15, "#E0633A", 24), (L("Jupiter", "Jupiter"), 635, 62, "#D9A777", -15), (L("Saturn", "Saturn"), 770, 48, "#E6CF95", 13),
               (L("Uranus", "Uranus"), 880, 29, "#8FDDE0", -19), (L("Neptun", "Neptune"), 955, 27, "#5B7BF0", 9))
    for _, r, *_ in planets:
        i += line([(sx + r * math.cos(t), sy + r * 0.92 * math.sin(t)) for t in (math.radians(a) for a in range(-52, 53, 2))], "#5A67B8", 1.3, taper=False)
    i += dot(sx, sy, 128, "#FFB52E", "#FFD257", 3)
    for k in range(-5, 6):
        a = math.radians(k * 16)
        i += line([(sx + 140 * math.cos(a), sy + 140 * math.sin(a)), (sx + 164 * math.cos(a), sy + 164 * math.sin(a))], "#FFC94D", 4)
    i += hand(L("Sonne", "Sun"), sx - width(L("Sonne", "Sun"), 44) / 2, sy + 14, 44, "#6B4500", w=3.2)
    at = {}
    for name, r, size, col, deg in planets:
        a = math.radians(deg)
        x, y = sx + r * math.cos(a), sy + r * 0.92 * math.sin(a)
        at[name] = (x, y, size)
        i += dot(x, y, size, col, col, 1)
        if name == "Saturn":
            i += [{"t": "stroke", "pen": "Fountain", "color": "#FFF1C7", "w": 3, "op": 1, "pts": line([(x + 86 * math.cos(t) * 0.96 - 24 * math.sin(t) * 0.28, y + 86 * math.cos(t) * 0.28 + 24 * math.sin(t) * 0.96)
                                                                                                       for t in (k * 0.1 for k in range(64))], taper=False)[0]["pts"]}]
        if name == "Jupiter":
            for q, h in ((-26, 0.86), (-4, 0.99), (22, 0.9)):
                i += line(bow((x - size * h * 0.95, y + q), (x + size * h * 0.95, y + q), 0.04), "#A8714A", 5, taper=False)
        big = 32 if size > 40 else 27
        below = deg < 0
        i += hand(name, x - width(name, big) / 2, y + size + big + (24 if name == "Saturn" else 4), big, white, w=2.2)
    i += hand(L("Unser Sonnensystem", "Our Solar System"), -330, -330, 60, white, w=4) + under(-330, -330 + width(L("Unser Sonnensystem", "Our Solar System"), 60), -312, "#FFC94D", 4)
    i += hand(L("nicht maßstäblich", "not to scale"), -40, 330, 24, soft)
    return i, at[L("Erde", "Earth")]


def earth():
    """Was in der Erde steckt; wird sehr klein in den Planeten gelegt. Mitte = Ursprung, Halbmesser 300"""
    i = dot(0, 0, 300, "#1F5FB0", "#3E8EE8", 5)
    for r, c, f in ((262, "#B4451F", "#E2703A"), (168, "#C98A12", "#F6B93B"), (82, "#D9B24A", "#FFF0B8")):
        i += dot(0, 0, r, c, f, 4)
    for t, y, s, c in ((L("Kruste", "Crust"), -270, 26, "#FFFFFF"), (L("Mantel", "Mantle"), -200, 48, "#5A1D08"), (L("äußerer Kern", "outer core"), -112, 36, "#5E3A00"),
                       (L("innerer", "inner"), 0, 34, "#5E3A00"), (L("Kern", "core"), 36, 34, "#5E3A00")):
        i += hand(t, -width(t, s) / 2, y, s, c, w=s * 0.08)
    i += hand(L("flüssig", "liquid"), -width(L("flüssig", "liquid"), 32) / 2, 136, 32, "#8A3B00")
    i += hand(L("2900 km dick", "2900 km thick"), -width(L("2900 km dick", "2900 km thick"), 36) / 2, 226, 36, "#FFF1E6")
    return i


# ---------------------------------------------------------------- Skizze, die sauber wird
ROUGH = ((44, 64, 104, 66), (186, 64, 112, 66), (336, 51, 108, 92), (478, 54, 96, 84))


def rough(kind, x, y, w, h):
    """Ein Zug, wie man die Form schnell mit der Hand zeichnet"""
    r = random.Random(kind)
    if kind == "Ellipse":
        q = [(x + w / 2 + w / 2 * (1 + 0.035 * math.sin(3 * t)) * math.cos(t - 2), y + h / 2 + h / 2 * (1 + 0.05 * math.cos(2 * t)) * math.sin(t - 2)) for t in (k * 0.12 for k in range(54))]
    else:
        c = {"Rect": ((0.02, 0.04), (0.98, 0.0), (1.0, 0.97), (0.03, 1.0)), "Diamond": ((0.5, 0), (1, 0.48), (0.52, 1), (0, 0.52)), "Triangle": ((0.5, 0), (1, 0.98), (0, 1))}[kind]
        c = [(x + a * w, y + b * h) for a, b in c]
        c.append((c[0][0] + 3, c[0][1] + 4))
        q = []
        for a, b in zip(c, c[1:]):
            q += bow(a, b, r.uniform(-0.035, 0.035), 16)[:-1]
        q.append(c[-1])
    return line(q, BLUE, 2.6, press=0.55)


def sketch():
    """Alles, was um die Formen herum steht. Die sauberen Formen macht Motiz selbst aus den groben (siehe bilder.cpp)"""
    i = hand(L("So gezeichnet …", "Drawn like this …"), 40, 40, 28, INK, w=2.2)
    i += hand(L("… und so wird es!", "… and it turns into this!"), 40, 188, 28, INK, w=2.2)
    for n in range(3):
        a, b = ROUGH[n], ROUGH[n + 1]
        q = [(a[0] + a[2] + 6, 97 + n % 2), (b[0] - (4 if n < 2 else -14), 98 - n % 2)]
        i += line(bow(q[0], q[1], 0.06 * (-1) ** n, 12), BLUE, 2.4)
    return i


def main():
    OUT.mkdir(parents=True, exist_ok=True)
    d = script()
    slides()
    full = full_script()
    sky, home = space()
    pages = {"skript1": notes_script(d), "skript2": notes_script2(d), "skript3": notes_task(), "folien": notes_slides(), "mathe": notes_math(),
             "schema": notes_map(), "garten": notes_garden(), "liste": notes_list(), "voll": notes_full(full), "weltall": sky, "erde": earth()}
    for n, kind in enumerate(("Ellipse", "Rect", "Diamond", "Triangle")):
        pages[f"grob{n}"] = rough(kind, *ROUGH[n])
    pages["skizze"] = sketch()
    pages["erde-ort"] = [{"at": home}]
    (OUT / "szenen.json").write_text(json.dumps(pages, ensure_ascii=False), encoding="utf8")
    print({k: len(v) for k, v in pages.items()})


main()
