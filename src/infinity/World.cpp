#include "World.h"

#include <algorithm>
#include <cmath>

namespace inf {

constexpr int kChunk = 256;

// ---------------------------------------------------------------- Bezugssysteme

void Frame::trim()
{
    int e = 0;
    unit = std::frexp(unit, &e) * 2;
    exp += e - 1;
    x = x.rounded(exp - 44);
    y = y.rounded(exp - 44);
}

Frame Frame::scaled(double by) const
{
    Frame f = *this;
    f.unit *= by;
    f.trim();
    return f;
}

Frame Frame::at(const QPointF &p) const
{
    Frame f = *this;
    f.x = x + Big(p.x()).times(unit).shifted(exp);
    f.y = y + Big(p.y()).times(unit).shifted(exp);
    f.trim();
    return f;
}

Sight sight(const Frame &a, const Frame &b)
{
    if (&a == &b)
        return {};
    Sight s;
    s.k = std::ldexp(a.unit / b.unit, a.exp - b.exp);
    const auto axis = [&](const Big &from, const Big &to, qreal &at, qreal &zero, qreal &rest) {
        const Big d = to - from;
        at = -d.value(-b.exp) / b.unit;
        zero = d.value(-a.exp) / a.unit;
        rest = std::isfinite(zero) ? (d - Big(zero).times(a.unit).shifted(a.exp)).value(-a.exp) / a.unit : 0;
    };
    axis(a.x, b.x, s.at.rx(), s.zero.rx(), s.rest.rx());
    axis(a.y, b.y, s.at.ry(), s.zero.ry(), s.rest.ry());
    return s;
}

// ---------------------------------------------------------------- Objekte

QVector<StrokePoint> settled(QVector<StrokePoint> pts, int fine)
{
    const double q = std::ldexp(1.0, fine);
    for (StrokePoint &p : pts)
        p = {float(std::round(p.x * q) / q), float(std::round(p.y * q) / q), float(qRound(p.p * 255.0) / 255.0)};
    return pts;
}

static QRgb mix(const QImage &img)
{
    if (img.isNull())
        return qRgba(128, 128, 128, 40);
    const QImage s = img.scaled(8, 8, Qt::IgnoreAspectRatio, Qt::FastTransformation).convertToFormat(QImage::Format_ARGB32);
    int r = 0, g = 0, b = 0, a = 0;
    for (int y = 0; y < s.height(); ++y)
        for (int x = 0; x < s.width(); ++x) {
            const QRgb c = s.pixel(x, y);
            r += qRed(c);
            g += qGreen(c);
            b += qBlue(c);
            a += qAlpha(c);
        }
    const int n = std::max(1, s.width() * s.height());
    return qRgba(r / n, g / n, b / n, a / n);
}

static QRgb tintOf(const Item &it)
{
    const double area = std::max(1e-9, it.bounds.width() * it.bounds.height());
    const auto shade = [&](const QColor &c, double cover) {
        return qRgba(c.red(), c.green(), c.blue(), qRound(255 * std::clamp(c.alphaF() * it.opacity * cover, 0.0, 1.0)));
    };
    if (it.type == ItemType::Image || it.type == ItemType::PdfClip) {
        const QRgb c = mix(it.image);
        return qRgba(qRed(c), qGreen(c), qBlue(c), qRound(qAlpha(c) * it.opacity));
    }
    if (it.fill.alpha() > 100)
        return shade(it.fill, 1);
    double len = 0;
    if (it.pts.size() > 1)
        for (int i = 1; i < it.pts.size(); ++i)
            len += std::hypot(it.pts[i].x - it.pts[i - 1].x, it.pts[i].y - it.pts[i - 1].y);
    else if (it.type == ItemType::Text)
        return shade(it.ink(), 0.22);
    else
        len = 2 * (it.bounds.width() + it.bounds.height());
    return shade(it.color, it.pts.size() == 1 ? 1 : len * it.width / area);
}

Thing thing(const ItemPtr &item, const FramePtr &frame)
{
    ItemPtr it = item;
    if (!it->pts.isEmpty()) {
        const QVector<StrokePoint> p = settled(it->pts);
        if (p != it->pts) {
            Item c = *it;
            c.pts = p;
            it = finalize(std::move(c));
        }
    }
    return {it, frame, it->id, tintOf(*it)};
}

// ---------------------------------------------------------------- Päckchen

static ChunkPtr chunk(QVector<Thing> things)
{
    auto c = std::make_shared<Chunk>();
    c->things = std::move(things);
    QHash<const Frame *, Sight> seen;
    const Frame &base = *c->things.first().frame;
    double r = 0, g = 0, b = 0, sum = 0;
    QRectF box;
    for (const Thing &t : std::as_const(c->things)) {
        auto s = seen.find(t.frame.get());
        if (s == seen.end())
            s = seen.insert(t.frame.get(), sight(*t.frame, base));
        const QRectF &i = t.item->bounds;
        const QRectF q(s->at + i.topLeft() * s->k, i.size() * s->k);
        // Von Hand vereinigt: QRectF verschluckt leere Rechtecke, und hier dürfen auch unendlich große vorkommen
        box = box.isNull() ? q : QRectF(QPointF(std::min(box.left(), q.left()), std::min(box.top(), q.top())),
                                        QPointF(std::max(box.right(), q.right()), std::max(box.bottom(), q.bottom())));
        const double w = std::max(1e-300, q.width() * q.height()) * qAlpha(t.tint) / 255;
        r += w * qRed(t.tint);
        g += w * qGreen(t.tint);
        b += w * qBlue(t.tint);
        sum += w;
    }
    c->box = box;
    c->ink = sum;
    if (sum > 0 && std::isfinite(sum))
        c->tint = qRgb(int(r / sum), int(g / sum), int(b / sum));
    return c;
}

static void addChunks(QVector<ChunkPtr> &out, QVector<Thing> things)
{
    if (things.isEmpty())
        return;
    // Kleine Reste mit dem Vorgänger zusammenlegen, sonst zerfällt nach vielem Radieren alles in Krümel
    if (!out.isEmpty() && out.last()->things.size() + things.size() <= kChunk / 2)
        things = out.takeLast()->things + things;
    if (things.size() <= 2 * kChunk) {
        out << chunk(std::move(things));
        return;
    }
    for (qsizetype i = 0; i < things.size(); i += kChunk)
        out << chunk(things.mid(i, kChunk));
}

qsizetype World::count() const
{
    qsizetype n = 0;
    for (const ChunkPtr &c : chunks)
        n += c->things.size();
    return n;
}

World World::appended(const QVector<Thing> &things) const
{
    World w = *this;
    if (things.isEmpty())
        return w;
    if (!w.chunks.isEmpty() && w.chunks.last()->things.size() + things.size() <= kChunk)
        w.chunks.last() = chunk(w.chunks.last()->things + things);
    else
        addChunks(w.chunks, things);
    return w;
}

World World::edited(const QHash<quint64, QVector<Thing>> &replace, const QHash<quint64, QVector<Thing>> &before, QVector<ChunkPtr> *touched) const
{
    World w = *this;
    w.chunks.clear();
    for (const ChunkPtr &c : chunks) {
        const bool hit = std::any_of(c->things.begin(), c->things.end(), [&](const Thing &t) { return replace.contains(t.id) || (!before.isEmpty() && before.contains(t.id)); });
        if (!hit) {
            w.chunks << c;
            continue;
        }
        if (touched)
            *touched << c;
        QVector<Thing> l;
        for (const Thing &t : c->things) {
            if (const auto b = before.constFind(t.id); b != before.cend())
                l += *b;
            if (const auto r = replace.constFind(t.id); r != replace.cend())
                l += *r;
            else
                l << t;
        }
        addChunks(w.chunks, std::move(l));
    }
    return w;
}

World World::raised(const QSet<quint64> &ids, bool front) const
{
    QVector<Thing> moved;
    QHash<quint64, QVector<Thing>> gone;
    for (const ChunkPtr &c : chunks)
        for (const Thing &t : c->things)
            if (ids.contains(t.id)) {
                moved << t;
                gone.insert(t.id, {});
            }
    World w = edited(gone);
    if (front)
        return w.appended(moved);
    const QVector<ChunkPtr> rest = w.chunks;
    w.chunks.clear();
    addChunks(w.chunks, moved);
    w.chunks += rest;
    return w;
}

QHash<quint64, Thing> World::find(const QSet<quint64> &ids) const
{
    QHash<quint64, Thing> out;
    for (auto c = chunks.crbegin(); c != chunks.crend() && out.size() < ids.size(); ++c)
        for (const Thing &t : (*c)->things)
            if (ids.contains(t.id))
                out.insert(t.id, t);
    return out;
}

bool World::extent(Frame &frame, QRectF &box) const
{
    if (chunks.isEmpty())
        return false;
    // Im Bezugssystem des größten Päckchens rechnen, dann reicht double: Was daneben verschwindet, ist auch nicht zu sehen
    const Chunk *big = nullptr;
    double best = -1e300;
    for (const ChunkPtr &c : chunks) {
        const Frame &f = *c->things.first().frame;
        const double side = std::max(c->box.width(), c->box.height());
        if (const double l = std::log2(std::max(side, 1e-300)) + std::log2(f.unit) + f.exp; l > best) {
            best = l;
            big = c.get();
        }
    }
    frame = *big->things.first().frame;
    double x0 = 1e300, y0 = 1e300, x1 = -1e300, y1 = -1e300;
    for (const ChunkPtr &c : chunks) {
        const Sight s = sight(*c->things.first().frame, frame);
        const QRectF r(s.at + c->box.topLeft() * s.k, c->box.size() * s.k);
        x0 = std::min(x0, r.left());
        y0 = std::min(y0, r.top());
        x1 = std::max(x1, r.right());
        y1 = std::max(y1, r.bottom());
    }
    box = QRectF(QPointF(x0, y0), QPointF(x1, y1));
    return true;
}

} // namespace inf
