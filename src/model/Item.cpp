#include "Item.h"

#include "core/Language.h"
#include "core/Platform.h"

#include <QCborArray>
#include <QFont>
#include <QPainter>
#include <QPainterPathStroker>
#include <QRandomGenerator>
#include <QTextLayout>
#include <QtMath>
#include <algorithm>
#include <cmath>

// ---------------------------------------------------------------- Namen

QString penKindName(PenKind k)
{
    static const char *n[] = {"Kugelschreiber", "Füller", "Kalligrafie", "Pinsel", "Bleistift", "Textmarker"};
    return lang::t(n[int(k)]);
}

QString shapeKindName(ShapeKind k)
{
    static const char *n[] = {"Linie", "Pfeil", "Doppelpfeil", "Rechteck", "Abgerundet", "Ellipse", "Dreieck",
                              "Rechtwinklig", "Raute", "Parallelogramm", "Trapez", "Fünfeck", "Sechseck",
                              "Achteck", "Stern", "Kreuz", "Blockpfeil", "Sprechblase", "Wolke", "Zylinder",
                              "Klammer", "Achsenkreuz"};
    return lang::t(n[int(k)]);
}

QString lineDashName(LineDash d)
{
    static const char *n[] = {"Durchgezogen", "Gestrichelt", "Gepunktet", "Strichpunkt"};
    return lang::t(n[int(d)]);
}

quint64 newItemId()
{
    return QRandomGenerator::global()->generate64() >> 1; // positiv, passt in CBOR/PDF
}

// ---------------------------------------------------------------- Vektorhilfen

static inline double len(const QPointF &p) { return std::hypot(p.x(), p.y()); }
static inline double dot(const QPointF &a, const QPointF &b) { return a.x() * b.x() + a.y() * b.y(); }
static inline QPointF unit(const QPointF &p)
{
    const double l = len(p);
    return l > 1e-9 ? p / l : QPointF(0, 0);
}

static double segDist(const QPointF &p, const QPointF &a, const QPointF &b)
{
    const QPointF ab = b - a;
    const double l2 = dot(ab, ab);
    if (l2 < 1e-12)
        return len(p - a);
    const double t = std::clamp(dot(p - a, ab) / l2, 0.0, 1.0);
    return len(p - (a + ab * t));
}

static bool segsCross(const QPointF &a, const QPointF &b, const QPointF &c, const QPointF &d)
{
    auto side = [](const QPointF &p, const QPointF &q, const QPointF &r) {
        return (q.x() - p.x()) * (r.y() - p.y()) - (q.y() - p.y()) * (r.x() - p.x());
    };
    return side(a, b, c) * side(a, b, d) < 0 && side(c, d, a) * side(c, d, b) < 0;
}

static double segSegDist(const QPointF &a, const QPointF &b, const QPointF &c, const QPointF &d)
{
    if (segsCross(a, b, c, d))
        return 0;
    return std::min({segDist(a, c, d), segDist(b, c, d), segDist(c, a, b), segDist(d, a, b)});
}

// ---------------------------------------------------------------- Kurve durch Stützpunkte

namespace {
struct Bez {
    QPointF a, c1, c2, b;
    QPointF at(double t) const
    {
        const double u = 1 - t;
        return a * (u * u * u) + c1 * (3 * u * u * t) + c2 * (3 * u * t * t) + b * (t * t * t);
    }
    QPointF deriv(double t) const
    {
        const double u = 1 - t;
        return (c1 - a) * (3 * u * u) + (c2 - c1) * (6 * u * t) + (b - c2) * (3 * t * t);
    }
};

constexpr double kCornerCos = 0.25; // schärfer als ca. 75° gilt als Ecke

bool isCorner(const QPointF &prev, const QPointF &cur, const QPointF &next)
{
    return dot(unit(cur - prev), unit(next - cur)) < kCornerCos;
}

QPointF tangent(const QPointF &prev, const QPointF &cur, const QPointF &next)
{
    const double d0 = std::max(len(cur - prev), 1e-6), d1 = std::max(len(next - cur), 1e-6);
    return ((cur - prev) / d0 * d1 + (next - cur) / d1 * d0) / (d0 + d1);
}

template <class GetPos>
Bez segment(int i, int n, GetPos pos)
{
    const QPointF a = pos(i), b = pos(i + 1);
    const double d = len(b - a);
    QPointF ta = (b - a) / std::max(d, 1e-6), tb = ta;
    if (i > 0 && !isCorner(pos(i - 1), a, b))
        ta = tangent(pos(i - 1), a, b);
    if (i + 2 < n && !isCorner(a, b, pos(i + 2)))
        tb = tangent(a, b, pos(i + 2));
    return {a, a + ta * (d / 3), b - tb * (d / 3), b};
}

int subdivisions(const Bez &s)
{
    const QPointF a = unit(s.c1 - s.a), m = unit(s.c2 - s.c1), b = unit(s.b - s.c2);
    const double turn = std::acos(std::clamp(dot(a, m), -1.0, 1.0)) + std::acos(std::clamp(dot(m, b), -1.0, 1.0));
    return std::clamp(int(std::ceil(turn / 0.35)), 1, 10);
}
} // namespace

QVector<StrokePoint> sampleStroke(const QVector<StrokePoint> &keys, double step)
{
    const int n = keys.size();
    if (n < 2)
        return keys;
    QVector<StrokePoint> out;
    out.reserve(n * 4);
    out << keys[0];
    auto pos = [&](int i) { return keys[i].pos(); };
    for (int i = 0; i + 1 < n; ++i) {
        const Bez s = segment(i, n, pos);
        const int k = std::max(subdivisions(s), int(std::ceil(len(s.b - s.a) / step)));
        for (int j = 1; j <= k; ++j) {
            const double t = double(j) / k;
            const QPointF q = j == k ? s.b : s.at(t);
            out << StrokePoint{float(q.x()), float(q.y()), float(keys[i].p + (keys[i + 1].p - keys[i].p) * t)};
        }
    }
    return out;
}

QVector<StrokePoint> smoothStroke(const QVector<StrokePoint> &raw, double sigma)
{
    double total = 0;
    for (int i = 1; i < raw.size(); ++i)
        total += len(raw[i].pos() - raw[i - 1].pos());
    sigma = std::min(sigma, total / 8); // i-Punkte und kurze Häkchen nicht verformen
    if (raw.size() < 4 || sigma < 1e-3)
        return raw;

    // Gleichmäßig neu abtasten: sonst zählen Stellen doppelt, an denen der Stift langsam war
    const int n = std::clamp(int(std::ceil(total / (sigma / 3))), 8, 200000);
    const double h = total / n;
    QVector<StrokePoint> u;
    u.reserve(n + 1);
    double done = 0;
    for (int i = 1; i < raw.size(); ++i) {
        const double d = len(raw[i].pos() - raw[i - 1].pos());
        while (u.size() < n && d > 0 && u.size() * h <= done + d) {
            const double t = std::clamp((u.size() * h - done) / d, 0.0, 1.0);
            const QPointF q = raw[i - 1].pos() + (raw[i].pos() - raw[i - 1].pos()) * t;
            u << StrokePoint{float(q.x()), float(q.y()), float(raw[i - 1].p + (raw[i].p - raw[i - 1].p) * t)};
        }
        done += d;
    }
    u << raw.last();
    const int m = u.size();

    // Ecken suchen: dort wird der Strich geteilt, jedes Stück für sich geglättet
    QVector<int> cuts{0};
    const int arm = 5; // rund 1,7 sigma
    const auto turn = [&](int i) { return dot(unit(u[i].pos() - u[i - arm].pos()), unit(u[i + arm].pos() - u[i].pos())); };
    for (int i = arm; i + arm < m; ++i) {
        const double c = turn(i);
        if (c > 0.3)
            continue;
        bool sharpest = true;
        for (int j = std::max(arm, i - arm); j <= std::min(m - 1 - arm, i + arm) && sharpest; ++j)
            sharpest = j == i || turn(j) > c || (turn(j) == c && j > i);
        if (sharpest && i - cuts.last() > 2)
            cuts << i;
    }
    cuts << m - 1;

    // Kern vierter Ordnung: glättet Zittern, lässt aber Krümmung stehen (ein einfacher Gauß macht Kringel kleiner)
    constexpr int R = 9; // drei sigma
    double kern[R + 1];
    for (int k = 0; k <= R; ++k) {
        const double x = k / 3.0;
        kern[k] = (1.5 - 0.5 * x * x) * std::exp(-0.5 * x * x);
    }
    QVector<StrokePoint> out = u;
    for (int c = 0; c + 1 < cuts.size(); ++c) {
        const int a = cuts[c], b = cuts[c + 1];
        // An den Enden punktgespiegelt fortsetzen, damit sie an ihrem Platz bleiben
        const auto at = [&](int i) -> QPointF {
            if (i < a)
                return u[a].pos() * 2 - u[std::min(b, 2 * a - i)].pos();
            if (i > b)
                return u[b].pos() * 2 - u[std::max(a, 2 * b - i)].pos();
            return u[i].pos();
        };
        for (int i = a + 1; i < b; ++i) {
            QPointF q = u[i].pos() * kern[0];
            double w = kern[0], pr = u[i].p * kern[0];
            for (int k = 1; k <= R; ++k) {
                q += (at(i - k) + at(i + k)) * kern[k];
                pr += (u[std::max(a, i - k)].p + u[std::min(b, i + k)].p) * kern[k];
                w += 2 * kern[k];
            }
            out[i] = {float(q.x() / w), float(q.y() / w), float(std::clamp(pr / w, 0.0, 1.0))};
        }
    }
    return out;
}

QVector<StrokePoint> fitStroke(const QVector<StrokePoint> &rawIn, double tol)
{
    // Doppelte Punkte entfernen
    QVector<StrokePoint> raw;
    raw.reserve(rawIn.size());
    for (const auto &p : rawIn)
        if (raw.isEmpty() || len(p.pos() - raw.last().pos()) > 0.02)
            raw << p;
        else
            raw.last().p = std::max(raw.last().p, p.p);
    if (raw.size() <= 2)
        return raw;

    QVector<int> keys{0, int(raw.size() - 1)};
    for (int iter = 0; iter < 24; ++iter) {
        QVector<int> next;
        next.reserve(keys.size() * 2);
        bool added = false;
        auto pos = [&](int i) { return raw[keys[i]].pos(); };
        for (int k = 0; k + 1 < keys.size(); ++k) {
            const int i0 = keys[k], i1 = keys[k + 1];
            next << i0;
            if (i1 - i0 < 2)
                continue;
            const Bez s = segment(k, keys.size(), pos);
            constexpr int N = 12;
            QPointF poly[N + 1];
            for (int j = 0; j <= N; ++j)
                poly[j] = s.at(double(j) / N);
            double worst = 0;
            int worstIdx = -1;
            for (int r = i0 + 1; r < i1; ++r) {
                double best = 1e9;
                int bestJ = 0;
                for (int j = 0; j < N; ++j) {
                    const double d = segDist(raw[r].pos(), poly[j], poly[j + 1]);
                    if (d < best) {
                        best = d;
                        bestJ = j;
                    }
                }
                const double pInterp = raw[i0].p + (raw[i1].p - raw[i0].p) * (bestJ + 0.5) / N;
                const double e = std::max(best / tol, std::abs(raw[r].p - pInterp) / 0.09);
                if (e > worst) {
                    worst = e;
                    worstIdx = r;
                }
            }
            if (worst > 1 && worstIdx > 0) {
                next << worstIdx;
                added = true;
            }
        }
        next << keys.last();
        keys = next;
        if (!added)
            break;
    }
    QVector<StrokePoint> out;
    out.reserve(keys.size());
    for (int k : keys)
        out << raw[k];
    return out;
}

double strokeRadius(PenKind pen, double width, double p)
{
    p = std::clamp(p, 0.0, 1.0);
    switch (pen) {
    case PenKind::Fountain:    return width * 0.5 * (0.35 + 1.05 * std::pow(p, 0.8));
    case PenKind::Calligraphy: return width * 0.5 * (0.75 + 0.5 * p);
    case PenKind::Brush:       return width * 0.5 * (0.08 + 1.7 * std::pow(p, 1.15));
    case PenKind::Pencil:      return width * 0.5 * (0.7 + 0.6 * p);
    default:                   return width * 0.5;
    }
}

// ---------------------------------------------------------------- Umriss für variable Breite

static void addSmooth(QPainterPath &path, const QVector<QPointF> &pts)
{
    // path steht bereits auf pts[0]
    const int n = pts.size();
    auto pos = [&](int i) { return pts[i]; };
    for (int i = 0; i + 1 < n; ++i) {
        const Bez s = segment(i, n, pos);
        path.cubicTo(s.c1, s.c2, s.b);
    }
}

static void addCap(QPainterPath &path, const QPointF &c, double r, const QPointF &from)
{
    // Halbkreis von from (auf dem Kreis um c) zur gegenüberliegenden Seite
    const double a0 = qRadiansToDegrees(std::atan2(-(from.y() - c.y()), from.x() - c.x()));
    path.arcTo(QRectF(c.x() - r, c.y() - r, 2 * r, 2 * r), a0, -180);
}

static void addVariablePiece(QPainterPath &out, const QVector<QPointF> &c, const QVector<double> &r)
{
    const int n = c.size();
    if (n == 0)
        return;
    if (n == 1) {
        out.addEllipse(c[0], r[0], r[0]);
        return;
    }
    QVector<QPointF> L, R;
    L.reserve(n);
    R.reserve(n);
    for (int i = 0; i < n; ++i) {
        QPointF t = i == 0 ? c[1] - c[0] : i == n - 1 ? c[n - 1] - c[n - 2] : tangent(c[i - 1], c[i], c[i + 1]);
        t = unit(t);
        const QPointF nrm(t.y(), -t.x());
        L << c[i] + nrm * r[i];
        R << c[i] - nrm * r[i];
    }
    std::reverse(R.begin(), R.end());
    out.moveTo(L[0]);
    addSmooth(out, L);
    addCap(out, c[n - 1], r[n - 1], L.last());
    out.lineTo(R[0]);
    addSmooth(out, R);
    addCap(out, c[0], r[0], R.last());
    out.closeSubpath();
}

static QPainterPath variableOutline(const QVector<StrokePoint> &keys, PenKind pen, double width)
{
    QPainterPath out;
    out.setFillRule(Qt::WindingFill);
    const int n = keys.size();
    if (n == 0)
        return out;
    QVector<QPointF> c{keys[0].pos()};
    QVector<double> r{strokeRadius(pen, width, keys[0].p)};
    auto pos = [&](int i) { return keys[i].pos(); };
    for (int i = 0; i + 1 < n; ++i) {
        const Bez s = segment(i, n, pos);
        const int k = subdivisions(s);
        for (int j = 1; j <= k; ++j) {
            const double t = double(j) / k;
            c << (j == k ? s.b : s.at(t));
            r << strokeRadius(pen, width, keys[i].p + (keys[i + 1].p - keys[i].p) * t);
        }
        // An echten Ecken neu ansetzen, sonst überschlägt sich der Umriss
        if (i + 2 < n && isCorner(pos(i), pos(i + 1), pos(i + 2))) {
            addVariablePiece(out, c, r);
            c = {s.b};
            r = {strokeRadius(pen, width, keys[i + 1].p)};
        }
    }
    addVariablePiece(out, c, r);
    return out;
}

QPolygonF nibHull(const QPointF &a, double wa, const QPointF &b, double wb, double angleDeg)
{
    const double th = qDegreesToRadians(angleDeg);
    const QPointF u(std::cos(th), -std::sin(th)), v(std::sin(th), std::cos(th));
    QVector<QPointF> pts;
    auto add = [&](const QPointF &c, double hw) {
        const double ht = std::max(hw * 0.13, 0.15);
        pts << c + u * hw + v * ht << c + u * hw - v * ht << c - u * hw + v * ht << c - u * hw - v * ht;
    };
    add(a, wa);
    add(b, wb);
    // Konvexe Hülle (Andrew), feste Orientierung
    std::sort(pts.begin(), pts.end(), [](const QPointF &p, const QPointF &q) {
        return p.x() < q.x() || (p.x() == q.x() && p.y() < q.y());
    });
    auto cross = [](const QPointF &o, const QPointF &p, const QPointF &q) {
        return (p.x() - o.x()) * (q.y() - o.y()) - (p.y() - o.y()) * (q.x() - o.x());
    };
    QVector<QPointF> h(2 * pts.size());
    int k = 0;
    for (const auto &p : pts) {
        while (k >= 2 && cross(h[k - 2], h[k - 1], p) <= 1e-9)
            --k;
        h[k++] = p;
    }
    for (int i = pts.size() - 2, t = k + 1; i >= 0; --i) {
        while (k >= t && cross(h[k - 2], h[k - 1], pts[i]) <= 1e-9)
            --k;
        h[k++] = pts[i];
    }
    h.resize(std::max(k - 1, 1));
    return QPolygonF(h);
}

static QVector<double> dashLengths(LineDash d, double w)
{
    w = std::max(w, 0.6);
    switch (d) {
    case LineDash::Dashed:  return {w * 4, w * 3};
    case LineDash::Dotted:  return {0.01, w * 2.4};
    case LineDash::DashDot: return {w * 4, w * 2.4, 0.01, w * 2.4};
    default:                return {};
    }
}

static void strokeOps(const Item &it, DrawOps &ops)
{
    if (it.pts.isEmpty())
        return;
    DrawOp op;
    op.color = it.color;
    if (it.pen == PenKind::Fountain || it.pen == PenKind::Brush || it.pen == PenKind::Pencil) {
        op.kind = DrawOp::Fill;
        op.path = variableOutline(it.pts, it.pen, it.width);
        op.grain = it.pen == PenKind::Pencil;
    } else if (it.pen == PenKind::Calligraphy) {
        op.kind = DrawOp::Fill;
        op.path.setFillRule(Qt::WindingFill);
        const auto s = sampleStroke(it.pts, 1e9);
        for (int i = 0; i < std::max<int>(1, s.size() - 1); ++i) {
            const auto &a = s[i], &b = s[std::min<int>(i + 1, s.size() - 1)];
            op.path.addPolygon(nibHull(a.pos(), strokeRadius(it.pen, it.width, a.p), b.pos(),
                                       strokeRadius(it.pen, it.width, b.p), it.nibAngle));
            op.path.closeSubpath();
        }
    } else {
        const bool hl = it.pen == PenKind::Highlighter;
        if (it.pts.size() == 1) {
            op.kind = DrawOp::Fill;
            const double r = it.width / 2;
            if (hl)
                op.path.addRect(QRectF(it.pts[0].x - r / 2, it.pts[0].y - r, r, 2 * r));
            else
                op.path.addEllipse(it.pts[0].pos(), r, r);
        } else {
            op.kind = DrawOp::Stroke;
            op.width = it.width;
            op.cap = hl ? Qt::FlatCap : Qt::RoundCap;
            op.dash = dashLengths(it.dash, it.width);
            op.path.moveTo(it.pts[0].pos());
            auto pos = [&](int i) { return it.pts[i].pos(); };
            if (it.pts.size() == 2) {
                op.path.lineTo(pos(1));
            } else {
                for (int i = 0; i + 1 < it.pts.size(); ++i) {
                    const Bez s = segment(i, it.pts.size(), pos);
                    op.path.cubicTo(s.c1, s.c2, s.b);
                }
            }
        }
    }
    ops << op;
}

// ---------------------------------------------------------------- Formen

static void polyPath(QPainterPath &p, const QRectF &r, std::initializer_list<QPointF> rel)
{
    bool first = true;
    for (const QPointF &q : rel) {
        const QPointF pt(r.x() + q.x() * r.width(), r.y() + q.y() * r.height());
        first ? p.moveTo(pt) : p.lineTo(pt);
        first = false;
    }
    p.closeSubpath();
}

static void regularPath(QPainterPath &p, const QRectF &r, int n, double startDeg, double inner = 0)
{
    const int m = inner > 0 ? 2 * n : n;
    QVector<QPointF> v;
    for (int i = 0; i < m; ++i) {
        const double a = qDegreesToRadians(startDeg + 360.0 * i / m), k = (inner > 0 && i % 2) ? inner : 1;
        v << QPointF(std::cos(a) * k, std::sin(a) * k);
    }
    // auf das volle Rechteck strecken
    const QRectF b = QPolygonF(v).boundingRect();
    for (int i = 0; i < m; ++i) {
        const QPointF q(r.x() + (v[i].x() - b.x()) / b.width() * r.width(),
                        r.y() + (v[i].y() - b.y()) / b.height() * r.height());
        i ? p.lineTo(q) : p.moveTo(q);
    }
    p.closeSubpath();
}

static void arrowHead(DrawOps &ops, const QPointF &tip, const QPointF &dir, double w, const QColor &c)
{
    const double l = 4 + w * 3.2, h = l * 0.42;
    const QPointF u = unit(dir), n(-u.y(), u.x());
    DrawOp o;
    o.kind = DrawOp::Fill;
    o.color = c;
    o.path.moveTo(tip);
    o.path.lineTo(tip - u * l + n * h);
    o.path.lineTo(tip - u * l * 0.8);
    o.path.lineTo(tip - u * l - n * h);
    o.path.closeSubpath();
    ops << o;
}

static void shapeOps(const Item &it, DrawOps &ops)
{
    DrawOp o;
    o.kind = DrawOp::Stroke;
    o.color = it.color;
    o.width = it.width;
    o.dash = dashLengths(it.dash, it.width);

    if (isLineShape(it.shape)) {
        if (it.pts.size() < 2)
            return;
        QPointF a = it.pts[0].pos(), b = it.pts[1].pos();
        const QPointF d = unit(b - a);
        const double l = (4 + it.width * 3.2) * 0.75;
        DrawOps heads;
        QPointF la = a, lb = b;
        if (len(b - a) > 0.1) {
            if (it.shape != ShapeKind::Line) {
                arrowHead(heads, b, d, it.width, it.color);
                lb = b - d * std::min(l, len(b - a) * 0.5);
            }
            if (it.shape == ShapeKind::DoubleArrow) {
                arrowHead(heads, a, -d, it.width, it.color);
                la = a + d * std::min(l, len(b - a) * 0.5);
            }
        }
        o.path.moveTo(la);
        o.path.lineTo(lb);
        ops << o;
        ops += heads;
        return;
    }

    const QRectF r = it.rect;
    const double w = r.width(), h = r.height();
    QPainterPath p, open; // open: Linien ohne Füllung
    DrawOps extra;
    switch (it.shape) {
    case ShapeKind::Rect:          p.addRect(r); break;
    case ShapeKind::RoundRect:     { const double k = std::min(w, h) * 0.18; p.addRoundedRect(r, k, k); break; }
    case ShapeKind::Ellipse:       p.addEllipse(r); break;
    case ShapeKind::Triangle:      polyPath(p, r, {{0.5, 0}, {1, 1}, {0, 1}}); break;
    case ShapeKind::RightTriangle: polyPath(p, r, {{0, 0}, {1, 1}, {0, 1}}); break;
    case ShapeKind::Diamond:       polyPath(p, r, {{0.5, 0}, {1, 0.5}, {0.5, 1}, {0, 0.5}}); break;
    case ShapeKind::Parallelogram: polyPath(p, r, {{0.25, 0}, {1, 0}, {0.75, 1}, {0, 1}}); break;
    case ShapeKind::Trapezoid:     polyPath(p, r, {{0.22, 0}, {0.78, 0}, {1, 1}, {0, 1}}); break;
    case ShapeKind::Pentagon:      regularPath(p, r, 5, -90); break;
    case ShapeKind::Hexagon:       regularPath(p, r, 6, 0); break;
    case ShapeKind::Octagon:       regularPath(p, r, 8, 22.5); break;
    case ShapeKind::Star:          regularPath(p, r, 5, -90, 0.42); break;
    case ShapeKind::Cross:
        polyPath(p, r, {{0.33, 0}, {0.67, 0}, {0.67, 0.33}, {1, 0.33}, {1, 0.67}, {0.67, 0.67}, {0.67, 1},
                        {0.33, 1}, {0.33, 0.67}, {0, 0.67}, {0, 0.33}, {0.33, 0.33}});
        break;
    case ShapeKind::BlockArrow:
        polyPath(p, r, {{0, 0.27}, {0.6, 0.27}, {0.6, 0}, {1, 0.5}, {0.6, 1}, {0.6, 0.73}, {0, 0.73}});
        break;
    case ShapeKind::Bubble: {
        const double bh = h * 0.78, k = std::min(w, bh) * 0.22;
        const double x = r.x(), y = r.y();
        p.moveTo(x + k, y);
        p.lineTo(x + w - k, y);
        p.quadTo(x + w, y, x + w, y + k);
        p.lineTo(x + w, y + bh - k);
        p.quadTo(x + w, y + bh, x + w - k, y + bh);
        p.lineTo(x + w * 0.45, y + bh);
        p.lineTo(x + w * 0.2, y + h);
        p.lineTo(x + w * 0.25, y + bh);
        p.lineTo(x + k, y + bh);
        p.quadTo(x, y + bh, x, y + bh - k);
        p.lineTo(x, y + k);
        p.quadTo(x, y, x + k, y);
        p.closeSubpath();
        break;
    }
    case ShapeKind::Cloud: {
        auto P = [&](double a, double b) { return QPointF(r.x() + a * w, r.y() + b * h); };
        p.moveTo(P(0.2, 0.88));
        p.cubicTo(P(-0.04, 0.9), P(-0.06, 0.5), P(0.14, 0.46));
        p.cubicTo(P(0.1, 0.12), P(0.4, 0.06), P(0.46, 0.22));
        p.cubicTo(P(0.56, -0.1), P(0.88, 0.02), P(0.82, 0.32));
        p.cubicTo(P(1.05, 0.36), P(1.06, 0.84), P(0.8, 0.86));
        p.cubicTo(P(0.7, 1.04), P(0.54, 1.02), P(0.5, 0.92));
        p.cubicTo(P(0.42, 1.04), P(0.24, 1.02), P(0.2, 0.88));
        p.closeSubpath();
        break;
    }
    case ShapeKind::Cylinder: {
        const double e = std::min(h * 0.24, w * 0.5);
        p.moveTo(r.left(), r.top() + e / 2);
        p.arcTo(QRectF(r.x(), r.y(), w, e), 180, -180);
        p.lineTo(r.right(), r.bottom() - e / 2);
        p.arcTo(QRectF(r.x(), r.bottom() - e, w, e), 0, -180);
        p.closeSubpath();
        open.arcMoveTo(QRectF(r.x(), r.y(), w, e), 180);
        open.arcTo(QRectF(r.x(), r.y(), w, e), 180, 180);
        break;
    }
    case ShapeKind::Brace: {
        auto P = [&](double a, double b) { return QPointF(r.x() + a * w, r.y() + b * h); };
        open.moveTo(P(1, 0));
        open.cubicTo(P(0.35, 0), P(0.65, 0.46), P(0, 0.5));
        open.cubicTo(P(0.65, 0.54), P(0.35, 1), P(1, 1));
        break;
    }
    case ShapeKind::Axes: {
        const double inset = std::min(w, h) * 0.08;
        const QPointF o0(r.left() + inset, r.bottom() - inset);
        const double hl = (4 + it.width * 3.2) * 0.75;
        open.moveTo(QPointF(o0.x(), r.bottom()));
        open.lineTo(QPointF(o0.x(), r.top() + hl));
        open.moveTo(QPointF(r.left(), o0.y()));
        open.lineTo(QPointF(r.right() - hl, o0.y()));
        arrowHead(extra, QPointF(o0.x(), r.top()), {0, -1}, it.width, it.color);
        arrowHead(extra, QPointF(r.right(), o0.y()), {1, 0}, it.width, it.color);
        break;
    }
    default: p.addRect(r);
    }

    const QTransform t = it.boxTransform();
    if (it.fill.alpha() > 0 && !p.isEmpty()) {
        DrawOp f;
        f.kind = DrawOp::Fill;
        f.color = it.fill;
        f.path = t.map(p);
        f.path.setFillRule(Qt::WindingFill);
        ops << f;
    }
    if (it.width > 0) {
        if (!open.isEmpty())
            p.addPath(open);
        o.path = t.map(p);
        ops << o;
        for (DrawOp &e : extra) {
            e.path = t.map(e.path);
            ops << e;
        }
    }
}

// ---------------------------------------------------------------- Text

static double layoutText(const QString &text, const QString &family, double size, bool bold, bool italic,
                         double width, QPainterPath *path, TextAlign align = TextAlign::Left);

static QFont itemFont(const QString &family, bool bold, bool italic)
{
    sys::loadFonts();
    QFont f(family == QLatin1String("Serif")  ? QStringLiteral("Noto Serif")
            : family == QLatin1String("Mono") ? QStringLiteral("DejaVu Sans Mono")
                                              : QStringLiteral("Noto Sans"));
    f.setStyleHint(family == QLatin1String("Serif")  ? QFont::Serif
                   : family == QLatin1String("Mono") ? QFont::Monospace
                                                     : QFont::SansSerif);
    f.setPixelSize(100);
    f.setHintingPreference(QFont::PreferNoHinting);
    f.setBold(bold);
    f.setItalic(italic);
    return f;
}

// Setzt Text mit Umbruch; path in Seitenkoordinaten relativ zu (0,0). Gibt die Höhe zurück.
static double layoutText(const QString &text, const QString &family, double size, bool bold, bool italic,
                         double width, QPainterPath *path, TextAlign align)
{
    const double side = align == TextAlign::Center ? 0.5 : align == TextAlign::Right ? 1 : 0;
    const QFont f = itemFont(family, bold, italic);
    const double k = size / 100.0;
    double y = 0;
    QPainterPath raw;
    raw.setFillRule(Qt::WindingFill);
    const auto paras = text.split(QLatin1Char('\n'));
    for (const QString &para : paras) {
        QTextLayout tl(para.isEmpty() ? QStringLiteral(" ") : para, f);
        QTextOption opt;
        opt.setWrapMode(QTextOption::WrapAtWordBoundaryOrAnywhere);
        tl.setTextOption(opt);
        tl.beginLayout();
        for (;;) {
            QTextLine line = tl.createLine();
            if (!line.isValid())
                break;
            line.setLineWidth(std::max(width / k, 20.0));
            if (path && !para.isEmpty())
                raw.addText((width / k - line.naturalTextWidth()) * side, y + line.ascent(), f, para.mid(line.textStart(), line.textLength()));
            y += line.height();
        }
        tl.endLayout();
    }
    if (path)
        *path = QTransform::fromScale(k, k).map(raw);
    return y * k;
}

double textHeight(const QString &text, const QString &family, double size, bool bold, bool italic, double width)
{
    return layoutText(text, family, size, bold, italic, width, nullptr);
}

constexpr double kTextPad = 3;

bool holdsText(const Item &it)
{
    return it.type == ItemType::Shape && it.isBox() && it.shape != ShapeKind::Brace && it.shape != ShapeKind::Axes;
}

QRectF shapeTextRect(const Item &s)
{
    // Ränder links, oben, rechts, unten als Anteil des Kastens
    double l = 0, t = 0, r = 0, b = 0;
    switch (s.shape) {
    case ShapeKind::Ellipse: l = r = t = b = 0.146; break;
    case ShapeKind::Triangle: l = r = 0.25; t = 0.5; break;
    case ShapeKind::RightTriangle: t = 0.5; r = 0.5; break;
    case ShapeKind::Diamond: l = r = t = b = 0.25; break;
    case ShapeKind::Parallelogram: l = r = 0.22; break;
    case ShapeKind::Trapezoid: l = r = 0.18; break;
    case ShapeKind::Pentagon: l = r = 0.18; t = 0.3; b = 0.05; break;
    case ShapeKind::Hexagon: l = r = 0.2; t = b = 0.1; break;
    case ShapeKind::Octagon: l = r = t = b = 0.12; break;
    case ShapeKind::Star: l = r = t = b = 0.32; break;
    case ShapeKind::Cross: t = b = 0.33; break;
    case ShapeKind::BlockArrow: t = b = 0.27; r = 0.22; break;
    case ShapeKind::Bubble: b = 0.22; break;
    case ShapeKind::Cloud: l = r = 0.16; t = 0.26; b = 0.16; break;
    case ShapeKind::Cylinder: t = 0.24; b = 0.1; break;
    default: break;
    }
    const double w = s.rect.width(), h = s.rect.height(), pad = kTextPad + s.width / 2;
    QRectF q = s.rect.adjusted(l * w + pad, t * h + pad, -r * w - pad, -b * h - pad);
    if (q.width() < 12)
        q = QRectF(s.rect.center().x() - 6, q.y(), 12, q.height());
    if (q.height() < 4)
        q = QRectF(q.x(), s.rect.center().y() - 2, q.width(), 4);
    return q;
}

// Breite des längsten Worts bei Schriftgröße 1
static double longestWord(const Item &it)
{
    const QFont font = itemFont(it.family, it.bold, it.italic);
    const QFontMetricsF fm(font);
    double word = 0;
    for (const QString &w : it.text.simplified().split(QLatin1Char(' ')))
        word = std::max(word, fm.horizontalAdvance(w) / font.pixelSize());
    return word;
}

double shapeFontSize(const Item &it)
{
    if (it.text.trimmed().isEmpty())
        return it.fontSize;
    const QRectF room = shapeTextRect(it);
    const auto fits = [&](double size) { return textHeight(it.text, it.family, size, it.bold, it.italic, room.width()) <= room.height() + 0.5; };
    // Lieber etwas kleiner schreiben als mitten im Wort umbrechen. Nur sehr lange Wörter werden geteilt.
    const double word = longestWord(it);
    double hi = it.fontSize;
    if (word * hi > room.width())
        hi = std::max(room.width() / word * 0.99, it.fontSize / 2);
    if (fits(hi))
        return hi;
    double lo = 0.5;
    while (hi - lo > 0.05) {
        const double mid = (lo + hi) / 2;
        (fits(mid) ? lo : hi) = mid;
    }
    return lo;
}

// Kasten, in dessen Textfläche mindestens w × h passt. Die Oberkante bleibt, in die Breite wächst er nach beiden Seiten.
static QRectF roomFor(const Item &it, double w, double h)
{
    // Der Platz ist ein fester Anteil des Kastens, abzüglich Rand
    Item big = it;
    big.rect = QRectF(0, 0, 1000, 1000);
    const double pad = 2 * (kTextPad + it.width / 2);
    const QSizeF s = shapeTextRect(big).size();
    QRectF r = it.rect;
    r.setWidth(std::max(r.width(), (w + pad) / ((s.width() + pad) / 1000)));
    r.moveLeft(it.rect.center().x() - r.width() / 2);
    r.setHeight(std::max(r.height(), (h + pad) / ((s.height() + pad) / 1000)));
    return r;
}

// Der Text schrumpft in die Form hinein. Erst wenn er unlesbar klein würde, wächst sie in die Höhe.
ItemPtr withShapeText(Item it, const QString &text)
{
    it.text = text.trimmed().isEmpty() ? QString() : text;
    if (it.text.isEmpty())
        return finalize(std::move(it));
    const double least = std::min(it.fontSize, kLeastShapeFont);
    if (shapeFontSize(it) >= least)
        return finalize(std::move(it));
    return withRect(it, roomFor(it, 0, textHeight(it.text, it.family, least, it.bold, it.italic, shapeTextRect(it).width())));
}

ItemPtr withTextSize(Item it, double size, double maxWidth)
{
    it.fontSize = size;
    if (it.type == ItemType::Table)
        return withRowsFitted(std::move(it));
    if (it.text.trimmed().isEmpty())
        return finalize(std::move(it));
    const double word = longestWord(it) * 1.02;
    if (it.type == ItemType::Text) { // das längste Wort soll in eine Zeile passen, die Höhe folgt von selbst
        const double w = std::max(it.rect.width(), std::min(word * size + 2 * kTextPad, maxWidth > 0 ? maxWidth : 1e9));
        return withRect(it, QRectF(it.rect.topLeft(), QSizeF(w, it.rect.height())));
    }
    if (!holdsText(it) || shapeFontSize(it) > size - 0.06)
        return finalize(std::move(it));
    Item wide = it;
    wide.rect = roomFor(it, word * size, 0);
    if (maxWidth > 0 && wide.rect.width() > maxWidth) { // breiter als das Blatt geht nicht, dann bleibt die Schrift kleiner
        const QPointF c = wide.rect.center();
        wide.rect.setWidth(std::max(it.rect.width(), maxWidth));
        wide.rect.moveCenter(c);
        it.fontSize = wide.fontSize = std::max(shapeFontSize(it), std::min(size, shapeTextRect(wide).width() / word));
    }
    const double h = textHeight(it.text, it.family, it.fontSize, it.bold, it.italic, shapeTextRect(wide).width());
    return withRect(it, roomFor(wide, 0, h));
}

double nextTextSize(double now, int dir)
{
    static const double sizes[] = {5, 6, 7, 8, 9, 10, 11, 12, 14, 16, 18, 20, 22, 24, 28, 32, 36, 40, 48, 56, 64, 72, 80, 96};
    if (dir > 0) {
        for (double s : sizes)
            if (s > now + 0.3)
                return s;
        return std::max(now, 96.0);
    }
    for (int i = int(std::size(sizes)) - 1; i >= 0; --i)
        if (sizes[i] < now - 0.3)
            return sizes[i];
    return std::min(now, 5.0);
}

static void textOps(Item &it, DrawOps &ops)
{
    QPainterPath p;
    const double h = layoutText(it.text, it.family, it.fontSize, it.bold, it.italic,
                                it.rect.width() - 2 * kTextPad, &p, it.aligned()) + 2 * kTextPad;
    // Höhe folgt dem Text; obere linke Ecke bleibt auch bei Drehung stehen
    if (std::abs(h - it.rect.height()) > 0.01) {
        const QPointF before = it.boxTransform().map(it.rect.topLeft());
        it.rect.setHeight(h);
        const QPointF after = it.boxTransform().map(it.rect.topLeft());
        it.rect.translate(before - after);
    }
    const QTransform t = it.boxTransform();
    if (it.fill.alpha() > 0) {
        DrawOp f;
        f.color = it.fill;
        QPainterPath bg;
        bg.addRect(it.rect);
        f.path = t.map(bg);
        ops << f;
    }
    if (!p.isEmpty()) {
        DrawOp o;
        o.color = it.ink();
        o.path = t.map(p.translated(it.rect.topLeft() + QPointF(kTextPad, kTextPad)));
        o.path.setFillRule(Qt::WindingFill);
        ops << o;
    }
}

// ---------------------------------------------------------------- Tabelle

QRectF tableCellRect(const Item &t, int cell)
{
    const int nc = t.cols.size();
    if (nc == 0 || cell < 0 || cell >= nc * t.rows.size())
        return {};
    const int c = cell % nc, r = cell / nc;
    double x = 0, y = 0;
    for (int i = 0; i < c; ++i)
        x += t.cols[i];
    for (int i = 0; i < r; ++i)
        y += t.rows[i];
    return {t.rect.x() + x * t.rect.width(), t.rect.y() + y * t.rect.height(), t.cols[c] * t.rect.width(),
            t.rows[r] * t.rect.height()};
}

int tableCellAt(const Item &t, const QPointF &page)
{
    const QPointF p = t.boxTransform().inverted().map(page);
    for (int i = 0; i < t.cols.size() * t.rows.size(); ++i)
        if (tableCellRect(t, i).contains(p))
            return i;
    return -1;
}

ItemPtr withRowsFitted(Item it)
{
    const int nc = it.cols.size(), nr = it.rows.size();
    QVector<double> high;
    double sum = 0;
    for (int r = 0; r < nr; ++r) {
        double h = it.rows[r] * it.rect.height();
        for (int c = 0; c < nc; ++c)
            if (const QString t = it.cells.value(r * nc + c); !t.isEmpty())
                h = std::max(h, textHeight(t, it.family, it.fontSize, it.bold || (it.headerRow && r == 0), it.italic,
                                           it.cols[c] * it.rect.width() - 2 * kTextPad) + kTextPad);
        high << h;
        sum += h;
    }
    if (sum < it.rect.height() + 0.01)
        return finalize(std::move(it));
    for (int r = 0; r < nr; ++r)
        it.rows[r] = high[r] / sum;
    return withRect(it, QRectF(it.rect.topLeft(), QSizeF(it.rect.width(), sum)));
}

static void shapeTextOps(const Item &it, DrawOps &ops)
{
    if (it.text.isEmpty() || !holdsText(it))
        return;
    const QRectF r = shapeTextRect(it);
    QPainterPath p;
    const double h = layoutText(it.text, it.family, shapeFontSize(it), it.bold, it.italic, r.width(), &p, it.aligned());
    DrawOp txt;
    txt.color = it.ink();
    txt.path = it.boxTransform().map(p.translated(r.x(), it.textTop ? r.y() : r.center().y() - h / 2));
    txt.path.setFillRule(Qt::WindingFill);
    ops << txt;
}

static void tableOps(const Item &it, DrawOps &ops)
{
    const QTransform t = it.boxTransform();
    const int nc = it.cols.size(), nr = it.rows.size();
    if (!nc || !nr)
        return;
    if (it.fill.alpha() > 0) {
        DrawOp f;
        f.color = it.fill;
        QPainterPath bg;
        bg.addRect(it.rect);
        f.path = t.map(bg);
        ops << f;
    }
    if (it.headerRow) {
        DrawOp f;
        // helle Tönung der Linienfarbe, deckend berechnet
        const QColor c = it.color;
        auto mix = [](int v) { return 255 - (255 - v) * 14 / 100; };
        f.color = QColor(mix(c.red()), mix(c.green()), mix(c.blue()));
        QPainterPath bg;
        bg.addRect(QRectF(it.rect.topLeft(), QSizeF(it.rect.width(), it.rows[0] * it.rect.height())));
        f.path = t.map(bg);
        ops << f;
    }
    DrawOp g;
    g.kind = DrawOp::Stroke;
    g.color = it.color;
    g.width = it.width;
    g.dash = dashLengths(it.dash, it.width);
    QPainterPath grid;
    grid.addRect(it.rect);
    double x = it.rect.x(), y = it.rect.y();
    for (int c = 0; c + 1 < nc; ++c) {
        x += it.cols[c] * it.rect.width();
        grid.moveTo(x, it.rect.top());
        grid.lineTo(x, it.rect.bottom());
    }
    for (int r = 0; r + 1 < nr; ++r) {
        y += it.rows[r] * it.rect.height();
        grid.moveTo(it.rect.left(), y);
        grid.lineTo(it.rect.right(), y);
    }
    g.path = t.map(grid);
    if (it.width > 0)
        ops << g;

    DrawOp txt;
    txt.color = it.ink();
    txt.path.setFillRule(Qt::WindingFill);
    for (int i = 0; i < std::min<int>(it.cells.size(), nc * nr); ++i) {
        if (it.cells[i].isEmpty())
            continue;
        const QRectF c = tableCellRect(it, i);
        QPainterPath p;
        const double h = layoutText(it.cells[i], it.family, it.fontSize, it.bold || (it.headerRow && i < nc),
                                    it.italic, c.width() - 2 * kTextPad, &p, it.aligned());
        txt.path.addPath(p.translated(c.x() + kTextPad, c.y() + std::max(kTextPad / 2, (c.height() - h) / 2)));
    }
    if (!txt.path.isEmpty()) {
        txt.path = t.map(txt.path);
        txt.path.setFillRule(Qt::WindingFill);
        ops << txt;
    }
}

// ---------------------------------------------------------------- finalize

QTransform Item::boxTransform() const
{
    QTransform t;
    if (angle != 0) {
        const QPointF c = rect.center();
        t.translate(c.x(), c.y());
        t.rotate(angle);
        t.translate(-c.x(), -c.y());
    }
    return t;
}

QPolygonF Item::outlinePolygon() const
{
    if (isBox())
        return boxTransform().map(QPolygonF(rect));
    return QPolygonF(bounds);
}

static void imageOp(const Item &it, const QImage &img, DrawOps &ops)
{
    DrawOp o;
    o.kind = DrawOp::Image;
    o.image = img;
    if (it.type == ItemType::Image)
        o.src = it.crop;
    QTransform t;
    t.translate(it.rect.x(), it.rect.y());
    t.scale(it.rect.width(), it.rect.height());
    o.imageXf = t * it.boxTransform();
    ops << o;
}

ItemPtr finalize(Item it)
{
    if (!it.id)
        it.id = newItemId();
    if (it.isBox())
        it.rect = it.rect.normalized();
    it.ops.clear();
    switch (it.type) {
    case ItemType::Stroke: strokeOps(it, it.ops); break;
    case ItemType::Shape:  shapeOps(it, it.ops); shapeTextOps(it, it.ops); break;
    case ItemType::Table:  tableOps(it, it.ops); break;
    case ItemType::Text:   textOps(it, it.ops); break;
    case ItemType::Image:
        if (it.image.isNull() && !it.imageData.isEmpty())
            it.image = QImage::fromData(it.imageData);
        imageOp(it, it.image, it.ops);
        break;
    case ItemType::PdfClip: imageOp(it, it.image, it.ops); break; // image = Vorschau in Bildschirmauflösung
    case ItemType::TextMark: {
        DrawOp o;
        o.color = it.color;
        if (it.mark == MarkKind::Highlight) {
            o.path.setFillRule(Qt::WindingFill);
            for (const QRectF &q : it.quads)
                o.path.addRect(q);
        } else {
            o.kind = DrawOp::Stroke;
            o.cap = Qt::FlatCap;
            const double h = it.quads.isEmpty() ? 10 : it.quads[0].height();
            o.width = std::max(0.6, h * 0.07);
            for (const QRectF &q : it.quads) {
                const double y = it.mark == MarkKind::StrikeOut ? q.center().y() + q.height() * 0.06
                                                                : q.bottom() - q.height() * 0.08;
                o.path.moveTo(q.left(), y);
                if (it.mark == MarkKind::Squiggly) {
                    int s = 1;
                    for (double x = q.left() + 2; x < q.right(); x += 2, s = -s)
                        o.path.lineTo(x, y + s * 0.8);
                }
                o.path.lineTo(q.right(), y);
            }
        }
        it.ops << o;
        break;
    }
    }

    QRectF b;
    for (const DrawOp &o : it.ops) {
        QRectF r;
        if (o.kind == DrawOp::Image)
            r = o.imageXf.mapRect(QRectF(0, 0, 1, 1));
        else {
            r = o.path.controlPointRect();
            if (o.kind == DrawOp::Stroke) {
                const double m = o.width / 2 * 1.05 + 0.05;
                r.adjust(-m, -m, m, m);
            }
        }
        b = b.isNull() ? r : b.united(r);
    }
    if (b.isEmpty() && it.isBox())
        b = it.boxTransform().mapRect(it.rect);
    if (b.isEmpty() && !it.pts.isEmpty())
        b = QRectF(it.pts[0].pos() - QPointF(0.5, 0.5), QSizeF(1, 1));
    it.bounds = b;
    return std::make_shared<const Item>(std::move(it));
}

ItemPtr transformed(const Item &src, const QTransform &t)
{
    Item it = src;
    const double sx = std::hypot(t.m11(), t.m12()), sy = std::hypot(t.m21(), t.m22());
    const double det = t.m11() * t.m22() - t.m12() * t.m21();
    const double s = std::sqrt(std::max(std::abs(det), 1e-9));
    const double rot = qRadiansToDegrees(std::atan2(t.m12(), t.m11()));
    const bool scales = std::abs(sx - 1) > 1e-6 || std::abs(sy - 1) > 1e-6;
    if (!it.pts.isEmpty()) {
        for (StrokePoint &p : it.pts) {
            const QPointF q = t.map(p.pos());
            p.x = float(q.x());
            p.y = float(q.y());
        }
        if (scales && it.type == ItemType::Stroke)
            it.width = std::max(it.width * s, 0.05);
        it.nibAngle -= rot;
    }
    if (it.isBox()) {
        const QPointF c = t.map(it.rect.center());
        // Skalierung auf die eigenen (gedrehten) Achsen umrechnen
        const double a = qDegreesToRadians(it.angle);
        const double kx = len(t.map(QPointF(std::cos(a), std::sin(a))) - t.map(QPointF(0, 0)));
        const double ky = len(t.map(QPointF(-std::sin(a), std::cos(a))) - t.map(QPointF(0, 0)));
        const QSizeF sz(it.rect.width() * kx, it.rect.height() * ky);
        it.rect = QRectF(c.x() - sz.width() / 2, c.y() - sz.height() / 2, sz.width(), sz.height());
        it.angle = std::remainder(it.angle + rot, 360.0);
        if (scales && (it.type == ItemType::Text || it.type == ItemType::Table || (it.type == ItemType::Shape && !it.text.isEmpty())))
            it.fontSize = std::clamp(it.fontSize * s, 1.0, 800.0);
    }
    for (QRectF &q : it.quads)
        q = t.mapRect(q);
    return finalize(std::move(it));
}

ItemPtr withRect(const Item &src, const QRectF &rect)
{
    Item it = src;
    // Die Drehachse ist die Mitte; Verschiebung so ausgleichen, dass rect in den alten Achsen gilt
    const QTransform t = src.boxTransform();
    const QPointF c = t.map(rect.center());
    it.rect = QRectF(c.x() - rect.width() / 2, c.y() - rect.height() / 2, rect.width(), rect.height());
    return finalize(std::move(it));
}

// ---------------------------------------------------------------- Zeichnen

const QImage &grainTile()
{
    static const QImage tile = [] {
        constexpr int N = 64;
        QRandomGenerator rng(4711);
        QVector<double> n(N * N);
        for (double &v : n)
            v = rng.generateDouble();
        QImage img(N, N, QImage::Format_Alpha8);
        for (int y = 0; y < N; ++y)
            for (int x = 0; x < N; ++x) {
                double s = 0;
                for (int dy = -1; dy <= 1; ++dy)
                    for (int dx = -1; dx <= 1; ++dx)
                        s += n[((y + dy + N) % N) * N + (x + dx + N) % N] * (dx || dy ? 0.6 : 1.6);
                s /= 6.4;
                img.scanLine(y)[x] = uchar(s > 0.45 ? 255 : 0); // 1 Bit, damit es im PDF als Maske passt
            }
        return img;
    }();
    return tile;
}

void paintOps(QPainter &p, const DrawOps &ops, double opacity, bool multiply)
{
    p.save();
    if (multiply)
        p.setCompositionMode(QPainter::CompositionMode_Multiply);
    for (const DrawOp &o : ops) {
        p.setOpacity(opacity * o.color.alphaF());
        const QColor c = o.color.toRgb();
        const QColor solid(c.red(), c.green(), c.blue());
        if (o.kind == DrawOp::Fill) {
            if (o.grain) {
                static thread_local QHash<QRgb, QImage> tinted;
                QImage &im = tinted[solid.rgb()];
                if (im.isNull()) {
                    const QImage &g = grainTile();
                    im = QImage(g.size(), QImage::Format_ARGB32_Premultiplied);
                    for (int y = 0; y < g.height(); ++y)
                        for (int x = 0; x < g.width(); ++x)
                            im.setPixel(x, y, g.constScanLine(y)[x] ? solid.rgb() : 0);
                }
                QBrush b(im);
                b.setTransform(QTransform::fromScale(kGrainScale, kGrainScale) * o.imageXf);
                p.setRenderHint(QPainter::SmoothPixmapTransform);
                p.fillPath(o.path, b);
            } else {
                p.fillPath(o.path, solid);
            }
        } else if (o.kind == DrawOp::Stroke) {
            QPen pen(solid, o.width, Qt::SolidLine, o.cap, Qt::RoundJoin);
            if (!o.dash.isEmpty() && o.width > 0) {
                QList<qreal> d;
                for (double v : o.dash)
                    d << v / o.width;
                pen.setDashPattern(d);
                pen.setCapStyle(o.cap);
            }
            p.strokePath(o.path, pen);
        } else if (!o.image.isNull()) {
            p.save();
            p.setRenderHint(QPainter::SmoothPixmapTransform);
            const QTransform full = o.imageXf * p.transform();
            // Stark verkleinerte Bilder vorab sauber herunterrechnen
            const double tw = std::hypot(full.m11(), full.m12()), th = std::hypot(full.m21(), full.m22());
            QImage im = o.image;
            // Zugeschnitten: So groß wäre das ganze Bild
            const double iw = tw / o.src.width(), ih = th / o.src.height();
            if (tw > 1 && th > 1 && iw * 2 < im.width() && ih * 2 < im.height())
                im = im.scaled(qCeil(iw * 1.5), qCeil(ih * 1.5), Qt::IgnoreAspectRatio, Qt::SmoothTransformation);
            const QRectF part(o.src.x() * im.width(), o.src.y() * im.height(), o.src.width() * im.width(), o.src.height() * im.height());
            p.setTransform(QTransform::fromScale(1 / part.width(), 1 / part.height()) * full);
            if (o.src == QRectF(0, 0, 1, 1))
                p.drawImage(0, 0, im);
            else
                p.drawImage(QRectF(QPointF(0, 0), part.size()), im, part);
            p.restore();
        }
    }
    p.restore();
}

void paintItem(QPainter &p, const Item &it)
{
    if (it.type == ItemType::PdfClip && it.image.isNull()) {
        p.fillRect(it.bounds, QColor(0, 0, 0, 20));
        return;
    }
    paintOps(p, it.ops, it.opacity, it.multiply());
}

// ---------------------------------------------------------------- Treffer

bool Item::hit(const QPointF &p, double radius) const
{
    if (!bounds.adjusted(-radius, -radius, radius, radius).contains(p))
        return false;
    if (type == ItemType::Stroke || (type == ItemType::Shape && isLineShape(shape))) {
        if (pts.size() == 1)
            return len(p - pts[0].pos()) <= radius + width / 2;
        const auto s = type == ItemType::Stroke ? sampleStroke(pts, 4) : pts;
        for (int i = 0; i + 1 < s.size(); ++i)
            if (segDist(p, s[i].pos(), s[i + 1].pos()) <= radius + width / 2)
                return true;
        return false;
    }
    if (type == ItemType::Shape) {
        for (const DrawOp &o : ops) {
            if (o.kind == DrawOp::Fill && o.path.contains(p))
                return true;
            const auto polys = o.path.toSubpathPolygons();
            for (const QPolygonF &poly : polys)
                for (int i = 0; i + 1 < poly.size(); ++i)
                    if (segDist(p, poly[i], poly[i + 1]) <= radius + width / 2)
                        return true;
        }
        return false;
    }
    if (type == ItemType::TextMark) {
        for (const QRectF &q : quads)
            if (q.adjusted(-radius, -radius, radius, radius).contains(p))
                return true;
        return false;
    }
    return boxTransform().inverted().map(QPointF(p)).x() >= rect.left() - radius &&
           rect.adjusted(-radius, -radius, radius, radius).contains(boxTransform().inverted().map(p));
}

double Item::insideFraction(const QPainterPath &lasso) const
{
    if (!lasso.controlPointRect().intersects(bounds))
        return 0;
    QVector<QPointF> probe;
    if (type == ItemType::Stroke || (type == ItemType::Shape && isLineShape(shape))) {
        for (const StrokePoint &s : sampleStroke(pts, 3))
            probe << s.pos();
    } else {
        const QRectF r = isBox() ? rect : bounds;
        const QTransform t = boxTransform();
        for (int i = 0; i <= 4; ++i)
            for (int j = 0; j <= 4; ++j)
                probe << t.map(QPointF(r.x() + r.width() * i / 4, r.y() + r.height() * j / 4));
    }
    int in = 0;
    for (const QPointF &q : probe)
        in += lasso.contains(q);
    return probe.isEmpty() ? 0 : double(in) / probe.size();
}

QVector<ItemPtr> eraseFromStroke(const Item &st, const QPointF &a, const QPointF &b, double radius, bool &changed)
{
    changed = false;
    const auto s = sampleStroke(st.pts, 0.6);
    const double r = radius + st.width * 0.25;
    QVector<QVector<StrokePoint>> runs;
    QVector<StrokePoint> cur;
    for (int i = 0; i < s.size(); ++i) {
        const bool gone = segDist(s[i].pos(), a, b) <= r ||
                          (i > 0 && segSegDist(s[i - 1].pos(), s[i].pos(), a, b) <= r * 0.5);
        if (gone) {
            changed = true;
            if (!cur.isEmpty())
                runs << cur;
            cur.clear();
        } else {
            cur << s[i];
        }
    }
    if (!cur.isEmpty())
        runs << cur;
    QVector<ItemPtr> out;
    if (!changed)
        return out;
    for (const auto &run : runs) {
        if (run.size() < 2)
            continue;
        Item it = st;
        it.id = newItemId();
        it.pts = fitStroke(run, 0.05);
        out << finalize(std::move(it));
    }
    return out;
}

QVector<Item> cutStroke(const Item &st, const QPointF &a, const QPointF &b, double radius, bool &changed)
{
    changed = false;
    const int n = int(st.pts.size());
    // Quer zählt auch die Breite des Strichs, längs nur der Radierer: Stark vergrößert bliebe sonst ein viel zu großes Loch
    const double across = std::max(radius + st.width * 0.25, radius < st.width * 0.5 ? st.width * 0.5 : 0);
    if (n == 1) {
        changed = segDist(st.pts[0].pos(), a, b) <= across;
        return {};
    }
    const auto pos = [&](int i) { return st.pts[i].pos(); };
    const auto at = [&](double u) {
        const int i = std::clamp(int(u), 0, n - 2);
        const double t = u - i;
        const QPointF q = t <= 0 ? pos(i) : t >= 1 ? pos(i + 1) : segment(i, n, pos).at(t);
        return StrokePoint{float(q.x()), float(q.y()), float(st.pts[i].p + (st.pts[i + 1].p - st.pts[i].p) * t)};
    };
    // Nur in der Nähe des Radierers fein abtasten
    struct Probe {
        double u, along, away; // Stelle auf der Kurve, Weg bis dorthin, Abstand zum Radierer
        bool gone = false;
    };
    QVector<Probe> l;
    const QRectF area = QRectF(a, b).normalized().adjusted(-across - radius, -across - radius, across + radius, across + radius);
    const double step = std::clamp(radius / 8, 1e-9, 0.3);
    double along = 0;
    l << Probe{0, 0, segDist(pos(0), a, b)};
    for (int i = 0; i + 1 < n; ++i) {
        const Bez s = segment(i, n, pos);
        const double size = len(s.c1 - s.a) + len(s.c2 - s.c1) + len(s.b - s.c2);
        const QRectF box = QRectF(QPointF(std::min({s.a.x(), s.c1.x(), s.c2.x(), s.b.x()}), std::min({s.a.y(), s.c1.y(), s.c2.y(), s.b.y()})),
                                  QPointF(std::max({s.a.x(), s.c1.x(), s.c2.x(), s.b.x()}), std::max({s.a.y(), s.c1.y(), s.c2.y(), s.b.y()}))).adjusted(-1e-6, -1e-6, 1e-6, 1e-6);
        const int k = box.intersects(area) ? std::clamp(int(std::ceil(size / step)), 2, 6000) : 1;
        QPointF last = s.a;
        for (int j = 1; j <= k; ++j) {
            const QPointF q = j == k ? s.b : s.at(double(j) / k);
            along += k == 1 ? size : len(q - last);
            last = q;
            l << Probe{i + double(j) / k, along, segDist(q, a, b)};
        }
    }
    for (int j = 0; j < l.size(); ++j) {
        const double d = l[j].away;
        const bool nearest = d <= across && (j == 0 || d <= l[j - 1].away) && (j + 1 == l.size() || d <= l[j + 1].away);
        if (d > radius && !nearest)
            continue;
        changed = l[j].gone = true;
        if (!nearest)
            continue;
        for (int i = j - 1; i >= 0 && l[j].along - l[i].along <= radius; --i)
            l[i].gone = true;
        for (int i = j + 1; i < l.size() && l[i].along - l[j].along <= radius; ++i)
            l[i].gone = true;
    }
    QVector<Item> out;
    if (!changed)
        return out;
    const auto keep = [&](const Probe &from, const Probe &to) {
        if (to.along - from.along < step / 2)
            return;
        QVector<StrokePoint> p{at(from.u)};
        const int first = int(std::floor(from.u)) + 1, end = int(std::ceil(to.u)) - 1;
        const auto between = [&](double u, double v) { // angeschnittenes Stück: Zwischenpunkte halten die Kurve in ihrer Form
            for (double t : {0.25, 0.5, 0.75})
                p << at(u + (v - u) * t);
        };
        if (from.u != std::floor(from.u))
            between(from.u, std::min<double>(first, to.u));
        for (int i = first; i <= end; ++i)
            p << st.pts[i];
        if (to.u != std::floor(to.u) && end >= first)
            between(end, to.u);
        else if (to.u != std::floor(to.u) && from.u == std::floor(from.u))
            between(from.u, to.u);
        p << at(to.u);
        Item it = st;
        it.id = newItemId();
        it.pts.clear();
        for (const StrokePoint &q : std::as_const(p))
            if (it.pts.isEmpty() || !(q.x == it.pts.last().x && q.y == it.pts.last().y))
                it.pts << q;
        if (it.pts.size() > 1)
            out << it;
    };
    int from = -1;
    for (int j = 0; j < l.size(); ++j) {
        if (!l[j].gone && from < 0)
            from = j;
        if (l[j].gone && from >= 0) {
            keep(l[from], l[j - 1]);
            from = -1;
        }
    }
    if (from >= 0)
        keep(l[from], l.last());
    return out;
}

// ---------------------------------------------------------------- Formerkennung

ItemPtr recognizeShape(const Item &st)
{
    const auto s = sampleStroke(st.pts, 2);
    if (s.size() < 6)
        return nullptr;
    double L = 0;
    for (int i = 0; i + 1 < s.size(); ++i)
        L += len(s[i + 1].pos() - s[i].pos());
    if (L < 20)
        return nullptr;
    QPolygonF poly;
    for (const auto &p : s)
        poly << p.pos();
    const QPointF a = poly.first(), b = poly.last();

    Item out;
    out.type = ItemType::Shape;
    out.color = st.color;
    out.width = st.width;
    out.opacity = st.opacity;
    out.dash = st.dash;

    // Linie
    double dev = 0;
    for (const QPointF &p : poly)
        dev = std::max(dev, segDist(p, a, b));
    if (len(b - a) > 0.9 * L && dev < 0.07 * L) {
        QPointF e = b;
        const QPointF d = b - a;
        if (std::abs(d.y()) < 0.05 * std::abs(d.x()))
            e.setY(a.y());
        else if (std::abs(d.x()) < 0.05 * std::abs(d.y()))
            e.setX(a.x());
        out.shape = ShapeKind::Line;
        out.pts = {{float(a.x()), float(a.y()), 0.5f}, {float(e.x()), float(e.y()), 0.5f}};
        return finalize(out);
    }
    // Rest muss geschlossen sein
    if (len(b - a) > 0.18 * L)
        return nullptr;
    QRectF box = poly.boundingRect();
    if (box.width() < 8 || box.height() < 8)
        return nullptr;

    // Fläche entscheidet: Ellipse pi/4, Rechteck 1, Dreieck/Raute 1/2 der Box
    double area = 0;
    for (int i = 0; i < poly.size(); ++i) {
        const QPointF &p = poly[i], &q = poly[(i + 1) % poly.size()];
        area += p.x() * q.y() - q.x() * p.y();
    }
    const double fill = std::abs(area) / 2 / (box.width() * box.height());

    // mittlere Abweichung vom jeweiligen Ideal, relativ zur Größe
    const double scale = std::max(box.width(), box.height());
    auto meanDist = [&](const QPainterPath &ideal) {
        const QPolygonF q = ideal.toFillPolygon();
        double sum = 0;
        for (const QPointF &p : poly) {
            double d = 1e9;
            for (int i = 0; i + 1 < q.size(); ++i)
                d = std::min(d, segDist(p, q[i], q[i + 1]));
            sum += d;
        }
        return sum / poly.size() / scale;
    };
    auto snapSquare = [&] {
        if (std::abs(box.width() - box.height()) < 0.12 * scale) {
            const double m = (box.width() + box.height()) / 2;
            box = QRectF(box.center().x() - m / 2, box.center().y() - m / 2, m, m);
        }
    };
    struct Cand { ShapeKind k; double e; };
    QVector<Cand> c;
    QPainterPath p;
    p.addEllipse(box);
    c << Cand{ShapeKind::Ellipse, meanDist(p)};
    p = {};
    p.addRect(box);
    c << Cand{ShapeKind::Rect, meanDist(p)};
    p = {};
    polyPath(p, box, {{0.5, 0}, {1, 1}, {0, 1}});
    c << Cand{ShapeKind::Triangle, meanDist(p)};
    p = {};
    polyPath(p, box, {{0, 0}, {1, 1}, {0, 1}});
    c << Cand{ShapeKind::RightTriangle, meanDist(p)};
    p = {};
    polyPath(p, box, {{0.5, 0}, {1, 0.5}, {0.5, 1}, {0, 0.5}});
    c << Cand{ShapeKind::Diamond, meanDist(p)};
    std::sort(c.begin(), c.end(), [](const Cand &x, const Cand &y) { return x.e < y.e; });
    if (c[0].e > 0.045)
        return nullptr;
    if (c[0].k == ShapeKind::Rect && fill < 0.8)
        return nullptr;
    if (c[0].k == ShapeKind::Ellipse || c[0].k == ShapeKind::Rect)
        snapSquare();
    out.shape = c[0].k;
    out.rect = box;
    return finalize(out);
}

// ---------------------------------------------------------------- Serialisierung

namespace {
enum Key { KType = 0, KColor, KFill, KWidth, KOpacity, KDash, KPen, KPts, KNib, KShape, KRect, KAngle, KCols,
           KRows, KCells, KHeader, KText, KFamily, KFontSize, KBold, KItalic, KClipRect, KMark, KQuads, KId, KVer, KCrop,
           KAlign, KTextTop, KTextColor };

void putVar(QByteArray &b, qint64 v)
{
    quint64 z = (quint64(v) << 1) ^ quint64(v >> 63);
    while (z >= 0x80) {
        b.append(char(z | 0x80));
        z >>= 7;
    }
    b.append(char(z));
}

bool getVar(const QByteArray &b, int &i, qint64 &v)
{
    quint64 z = 0;
    for (int sh = 0; i < b.size() && sh < 64; sh += 7) {
        const uchar c = uchar(b[i++]);
        z |= quint64(c & 0x7f) << sh;
        if (!(c & 0x80)) {
            v = qint64(z >> 1) ^ -qint64(z & 1);
            return true;
        }
    }
    return false;
}

QByteArray packPts(const QVector<StrokePoint> &pts)
{
    QByteArray b;
    b.reserve(pts.size() * 5);
    qint64 px = 0, py = 0, pp = 0;
    for (const auto &p : pts) {
        const qint64 x = qRound64(p.x * 100.0), y = qRound64(p.y * 100.0), q = qRound64(p.p * 255.0);
        putVar(b, x - px);
        putVar(b, y - py);
        putVar(b, q - pp);
        px = x;
        py = y;
        pp = q;
    }
    return b;
}

QVector<StrokePoint> unpackPts(const QByteArray &b)
{
    QVector<StrokePoint> out;
    qint64 x = 0, y = 0, p = 0, d;
    for (int i = 0; i < b.size();) {
        if (!getVar(b, i, d)) break;
        x += d;
        if (!getVar(b, i, d)) break;
        y += d;
        if (!getVar(b, i, d)) break;
        p += d;
        out << StrokePoint{float(x / 100.0), float(y / 100.0), float(p / 255.0)};
    }
    return out;
}

QCborArray rectArr(const QRectF &r) { return {r.x(), r.y(), r.width(), r.height()}; }
QRectF arrRect(const QCborValue &v)
{
    const QCborArray a = v.toArray();
    return {a.at(0).toDouble(), a.at(1).toDouble(), a.at(2).toDouble(), a.at(3).toDouble()};
}
} // namespace

QCborMap Item::toCbor() const
{
    QCborMap m;
    m[KVer] = 1;
    m[KType] = int(type);
    m[KId] = qint64(id);
    m[KColor] = qint64(color.rgba());
    if (fill.alpha())
        m[KFill] = qint64(fill.rgba());
    m[KWidth] = width;
    if (opacity != 1)
        m[KOpacity] = opacity;
    if (dash != LineDash::Solid)
        m[KDash] = int(dash);
    if (!pts.isEmpty())
        m[KPts] = packPts(pts);
    if (type == ItemType::Stroke) {
        m[KPen] = int(pen);
        if (pen == PenKind::Calligraphy)
            m[KNib] = nibAngle;
    }
    if (type == ItemType::Shape)
        m[KShape] = int(shape);
    if (isBox()) {
        m[KRect] = rectArr(rect);
        if (angle != 0)
            m[KAngle] = angle;
    }
    if (type == ItemType::Table) {
        QCborArray c, r, t;
        for (double v : cols) c << v;
        for (double v : rows) r << v;
        for (const QString &s : cells) t << s;
        m[KCols] = c;
        m[KRows] = r;
        m[KCells] = t;
        m[KHeader] = headerRow;
    }
    const bool label = type == ItemType::Shape && !text.isEmpty();
    if (type == ItemType::Text || label)
        m[KText] = text;
    if (type == ItemType::Text || type == ItemType::Table || label) {
        m[KFamily] = family;
        m[KFontSize] = fontSize;
        if (bold) m[KBold] = true;
        if (italic) m[KItalic] = true;
        if (align != TextAlign::Auto) m[KAlign] = int(align);
        if (textTop) m[KTextTop] = true;
        if (textColor.isValid()) m[KTextColor] = qint64(textColor.rgba());
    }
    if (type == ItemType::PdfClip)
        m[KClipRect] = rectArr(clipRect);
    if (type == ItemType::Image && crop != QRectF(0, 0, 1, 1))
        m[KCrop] = rectArr(crop);
    if (type == ItemType::TextMark) {
        m[KMark] = int(mark);
        QCborArray q;
        for (const QRectF &r : quads)
            q << rectArr(r);
        m[KQuads] = q;
    }
    return m;
}

bool Item::fromCbor(const QCborMap &m, Item &it)
{
    if (m[KVer].toInteger() != 1)
        return false;
    const qint64 t = m[KType].toInteger(-1);
    if (t < 0 || t > int(ItemType::TextMark))
        return false;
    it.type = ItemType(t);
    it.id = quint64(m[KId].toInteger());
    it.color = QColor::fromRgba(QRgb(m[KColor].toInteger(0xff000000)));
    it.fill = QColor::fromRgba(QRgb(m[KFill].toInteger(0)));
    it.width = m[KWidth].toDouble(1.5);
    it.opacity = m[KOpacity].toDouble(1);
    it.dash = LineDash(std::clamp<qint64>(m[KDash].toInteger(0), 0, int(LineDash::Count) - 1));
    it.pts = unpackPts(m[KPts].toByteArray());
    it.pen = PenKind(std::clamp<qint64>(m[KPen].toInteger(0), 0, int(PenKind::Count) - 1));
    it.nibAngle = m[KNib].toDouble(40);
    it.shape = ShapeKind(std::clamp<qint64>(m[KShape].toInteger(int(ShapeKind::Rect)), 0, int(ShapeKind::Count) - 1));
    it.rect = arrRect(m[KRect]);
    it.angle = m[KAngle].toDouble(0);
    for (const auto &v : m[KCols].toArray()) it.cols << v.toDouble();
    for (const auto &v : m[KRows].toArray()) it.rows << v.toDouble();
    for (const auto &v : m[KCells].toArray()) it.cells << v.toString();
    it.headerRow = m[KHeader].toBool(true);
    it.text = m[KText].toString();
    it.family = m[KFamily].toString(QStringLiteral("Sans"));
    it.fontSize = m[KFontSize].toDouble(14);
    it.bold = m[KBold].toBool(false);
    it.italic = m[KItalic].toBool(false);
    it.align = TextAlign(std::clamp<qint64>(m[KAlign].toInteger(0), 0, int(TextAlign::Right)));
    it.textTop = m[KTextTop].toBool(false);
    if (m[KTextColor].isInteger())
        it.textColor = QColor::fromRgba(QRgb(m[KTextColor].toInteger()));
    it.clipRect = arrRect(m[KClipRect]);
    if (const QRectF c = arrRect(m[KCrop]) & QRectF(0, 0, 1, 1); c.width() > 1e-4 && c.height() > 1e-4)
        it.crop = c;
    it.mark = MarkKind(std::clamp<qint64>(m[KMark].toInteger(0), 0, 3));
    for (const auto &v : m[KQuads].toArray()) it.quads << arrRect(v);
    if (it.type == ItemType::Stroke && it.pts.isEmpty())
        return false;
    if (it.type == ItemType::Shape && isLineShape(it.shape) && it.pts.size() < 2)
        return false;
    if (it.type == ItemType::Table && (it.cols.isEmpty() || it.rows.isEmpty()))
        return false;
    return true;
}
