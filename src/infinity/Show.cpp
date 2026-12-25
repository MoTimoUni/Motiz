#include "Show.h"

#include <QCache>
#include <QPainter>
#include <QPainterPathStroker>
#include <algorithm>
#include <cmath>

namespace inf {

// ---------------------------------------------------------------- Umrechnen

// Von einem winzigen Strich sieht man nur den groben Verlauf
static void sketch(Item &it, double size)
{
    const int most = std::clamp(int(size * 1.6), 3, 14), n = int(it.pts.size());
    if (size > kSketch || n <= most || it.ops.size() != 1)
        return;
    QVector<StrokePoint> p;
    double w = 0;
    for (int i = 0; i < most; ++i)
        p << it.pts[i * (n - 1) / (most - 1)];
    for (const StrokePoint &q : std::as_const(p))
        w += 2 * strokeRadius(it.pen, it.width, q.p) / most;
    DrawOp o;
    o.kind = DrawOp::Stroke;
    o.color = it.color;
    if (it.pen == PenKind::Pencil)
        o.color.setAlphaF(o.color.alphaF() * 0.62f); // so viel lässt die Körnung stehen
    o.width = w;
    o.path.moveTo(p[0].pos());
    for (int i = 1; i < most; ++i)
        o.path.lineTo(p[i].pos());
    it.pts = p;
    it.ops = {o};
}

static Item mapped(const Item &o, const Sight &s, bool ops)
{
    Item it = o;
    if (!ops)
        it.ops.clear();
    for (StrokePoint &p : it.pts) {
        const QPointF q = s.at + p.pos() * s.k;
        p.x = float(q.x());
        p.y = float(q.y());
    }
    it.rect = QRectF(s.at + it.rect.topLeft() * s.k, it.rect.size() * s.k);
    for (QRectF &q : it.quads)
        q = QRectF(s.at + q.topLeft() * s.k, q.size() * s.k);
    it.bounds = QRectF(s.at + it.bounds.topLeft() * s.k, it.bounds.size() * s.k);
    it.width *= s.k;
    it.fontSize *= s.k;
    return it;
}

static void mapOps(Item &it, const DrawOps &from, const Sight &s)
{
    const QTransform t = s.transform();
    it.ops = from;
    for (DrawOp &o : it.ops) {
        o.path = t.map(o.path);
        o.width *= s.k;
        for (double &d : o.dash)
            d *= s.k;
        if (o.kind == DrawOp::Image)
            o.imageXf = o.imageXf * t;
        if (o.grain) {
            o.imageXf = t; // die Körnung wächst mit
            if (s.k * kGrainScale < 0.25) {
                o.grain = false;
                o.color.setAlphaF(o.color.alphaF() * 0.62f);
            }
        }
    }
}

// ---------------------------------------------------------------- Stark vergrößert: nur den sichtbaren Teil

namespace {
class Cutter {
public:
    Cutter(const Sight &s, double half) : m_s(s), m_half(half) {}

    // Umriss, auf die Seite zugeschnitten. Kurven werden immer an denselben Stellen geteilt, damit ihre Kante in jeder
    // Vergrößerung genau an derselben Stelle liegt. Sonst rutschten kleine Zeichnungen auf ihr hin und her.
    QPainterPath fill(const QPainterPath &p)
    {
        QPainterPath out;
        out.setFillRule(p.fillRule());
        m_reach = m_half;
        QPointF at;
        const auto done = [&] {
            const QPolygonF q = clipped(m_poly);
            if (q.size() > 2) {
                out.addPolygon(q);
                out.closeSubpath();
            }
            m_poly.clear();
        };
        for (int i = 0; i < p.elementCount(); ++i) {
            const QPainterPath::Element e = p.elementAt(i);
            if (e.isMoveTo()) {
                done();
                at = e;
                m_poly << m_s.map(at);
            } else if (e.isLineTo()) {
                line(at, e, 0);
                at = e;
            } else if (e.isCurveTo()) {
                const QPointF b = p.elementAt(i + 1), c = p.elementAt(i + 2);
                curve(at, e, b, c, 0);
                at = c;
                i += 2;
            }
        }
        done();
        return out;
    }

    // Kommt die Linie der Seite näher als reach?
    bool near(const QPainterPath &p, double reach)
    {
        m_reach = m_half + reach;
        QPointF at;
        for (int i = 0; i < p.elementCount(); ++i) {
            const QPainterPath::Element e = p.elementAt(i);
            const bool curved = e.isCurveTo();
            const QPointF b = curved ? QPointF(p.elementAt(i + 1)) : at, c = curved ? QPointF(p.elementAt(i + 2)) : QPointF(e);
            if (!e.isMoveTo() || i + 1 >= p.elementCount() || p.elementAt(i + 1).isMoveTo())
                if (touches(at, e, b, c, 0, curved))
                    return true;
            at = c;
            i += curved ? 2 : 0;
        }
        return false;
    }

private:
    bool outside(std::initializer_list<QPointF> l) const
    {
        const auto all = [&](auto f) { return std::all_of(l.begin(), l.end(), f); };
        return all([&](const QPointF &p) { return p.x() < -m_reach; }) || all([&](const QPointF &p) { return p.x() > m_reach; }) ||
               all([&](const QPointF &p) { return p.y() < -m_reach; }) || all([&](const QPointF &p) { return p.y() > m_reach; });
    }
    static double length(const QPointF &p) { return std::hypot(p.x(), p.y()); }

    void line(const QPointF &a, const QPointF &b, int depth)
    {
        const QPointF q = m_s.map(a), r = m_s.map(b), m = (a + b) / 2;
        if (depth > 60 || outside({q, r}) || length(r - q) < 64 * m_half || m == a || m == b) {
            m_poly << r;
            return;
        }
        line(a, m, depth + 1);
        line(m, b, depth + 1);
    }

    void curve(const QPointF &a, const QPointF &b, const QPointF &c, const QPointF &d, int depth)
    {
        const QPointF p0 = m_s.map(a), p1 = m_s.map(b), p2 = m_s.map(c), p3 = m_s.map(d);
        if (outside({p0, p1, p2, p3})) {
            m_poly << p3;
            return;
        }
        const double flat = std::max(length(p1 - (p0 * 2 + p3) / 3), length(p2 - (p0 + p3 * 2) / 3));
        if (flat < 0.12)
            return line(a, d, depth);
        const QPointF ab = (a + b) / 2, bc = (b + c) / 2, cd = (c + d) / 2, x = (ab + bc) / 2, y = (bc + cd) / 2, m = (x + y) / 2;
        if (depth > 60 || (m == a && m == d))
            return line(a, d, depth);
        curve(a, ab, x, m, depth + 1);
        curve(m, y, cd, d, depth + 1);
    }

    bool touches(const QPointF &a, const QPointF &b, const QPointF &c, const QPointF &d, int depth, bool curved) const
    {
        const QPointF p0 = m_s.map(a), p1 = m_s.map(b), p2 = m_s.map(c), p3 = m_s.map(d);
        if (curved ? outside({p0, p1, p2, p3}) : outside({p0, p3}))
            return false;
        const auto in = [&](const QPointF &p) { return std::abs(p.x()) <= m_reach && std::abs(p.y()) <= m_reach; };
        if (in(p0) || in(p3) || depth > 60 || length(p3 - p0) < m_reach / 8)
            return true;
        if (!curved) {
            const QPointF m = (a + d) / 2;
            return m != a && m != d && (touches(a, m, m, m, depth + 1, false) || touches(m, d, d, d, depth + 1, false));
        }
        const QPointF ab = (a + b) / 2, bc = (b + c) / 2, cd = (c + d) / 2, x = (ab + bc) / 2, y = (bc + cd) / 2, m = (x + y) / 2;
        return touches(a, ab, x, m, depth + 1, true) || touches(m, y, cd, d, depth + 1, true);
    }

    // Sutherland und Hodgman: nacheinander an den vier Kanten abschneiden
    QPolygonF clipped(const QPolygonF &p) const
    {
        QPolygonF q = p;
        const double h = m_half;
        for (int side = 0; side < 4 && !q.isEmpty(); ++side) {
            const auto d = [&](const QPointF &a) { return side == 0 ? a.x() + h : side == 1 ? h - a.x() : side == 2 ? a.y() + h : h - a.y(); };
            QPolygonF out;
            for (int i = 0; i < q.size(); ++i) {
                const QPointF a = q[i], b = q[(i + 1) % q.size()];
                const double da = d(a), db = d(b);
                if (da >= 0)
                    out << a;
                if ((da >= 0) != (db >= 0)) {
                    QPointF c = a + (b - a) * (da / (da - db));
                    side == 0 ? c.setX(-h) : side == 1 ? c.setX(h) : side == 2 ? c.setY(-h) : c.setY(h);
                    out << c;
                }
            }
            q = out;
        }
        return q;
    }

    const Sight &m_s;
    double m_half, m_reach = 0;
    QPolygonF m_poly;
};

// Umriss einer Linie im Bezugssystem des Objekts, fein genug für jede Vergrößerung. Kostet etwas, wird aber oft gebraucht.
QPainterPath outline(const ItemPtr &it, int op)
{
    struct Known {
        ItemPtr item; // hält die Adresse gültig, sie ist der Schlüssel
        QPainterPath path;
    };
    static QMutex lock;
    static QCache<QPair<const Item *, int>, Known> cache(400);
    const DrawOp &o = it->ops[op];
    const QPair<const Item *, int> key(it.get(), op);
    {
        QMutexLocker l(&lock);
        if (const Known *k = cache.object(key))
            return k->path;
    }
    QPainterPathStroker s(QPen(Qt::black, o.width, Qt::SolidLine, o.cap, Qt::RoundJoin));
    if (!o.dash.isEmpty() && o.width > 0) {
        QList<qreal> d;
        for (double v : o.dash)
            d << v / o.width;
        s.setDashPattern(d);
    }
    s.setCurveThreshold(0.0002);
    QPainterPath p = s.createStroke(o.path);
    p.setFillRule(Qt::WindingFill);
    QMutexLocker l(&lock);
    cache.insert(key, new Known{it, p});
    return p;
}
} // namespace

static void cut(Item &out, const ItemPtr &item, const Sight &s, double half)
{
    const Item &it = *item;
    Cutter c(s, half);
    for (int i = 0; i < it.ops.size(); ++i) {
        const DrawOp &o = it.ops[i];
        DrawOp n = o;
        n.dash.clear();
        if (o.kind == DrawOp::Image) {
            // Den sichtbaren Teil des Bildes suchen
            const QTransform inv = o.imageXf.inverted();
            const double h = half / s.k;
            const QRectF part = inv.mapRect(QRectF(s.zero + s.rest - QPointF(h, h), QSizeF(2 * h, 2 * h))) & QRectF(0, 0, 1, 1);
            if (part.isEmpty() || o.image.isNull())
                continue;
            const auto at = [&](double x, double y) { return s.map(o.imageXf.map(QPointF(x, y))); };
            const QPointF a = at(part.left(), part.top()), b = at(part.right(), part.top()), d = at(part.left(), part.bottom());
            n.imageXf = QTransform(b.x() - a.x(), b.y() - a.y(), d.x() - a.x(), d.y() - a.y(), a.x(), a.y());
            n.src = QRectF(o.src.x() + part.x() * o.src.width(), o.src.y() + part.y() * o.src.height(), part.width() * o.src.width(), part.height() * o.src.height());
            // Nur die nötigen Bildpunkte behalten: Mit winzigen Anteilen eines großen Bildes rechnet QPainter zu grob
            const QRectF px(n.src.x() * o.image.width(), n.src.y() * o.image.height(), n.src.width() * o.image.width(), n.src.height() * o.image.height());
            const QRect keep = px.toAlignedRect().adjusted(-1, -1, 1, 1) & o.image.rect();
            if (keep.isEmpty())
                continue;
            if (px.width() < 0.05 || px.height() < 0.05) { // mitten in einem Bildpunkt
                n.kind = DrawOp::Fill;
                n.color = o.image.pixelColor(std::clamp(int(px.center().x()), 0, o.image.width() - 1), std::clamp(int(px.center().y()), 0, o.image.height() - 1));
                n.image = {};
                n.path.addPolygon(QPolygonF{a, b, b + d - a, d});
                n.path.closeSubpath();
            } else {
                n.image = o.image.copy(keep);
                n.src = QRectF((px.x() - keep.x()) / keep.width(), (px.y() - keep.y()) / keep.height(), px.width() / keep.width(), px.height() / keep.height());
            }
            out.ops << n;
            continue;
        }
        if (o.kind == DrawOp::Stroke) {
            if (!c.near(o.path, o.width * s.k))
                continue;
            n.kind = DrawOp::Fill;
            n.path = c.fill(outline(item, i));
        } else {
            n.path = c.fill(o.path);
            if (o.grain)
                n.imageXf = s.transform();
        }
        if (!n.path.isEmpty())
            out.ops << n;
    }
}

// ---------------------------------------------------------------- Objekte und Päckchen

ItemPtr asItem(const Thing &t, const Sight &s)
{
    Item it = mapped(*t.item, s, false);
    mapOps(it, t.item->ops, s);
    if (it.type == ItemType::Stroke)
        sketch(it, std::max(it.bounds.width(), it.bounds.height()));
    return std::make_shared<const Item>(std::move(it));
}

ItemPtr show(const Thing &t, const Sight &s, double half, Endless::Speck *speck)
{
    const QRectF &b = t.item->bounds;
    const double size = t.size() * s.k;
    if (!(size >= kDust))
        return nullptr;
    // In den Koordinaten des Objekts vergleichen, dort bleiben die Zahlen auch bei riesigen Unterschieden handlich
    const QPointF c = s.zero + s.rest;
    const double h = half / s.k;
    if (!(b.right() >= c.x() - h && b.left() <= c.x() + h && b.bottom() >= c.y() - h && b.top() <= c.y() + h))
        return nullptr;
    if (size < kSpeck) {
        if (speck) {
            const QPointF p = s.at + b.topLeft() * s.k;
            *speck = {float(p.x()), float(p.y()), float(b.width() * s.k), float(b.height() * s.k), t.tint, 0};
        }
        return nullptr;
    }
    if (s.k == 1 && s.at.isNull())
        return t.item;
    if (size < kCut)
        return asItem(t, s);
    Item it = mapped(*t.item, s, false);
    cut(it, t.item, s, half);
    if (it.ops.isEmpty())
        return nullptr;
    if (size > kFixed) {
        it.fixed = true;
        it.pts.clear();
        QRectF seen;
        for (const DrawOp &o : std::as_const(it.ops))
            seen |= o.kind == DrawOp::Image ? o.imageXf.mapRect(QRectF(0, 0, 1, 1)) : o.path.controlPointRect();
        it.bounds = it.rect = seen;
    }
    return std::make_shared<const Item>(std::move(it));
}

Shown show(const Chunk &c, const Frame &window, double half, const QHash<quint64, ItemPtr> &known, const QSet<quint64> &hold)
{
    Shown out;
    const Sight all = sight(*c.things.first().frame, window);
    const QRectF b(all.at + c.box.topLeft() * all.k, c.box.size() * all.k);
    if (b.left() > half || b.right() < -half || b.top() > half || b.bottom() < -half)
        return out;
    if (const double size = std::max(b.width(), b.height()); size < kSpeck && known.isEmpty() && hold.isEmpty()) {
        const double area = std::max(1e-300, c.box.width() * c.box.height());
        if (size >= kDust)
            out.specks << Endless::Speck{float(b.x()), float(b.y()), float(b.width()), float(b.height()),
                                         qRgba(qRed(c.tint), qGreen(c.tint), qBlue(c.tint), qRound(255 * std::min(1.0, c.ink / area))), 0};
        return out;
    }
    QHash<const Frame *, Sight> seen;
    const Frame *last = nullptr;
    Sight s;
    for (const Thing &t : c.things) {
        if (const ItemPtr p = known.isEmpty() ? nullptr : known.value(t.id)) {
            out.items << p;
            continue;
        }
        if (t.frame.get() != last) {
            last = t.frame.get();
            auto it = seen.find(last);
            if (it == seen.end())
                it = seen.insert(last, last == &window ? Sight{} : sight(*last, window));
            s = *it;
        }
        Endless::Speck speck{};
        if (const ItemPtr p = show(t, s, half, &speck)) {
            out.items << p;
        } else if (hold.contains(t.id) && t.size() * s.k < kSpeck) {
            out.items << asItem(t, s);
        } else if (qAlpha(speck.color)) {
            speck.before = int(out.items.size());
            out.specks << speck;
        }
    }
    return out;
}

Shown show(const World &w, const Frame &window, double half)
{
    Shown all;
    for (const ChunkPtr &c : w.chunks) {
        Shown s = show(*c, window, half);
        for (Endless::Speck &k : s.specks)
            k.before += int(all.items.size());
        all.items += s.items;
        all.specks += s.specks;
    }
    return all;
}

void paint(QPainter &p, const Shown &s)
{
    qsizetype k = 0;
    const auto specks = [&](qsizetype upTo) {
        for (; k < s.specks.size() && s.specks[k].before <= upTo; ++k)
            p.fillRect(QRectF(s.specks[k].x, s.specks[k].y, s.specks[k].w, s.specks[k].h), QColor::fromRgba(s.specks[k].color));
    };
    for (qsizetype i = 0; i < s.items.size(); ++i) {
        specks(i);
        paintItem(p, *s.items[i]);
    }
    specks(s.items.size());
}

Overview overview(const World &w)
{
    Overview o;
    o.size = {842, 595};
    Frame f;
    QRectF box;
    if (!w.extent(f, box))
        return o;
    constexpr double kLong = 842, kShort = 300, kEdge = 24;
    const double a = std::max(box.width(), 1e-9), b = std::max(box.height(), 1e-9);
    o.size = a >= b ? QSizeF(kLong, std::clamp(kLong * b / a, kShort, kLong)) : QSizeF(std::clamp(kLong * a / b, kShort, kLong), kLong);
    const double s = std::max(a / (o.size.width() - 2 * kEdge), b / (o.size.height() - 2 * kEdge));
    o.frame = f.at(box.center()).scaled(s);
    o.shown = show(w, o.frame, kLong / 2);
    qsizetype parts = o.shown.specks.size();
    for (const ItemPtr &i : std::as_const(o.shown.items))
        for (const DrawOp &d : i->ops)
            parts += d.path.elementCount();
    o.heavy = o.shown.items.size() > 6000 || parts > 250000;
    return o;
}

PagePtr overviewPage(const World &w)
{
    const Overview o = overview(w);
    PageState p;
    p.id = newPageId();
    p.blank = true;
    p.tpl.paper = w.paper.paper;
    p.size = o.size / 2; // der Ursprung liegt in der Mitte
    p.ext.l = p.size.width();
    p.ext.t = p.size.height();
    p.items = o.shown.items;
    auto e = std::make_shared<Endless>();
    e->specks = o.shown.specks;
    for (const ItemPtr &i : std::as_const(p.items))
        e->boxes << Endless::Box{float(i->bounds.left()), float(i->bounds.top()), float(i->bounds.right()), float(i->bounds.bottom())};
    p.endless = e;
    return std::make_shared<const PageState>(std::move(p));
}

} // namespace inf
