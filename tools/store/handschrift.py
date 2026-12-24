"""Macht aus Text Stiftstriche für die Beispielseiten der Store-Bilder.

Vorlage ist die Schrift "Ink Free", die bei Windows dabei ist. Jeder Buchstabe wird auf seine Mittellinie verdünnt und
als Linienzug mit Druck ausgegeben. In der App sind das ganz normale Striche, wie mit dem Stift geschrieben.
"""
import math
import random
from functools import lru_cache

import numpy as np
from PIL import Image, ImageDraw, ImageFont
from skimage.morphology import skeletonize

FONT = "C:/Windows/Fonts/Inkfree.ttf"
EM = 300
PAD = 80
_font = ImageFont.truetype(FONT, EM)


def _neighbours(p, pts):
    y, x = p
    return [(y + dy, x + dx) for dy in (-1, 0, 1) for dx in (-1, 0, 1) if (dy or dx) and (y + dy, x + dx) in pts]


def _direction(path, end, n=14):
    """Richtung, in der der Linienzug an seinem Ende hinausläuft"""
    p = path if end else path[::-1]
    a, b = p[max(0, len(p) - n)], p[-1]
    d = math.hypot(b[0] - a[0], b[1] - a[1]) or 1
    return (b[0] - a[0]) / d, (b[1] - a[1]) / d


def _trace(img):
    pts = {tuple(p) for p in np.argwhere(skeletonize(img))}
    # Kreuzungen sind oft Klumpen aus mehreren Punkten: zusammenfassen
    knots = {p for p in pts if len(_neighbours(p, pts)) > 2}
    group, seen = {}, set()
    for k in knots:
        if k in seen:
            continue
        stack, blob = [k], []
        seen.add(k)
        while stack:
            q = stack.pop()
            blob.append(q)
            for n in _neighbours(q, knots):
                if n not in seen:
                    seen.add(n)
                    stack.append(n)
        c = (sum(b[0] for b in blob) / len(blob), sum(b[1] for b in blob) / len(blob))
        for b in blob:
            group[b] = c
    rest = pts - knots
    used, paths = set(), []

    def follow(start):
        path, cur = [start], start
        used.add(start)
        while True:
            nxt = [n for n in _neighbours(cur, rest) if n not in used]
            if not nxt:
                return path
            cur = min(nxt, key=lambda n: abs(n[0] - cur[0]) + abs(n[1] - cur[1]))
            used.add(cur)
            path.append(cur)

    ends = [p for p in rest if len(_neighbours(p, rest)) < 2]
    for p in sorted(ends) + sorted(rest):
        if p in used:
            continue
        path = follow(p)
        a = next((group[n] for n in _neighbours(path[0], knots)), None)
        b = next((group[n] for n in _neighbours(path[-1], knots)), None)
        if len(path) == 1 and a and b is a:
            continue
        ring = a is None and b is None and len(path) > 20 and math.dist(path[0], path[-1]) < 3
        paths.append([list(path if not ring else path + [path[0]]), a, b])
    # Zacken an den Kreuzungen weglassen
    keep = []
    for path, a, b in paths:
        if (a is None) != (b is None) and len(path) < 13:
            continue
        keep.append(([a] if a else []) + path + ([b] if b else []))
        keep[-1] = [keep[-1], a, b]
    # An einer Kreuzung läuft der Strich geradeaus weiter
    while True:
        best = None
        for i in range(len(keep)):
            for ei in (1, 2):
                k = keep[i][ei]
                if k is None:
                    continue
                di = _direction(keep[i][0], ei == 2)
                for j in range(i, len(keep)):
                    for ej in (1, 2):
                        if (j == i and ej <= ei) or keep[j][ej] != k:
                            continue
                        dj = _direction(keep[j][0], ej == 2)
                        s = di[0] * dj[0] + di[1] * dj[1]
                        if s < -0.72 and (best is None or s < best[0]):
                            best = (s, i, ei, j, ej)
        if best is None:
            break
        _, i, ei, j, ej = best
        if i == j:
            keep[i][1] = keep[i][2] = None
            continue
        p = keep[i][0] if ei == 2 else keep[i][0][::-1]
        q = keep[j][0] if ej == 1 else keep[j][0][::-1]
        other = keep[i][3 - ei], keep[j][3 - ej]
        joined = [p + q[1:], other[0], other[1]]
        keep = [k for n, k in enumerate(keep) if n not in (i, j)] + [joined]
    return [k[0] for k in keep]


def _smooth(path, sigma):
    a = np.array(path, float)
    if len(a) < 6:
        return a
    n = int(3 * sigma)
    w = np.exp(-0.5 * (np.arange(-n, n + 1) / sigma) ** 2)
    w /= w.sum()
    closed = math.dist(a[0], a[-1]) < 3
    if closed:
        ext = np.concatenate([a[-n - 1:-1], a, a[1:n + 1]]) if len(a) > n + 1 else np.pad(a, ((n, n), (0, 0)), "wrap")
    else:
        # am Ende gespiegelt, damit der Strich dort nicht kürzer wird
        head = 2 * a[0] - a[min(n, len(a) - 1):0:-1]
        tail = 2 * a[-1] - a[-2:-min(n, len(a) - 1) - 2:-1]
        ext = np.concatenate([head, a, tail])
        n = len(head)
    out = np.stack([np.convolve(ext[:, k], w, "same") for k in (0, 1)], 1)
    return out[n:n + len(a)]


def _curve(*p):
    """Weicher Linienzug durch wenige Stützpunkte"""
    a = np.array(p, float)
    t = np.linspace(0, len(a) - 1, 12 * (len(a) - 1) + 1)
    i = np.clip(t.astype(int), 0, len(a) - 2)
    f = (t - i)[:, None]
    q = np.concatenate([[2 * a[0] - a[1]], a, [2 * a[-1] - a[-2]]])
    p0, p1, p2, p3 = q[i], q[i + 1], q[i + 2], q[i + 3]
    return [tuple(v) for v in 0.5 * (2 * p1 + (p2 - p0) * f + (2 * p0 - 5 * p1 + 4 * p2 - p3) * f ** 2 + (3 * p1 - p0 - 3 * p2 + p3) * f ** 3)]


# Zeichen, die es in der Vorlage nicht gibt: Striche und Breite
_own = {
    "\u00b7": ([[(0.09, -0.19), (0.095, -0.185), (0.1, -0.18), (0.095, -0.176)]], 0.2),
    "\u2212": ([_curve((0.06, -0.2), (0.17, -0.205), (0.28, -0.2))], 0.34),
    "\u2192": ([_curve((0.05, -0.2), (0.25, -0.21), (0.47, -0.2)), _curve((0.34, -0.31), (0.42, -0.25), (0.48, -0.2), (0.41, -0.14), (0.34, -0.09))], 0.55),
    "\u21d2": ([_curve((0.05, -0.25), (0.25, -0.255), (0.42, -0.25)), _curve((0.05, -0.15), (0.25, -0.155), (0.42, -0.15)),
                _curve((0.34, -0.34), (0.44, -0.26), (0.5, -0.2), (0.43, -0.13), (0.34, -0.05))], 0.58),
    "\u2032": ([_curve((0.1, -0.5), (0.08, -0.45), (0.05, -0.38))], 0.13),
    "\u2264": ([_curve((0.27, -0.36), (0.16, -0.29), (0.05, -0.22), (0.16, -0.16), (0.28, -0.11)), _curve((0.05, -0.02), (0.17, -0.025), (0.28, -0.02))], 0.34),
    "\u2248": ([_curve((0.05, -0.23), (0.11, -0.28), (0.18, -0.24), (0.24, -0.21), (0.31, -0.26)),
                _curve((0.05, -0.12), (0.11, -0.17), (0.18, -0.13), (0.24, -0.1), (0.31, -0.15))], 0.37),
    "\u03c3": ([_curve((0.3, -0.31), (0.17, -0.31), (0.07, -0.23), (0.06, -0.1), (0.14, -0.01), (0.24, -0.06), (0.26, -0.18), (0.18, -0.3))], 0.34),
    "\u2082": ([_curve((0.03, 0.0), (0.09, -0.05), (0.15, -0.01), (0.12, 0.07), (0.03, 0.14)), _curve((0.03, 0.14), (0.1, 0.135), (0.17, 0.14))], 0.2),
}


def advance(text):
    """Laufweite in Geviert, auch mit den eigenen Zeichen"""
    return sum(_own[c][1] for c in text if c in _own) + _font.getlength("".join(c for c in text if c not in _own)) / EM


@lru_cache(None)
def glyph(ch):
    """Striche eines Zeichens in Geviert-Einheiten, Ursprung auf der Grundlinie"""
    if ch in _own:
        return _own[ch]
    asc, _ = _font.getmetrics()
    img = Image.new("L", (int(_font.getlength(ch)) + 2 * PAD, 2 * EM), 0)
    ImageDraw.Draw(img).text((PAD, PAD), ch, font=_font, fill=255)
    a = np.array(img) > 127
    out = []
    if a.any():
        for p in _trace(a):
            if len(p) < 3:
                # Punkt: ein ganz kurzer Strich
                y, x = p[0]
                p = [(y, x - 2), (y, x), (y + 2, x + 2)]
            q = _smooth(p, 5)
            step = max(1, len(q) // max(3, len(q) // 7))
            q = np.concatenate([q[:-1:step], q[-1:]])
            s = [((x - PAD) / EM, (y - PAD - asc) / EM) for y, x in q]
            if s[0][0] - s[-1][0] > 0.03 and abs(s[0][1] - s[-1][1]) < 0.08:
                s.reverse()  # waagrechte Striche von links nach rechts
            out.append(s)
        out.sort(key=lambda s: min(p[0] for p in s))
    return out, _font.getlength(ch) / EM


def width(text, size):
    return advance(text) * size


def write(text, x, y, size, seed=0, slope=0.0, loose=1.0):
    """Text mit Grundlinie bei y (Seitenpunkte). Liefert eine Liste von Strichen [[x, y, Druck], ...]"""
    r = random.Random(f"{text}{seed}")
    strokes, pen = [], 0.0
    drift = 0.0
    for i, ch in enumerate(text):
        shapes, _ = glyph(ch)
        drift = 0.7 * drift + r.uniform(-1, 1) * 0.012 * loose
        k = 1 + r.uniform(-0.035, 0.035) * loose
        turn = math.radians(r.uniform(-2.2, 2.2) * loose)
        wob = [r.uniform(-1, 1) * 0.011 * loose for _ in range(4)]
        for s in shapes:
            pts = []
            n = len(s)
            press = r.uniform(0.42, 0.56)
            for j, (gx, gy) in enumerate(s):
                gx2 = gx + wob[0] * math.sin(5 * gy + wob[1] * 200)
                gy2 = gy + wob[2] * math.sin(6 * gx + wob[3] * 200)
                px = pen + k * (gx2 * math.cos(turn) - gy2 * math.sin(turn))
                py = drift + k * (gx2 * math.sin(turn) + gy2 * math.cos(turn))
                t = j / max(1, n - 1)
                p = press * (0.55 + 0.45 * min(1, t * 5)) * (0.5 + 0.5 * min(1, (1 - t) * 4)) + 0.1 * math.sin(3 * t + i)
                pts.append([round(x + px * size, 3), round(y + (py + slope * px) * size, 3), round(max(0.12, p), 3)])
            strokes.append(pts)
        pen = advance(text[:i + 1]) + r.uniform(-0.008, 0.012) * loose
    return strokes


if __name__ == "__main__":
    import sys
    S = 3
    img = Image.new("RGB", (560 * S, 300 * S), "white")
    d = ImageDraw.Draw(img)
    for n, t in enumerate(["Kurvendiskussion f(x) = x³ − 3x", "Mitochondrien: Kraftwerk der Zelle!", "prüfungsrelevant? → Seite 14",
                           "ABCDEFGHIJKLMNOPQRSTUVWXYZ ÄÖÜ", "abcdefghijklmnopqrstuvwxyz äöüß 0123456789", "f′(x) = 3x² − 3 ⇒ x ≈ ±1 → H₂O, σ ≤ 2"]):
        for s in write(t, 15, 40 + 46 * n, 28):
            d.line([(p[0] * S, p[1] * S) for p in s], fill=(20, 40, 120), width=4, joint="curve")
    img.save(sys.argv[1])
