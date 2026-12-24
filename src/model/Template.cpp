#include "Template.h"

#include "core/Language.h"

#include <QJsonDocument>
#include <QJsonObject>
#include <cmath>

QString Template::name(Kind k)
{
    static const char *n[] = {"Blanko", "Liniert", "Liniert mit Rand", "Kariert", "Gepunktet",
                              "Isometrisch", "Millimeterpapier", "Notenlinien", "Cornell"};
    return lang::t(n[int(k)]);
}

double Template::defaultSpacing(Kind k)
{
    switch (k) {
    case Lined:
    case LinedMargin:
    case Cornell:    return 8 * kMm;
    case Grid:
    case Dots:
    case Isometric:  return 5 * kMm;
    case Millimeter: return 1 * kMm;
    case Music:      return 1.8 * kMm;
    default:         return 5 * kMm;
    }
}

double Template::effectiveSpacing() const
{
    return spacing > 0 ? std::max(spacing, 1.5) : defaultSpacing(kind);
}

DrawOps Template::ops(const QRectF &r) const
{
    DrawOps ops;
    if (paper != QColor(Qt::white) && paper.isValid()) {
        DrawOp f;
        f.color = paper;
        f.path.addRect(r);
        ops << f;
    }
    if (kind == Blank || r.isEmpty())
        return ops;

    const double s = effectiveSpacing();
    auto stroke = [&](double width, QColor c) {
        DrawOp o;
        o.kind = DrawOp::Stroke;
        o.width = width;
        o.color = c;
        o.cap = Qt::FlatCap;
        return o;
    };
    auto hline = [&](DrawOp &o, double y) {
        o.path.moveTo(r.left(), y);
        o.path.lineTo(r.right(), y);
    };
    auto vline = [&](DrawOp &o, double x) {
        o.path.moveTo(x, r.top());
        o.path.lineTo(x, r.bottom());
    };
    const QColor margin(0xE2, 0x9A, 0x9A);

    switch (kind) {
    case Lined:
    case LinedMargin: {
        DrawOp o = stroke(0.6, line);
        for (double y = r.top() + std::min(20 * kMm, r.height() * 0.1); y < r.bottom() - 5 * kMm; y += s)
            hline(o, y);
        ops << o;
        if (kind == LinedMargin) {
            DrawOp m = stroke(0.8, margin);
            vline(m, r.left() + std::min(25 * kMm, r.width() * 0.2));
            ops << m;
        }
        break;
    }
    case Grid: {
        DrawOp o = stroke(0.45, line);
        // mittig ausrichten, damit links und rechts gleich viel Rest bleibt
        const double ox = std::fmod(r.width(), s) / 2, oy = std::fmod(r.height(), s) / 2;
        for (double x = r.left() + (ox < 0.5 ? s : ox); x < r.right() - 0.3; x += s)
            vline(o, x);
        for (double y = r.top() + (oy < 0.5 ? s : oy); y < r.bottom() - 0.3; y += s)
            hline(o, y);
        ops << o;
        break;
    }
    case Dots: {
        DrawOp o = stroke(1.3, line.darker(118));
        o.cap = Qt::RoundCap;
        o.dash = {0.01, s - 0.01};
        const double ox = std::fmod(r.width(), s) / 2 + s / 2, oy = std::fmod(r.height(), s) / 2 + s / 2;
        for (double y = r.top() + oy; y < r.bottom() - 1; y += s) {
            o.path.moveTo(r.left() + ox, y);
            o.path.lineTo(r.right() - ox + 0.05, y);
        }
        ops << o;
        break;
    }
    case Isometric: {
        DrawOp o = stroke(0.4, line);
        const double dx = s * std::sqrt(3.0) / 2, k = std::tan(M_PI / 6);
        for (double x = r.left() + dx; x < r.right(); x += dx)
            vline(o, x);
        const double w = r.width(), h = r.height(), rise = w * k;
        for (double c = -rise + std::fmod(rise, s); c < h + rise; c += s) {
            // fallende und steigende Geraden, auf das Rechteck beschnitten
            for (int dir : {1, -1}) {
                double x0 = 0, y0 = dir > 0 ? c : c, x1 = w, y1 = c + dir * rise;
                const double m = dir * k;
                if (y0 < 0) { x0 = -y0 / m; y0 = 0; }
                if (y0 > h) { x0 = (h - c) / m; y0 = h; }
                if (y1 > h) { x1 = (h - c) / m; y1 = h; }
                if (y1 < 0) { x1 = -c / m; y1 = 0; }
                if (x1 - x0 > 0.5 && x0 >= -0.01 && x1 <= w + 0.01) {
                    o.path.moveTo(r.left() + x0, r.top() + y0);
                    o.path.lineTo(r.left() + x1, r.top() + y1);
                }
            }
        }
        ops << o;
        break;
    }
    case Millimeter: {
        DrawOp fine = stroke(0.18, line), mid = stroke(0.4, line), bold = stroke(0.75, line.darker(112));
        int i = 0;
        for (double x = r.left(); x < r.right(); x += s, ++i)
            vline(i % 10 == 0 ? bold : i % 5 == 0 ? mid : fine, x);
        i = 0;
        for (double y = r.top(); y < r.bottom(); y += s, ++i)
            hline(i % 10 == 0 ? bold : i % 5 == 0 ? mid : fine, y);
        ops << fine << mid << bold;
        break;
    }
    case Music: {
        DrawOp o = stroke(0.6, line.darker(135));
        const double m = std::min(14 * kMm, r.width() * 0.08), block = 4 * s;
        for (double y = r.top() + 18 * kMm; y + block < r.bottom() - 12 * kMm; y += block + 6.5 * s)
            for (int i = 0; i < 5; ++i) {
                o.path.moveTo(r.left() + m, y + i * s);
                o.path.lineTo(r.right() - m, y + i * s);
            }
        ops << o;
        break;
    }
    case Cornell: {
        DrawOp o = stroke(0.6, line), m = stroke(1.0, margin);
        const double top = r.top() + std::min(24 * kMm, r.height() * 0.12);
        const double bottom = r.bottom() - r.height() * 0.18, left = r.left() + r.width() * 0.29;
        for (double y = top + s; y < bottom - 1; y += s) {
            o.path.moveTo(left, y);
            o.path.lineTo(r.right(), y);
        }
        hline(m, top);
        hline(m, bottom);
        m.path.moveTo(left, top);
        m.path.lineTo(left, bottom);
        ops << o << m;
        break;
    }
    default: break;
    }
    return ops;
}

QByteArray Template::toJson() const
{
    QJsonObject o{{"kind", int(kind)}, {"spacing", spacing}, {"line", line.name()}, {"paper", paper.name()}};
    return QJsonDocument(o).toJson(QJsonDocument::Compact);
}

Template Template::fromJson(const QByteArray &j)
{
    const QJsonObject o = QJsonDocument::fromJson(j).object();
    Template t;
    t.kind = Kind(std::clamp(o["kind"].toInt(), 0, int(Count) - 1));
    t.spacing = o["spacing"].toDouble();
    if (QColor c(o["line"].toString()); c.isValid())
        t.line = c;
    if (QColor c(o["paper"].toString()); c.isValid())
        t.paper = c;
    return t;
}

const QVector<PaperSize> &paperSizes()
{
    static const QVector<PaperSize> s = {
        {"A4", 210, 297},     {"A5", 148, 210},     {"A3", 297, 420},          {"A6", 105, 148},
        {"A2", 420, 594},     {"B5", 176, 250},     {"Letter", 215.9, 279.4},  {"Legal", 215.9, 355.6},
        {"Quadrat", 210, 210}, {"Folie 16:9", 190.5, 338.67}, {"Folie 4:3", 190.5, 254},
    };
    return s;
}
