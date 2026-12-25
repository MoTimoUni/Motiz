#include "Sheet.h"

#include <QSemaphore>
#include <QThread>
#include <QThreadPool>
#include <algorithm>
#include <atomic>
#include <cmath>

namespace inf {

void discard(std::shared_ptr<const void> old)
{
    if (old && old.use_count() == 1)
        QThreadPool::globalInstance()->start([old = std::move(old)] {}); // das letzte Exemplar vergeht dort
}

// Viele Päckchen auf mehrere Kerne verteilen
struct Sheet::Work {
    QVector<ChunkPtr> todo;
    QVector<Shown> out;
    Shown *to = nullptr;
    std::atomic<int> next{0}, done{0};
    FramePtr frame;
    QHash<quint64, ItemPtr> known;
    QSet<quint64> hold;
    std::function<void()> ready;

    // Holt Helfer dazu
    static void start(const std::shared_ptr<Work> &w)
    {
        w->out.resize(w->todo.size());
        w->to = w->out.data();
        const int helpers = std::min<int>(std::clamp(QThread::idealThreadCount() - 1, 1, 7), int(w->todo.size()) - (w->ready ? 0 : 1));
        for (int i = 0; i < helpers; ++i)
            if (!QThreadPool::globalInstance()->tryStart([w] { w->run(); })) {
                if (i == 0 && w->ready)
                    QThreadPool::globalInstance()->start([w] { w->run(); }); // sobald wieder einer frei ist
                break;
            }
    }
    void run()
    {
        for (int i; (i = next++) < todo.size();) {
            to[i] = show(*todo.at(i), *frame, kHalf, known, hold); // at(): [] könnte die Liste umkopieren
            if (++done == todo.size() && ready)
                ready();
        }
    }
};

void Sheet::prepare(const World &w, const Frame &f, const QSet<quint64> &hold, std::function<void()> ready)
{
    const auto job = std::make_shared<Work>();
    job->todo = w.chunks;
    job->frame = std::make_shared<const Frame>(f);
    job->hold = hold;
    job->ready = std::move(ready);
    // Höchstens zwei zugleich: das Ziel eines Fluges und eine Stelle unterwegs. Auf die wartet jemand, sie bleibt
    while (m_ahead.size() > 1) {
        const auto it = std::find_if(m_ahead.begin(), m_ahead.end(), [](const auto &w) { return !w->ready; });
        const qsizetype i = it == m_ahead.end() ? 0 : it - m_ahead.begin();
        m_ahead[i]->next = int(m_ahead[i]->todo.size());
        discard(m_ahead.takeAt(i));
    }
    m_ahead << job;
    Work::start(job);
}

void Sheet::forget()
{
    for (auto &w : m_ahead)
        w->next = int(w->todo.size()); // die übrigen Päckchen lohnen nicht mehr
    for (qsizetype i = m_ahead.size() - 1; i >= 0; --i)
        discard(m_ahead.takeAt(i));
}

// Der eigene Faden arbeitet mit, damit es auch ohne Helfer weitergeht
void Sheet::take(Work &w)
{
    w.run();
    while (w.done < w.todo.size())
        QThread::yieldCurrentThread();
    for (int i = 0; i < w.todo.size(); ++i)
        m_known.insert(w.todo.at(i), std::move(w.to[i]));
}

void Sheet::moveTo(const Frame &f)
{
    m_frame = std::make_shared<const Frame>(f);
    m_id = newPageId();
    if (m_known.size() > 8)
        discard(std::make_shared<QHash<ChunkPtr, Shown>>(std::move(m_known)));
    m_known = {};
    m_reuse.clear();
    m_made.clear();
    m_hold.clear();
}

// ---------------------------------------------------------------- Seite ausrechnen

const Shown &Sheet::shown(const ChunkPtr &c)
{
    auto it = m_known.find(c);
    if (it != m_known.end())
        return *it;
    return *m_known.insert(c, show(*c, *m_frame, kHalf, m_reuse, m_hold));
}

PagePtr Sheet::page(const World &w)
{
    for (qsizetype i = m_known.isEmpty() ? m_ahead.size() - 1 : -1; i >= 0; --i)
        if (*m_ahead[i]->frame == *m_frame && m_ahead[i]->hold == m_hold) {
            take(*m_ahead[i]);
            discard(m_ahead.takeAt(i));
            break;
        }
    QVector<ChunkPtr> todo;
    for (const ChunkPtr &c : w.chunks)
        if (!m_known.contains(c))
            todo << c;
    if (todo.size() > 3) {
        const auto job = std::make_shared<Work>();
        job->todo = todo;
        job->frame = m_frame;
        job->known = m_reuse;
        job->hold = m_hold;
        Work::start(job);
        take(*job);
    }

    PageState p;
    p.id = m_id;
    p.blank = true;
    p.tpl = w.paper;
    // Der Ursprung liegt in der Mitte, dort sind Kommazahlen am genauesten
    p.size = {kHalf, kHalf};
    p.ext.l = p.ext.t = kHalf;
    auto e = std::make_shared<Endless>();
    for (const ChunkPtr &c : w.chunks) {
        const Shown &s = shown(c);
        const int base = int(p.items.size());
        p.items += s.items;
        for (Endless::Speck k : s.specks) {
            k.before += base;
            e->specks << k;
        }
    }
    e->boxes.reserve(p.items.size());
    for (const ItemPtr &i : std::as_const(p.items))
        e->boxes << Endless::Box{float(i->bounds.left()), float(i->bounds.top()), float(i->bounds.right()), float(i->bounds.bottom())};
    // Raster: Knoten im Abstand einer Zweierpotenz der Welt. So passt jede Vergrößerung zu jeder anderen.
    const int step = m_frame->exp + 24;
    const auto phase = [&](const Big &at) { return -at.above(step).value(-m_frame->exp) / m_frame->unit; };
    e->knot = {phase(m_frame->x), phase(m_frame->y)};
    e->step = std::ldexp(1.0, 24) / m_frame->unit;
    p.endless = e;

    m_reuse.clear();
    if (m_known.size() > 2 * w.chunks.size() + 64) {
        const QSet<ChunkPtr> now(w.chunks.begin(), w.chunks.end());
        m_known.removeIf([&](const auto &i) { return !now.contains(i.key()); });
    }
    return std::make_shared<const PageState>(std::move(p));
}

bool Sheet::reveal(const World &w, const QPainterPath &area)
{
    const QRectF box = area.controlPointRect();
    bool any = false;
    for (const ChunkPtr &c : w.chunks) {
        const Sight all = sight(*c->things.first().frame, *m_frame);
        if (!QRectF(all.at + c->box.topLeft() * all.k, c->box.size() * all.k).adjusted(-1, -1, 1, 1).intersects(box) || shown(c).items.size() == c->things.size())
            continue;
        // Reihenfolge behalten: die Objekte des Päckchens neu aufreihen
        Shown n;
        QHash<quint64, ItemPtr> now;
        for (const ItemPtr &i : shown(c).items)
            now.insert(i->id, i);
        bool more = false;
        QHash<const Frame *, Sight> seen;
        for (const Thing &t : c->things) {
            if (const ItemPtr i = now.value(t.id)) {
                n.items << i;
                continue;
            }
            auto s = seen.find(t.frame.get());
            if (s == seen.end())
                s = seen.insert(t.frame.get(), sight(*t.frame, *m_frame));
            const QRectF b(s->at + t.item->bounds.topLeft() * s->k, t.item->bounds.size() * s->k);
            if (t.size() * s->k < kSpeck && box.contains(b.center()) && area.contains(b.center())) {
                n.items << asItem(t, *s);
                more = true;
            } else if (Endless::Speck k{}; !show(t, *s, kHalf, &k) && qAlpha(k.color)) {
                k.before = int(n.items.size());
                n.specks << k;
            }
        }
        if (more) {
            m_known.insert(c, n);
            any = true;
        }
    }
    return any;
}

QRectF Sheet::turned(const World &from, const World &to)
{
    const QSet<ChunkPtr> a(from.chunks.begin(), from.chunks.end()), b(to.chunks.begin(), to.chunks.end());
    QHash<quint64, Thing> had, has;
    for (const ChunkPtr &c : from.chunks)
        if (!b.contains(c))
            for (const Thing &t : c->things)
                had.insert(t.id, t);
    for (const ChunkPtr &c : to.chunks)
        if (!a.contains(c))
            for (const Thing &t : c->things)
                has.insert(t.id, t);
    const auto same = [](const Thing &x, const Thing &y) { return x.item == y.item && x.frame == y.frame; };
    QRectF dirty;
    bool any = false;
    const auto grow = [&](const Thing &t) {
        const Sight s = sight(*t.frame, *m_frame);
        const QRectF r(s.at + t.item->bounds.topLeft() * s.k, t.item->bounds.size() * s.k);
        const QPointF p(std::max(r.left(), -kHalf), std::max(r.top(), -kHalf)), q(std::min(r.right(), kHalf), std::min(r.bottom(), kHalf));
        any = true;
        if (q.x() >= p.x() && q.y() >= p.y())
            dirty = dirty.united(QRectF(p, q).adjusted(-1, -1, 1, 1));
    };
    for (const Thing &t : std::as_const(had))
        if (const auto n = has.constFind(t.id); n == has.cend() || !same(*n, t))
            grow(t);
    for (const Thing &t : std::as_const(has))
        if (const auto o = had.constFind(t.id); o == had.cend() || !same(*o, t))
            grow(t);
    for (const ChunkPtr &c : from.chunks)
        if (const auto k = b.contains(c) ? m_known.cend() : m_known.constFind(c); k != m_known.cend())
            for (const ItemPtr &i : k->items)
                if (const auto n = has.constFind(i->id); n != has.cend() && same(*n, had.value(i->id)))
                    m_reuse.insert(i->id, i);
    return any || had.isEmpty() ? dirty : QRectF(-kHalf, -kHalf, 2 * kHalf, 2 * kHalf); // nur umsortiert
}

// ---------------------------------------------------------------- Änderungen

ItemPtr Sheet::add(const Thing &t, quint64 from)
{
    const Sight s = sight(*t.frame, *m_frame);
    ItemPtr p = show(t, s, kHalf, nullptr);
    if (!p)
        p = asItem(t, s);
    m_made.insert(p.get(), {t, p, from});
    return p;
}

ItemList Sheet::moved(const World &w, const ItemList &l, const QTransform &t)
{
    QSet<quint64> ids;
    for (const ItemPtr &i : l)
        ids << i->id;
    const QHash<quint64, Thing> known = w.find(ids);

    const double s = std::sqrt(std::abs(t.m11() * t.m22() - t.m12() * t.m21()));
    const bool turned = std::abs(t.m12()) > 1e-12 || std::abs(t.m21()) > 1e-12 || t.m11() < 0 || t.m22() < 0;
    const QTransform turn = turned ? QTransform(t.m11() / s, t.m12() / s, t.m21() / s, t.m22() / s, 0, 0) : QTransform();
    QHash<const Frame *, FramePtr> frames;
    ItemList out;
    for (const ItemPtr &i : l) {
        const auto k = known.constFind(i->id);
        if (k == known.cend()) {
            out << transformed(*i, t);
            continue;
        }
        FramePtr &f = frames[k->frame.get()];
        if (!f) {
            // Ursprung des Bezugssystems abbilden, alles genau: So verrutscht auch in winzigen Zeichnungen nichts gegeneinander
            const Frame &w0 = *m_frame;
            const Big dx = k->frame->x - w0.x, dy = k->frame->y - w0.y;
            Frame n = *k->frame;
            n.x = w0.x + dx.times(t.m11()) + dy.times(t.m21()) + Big(t.dx()).times(w0.unit).shifted(w0.exp);
            n.y = w0.y + dx.times(t.m12()) + dy.times(t.m22()) + Big(t.dy()).times(w0.unit).shifted(w0.exp);
            n.unit *= s;
            n.trim();
            f = std::make_shared<const Frame>(n);
        }
        out << add(turned ? thing(transformed(*k->item, turn), f) : Thing{k->item, f, k->id, k->tint}, 0);
    }
    return out;
}

ItemList Sheet::erased(const World &w, const ItemPtr &shown, const QPointF &a, const QPointF &b, double radius, bool &changed)
{
    changed = false;
    Thing t;
    if (const auto m = m_made.constFind(shown.get()); m != m_made.cend())
        t = m->thing;
    else
        t = w.find({shown->id}).value(shown->id);
    if (!t.item)
        return {};
    const Sight s = sight(*t.frame, *m_frame);
    const auto local = [&](const QPointF &p) { return s.zero + s.rest + p / s.k; };
    ItemList out;
    const int fine = std::clamp(7 + int(std::ceil(std::log2(std::max(1.0, s.k)))), 7, 16);
    for (Item &rest : cutStroke(*t.item, local(a), local(b), radius / s.k, changed)) {
        rest.pts = settled(rest.pts, fine);
        const ItemPtr p = finalize(std::move(rest));
        out << add({p, t.frame, p->id, t.tint}, shown->id);
    }
    return out;
}

// Aus dem geänderten Bild eines Objekts auf das Objekt selbst schließen: Farbe, Breite, Text … gelten in seinem eigenen Maßstab
Thing Sheet::carried(const Thing &was, const Item &before, const ItemPtr &after) const
{
    const Item &n = *after;
    const Sight s = sight(*was.frame, *m_frame);
    if (s.k == 1 && s.at.isNull())
        return thing(after, was.frame);
    Item it = *was.item;
    const double k = 1 / s.k;
    const auto back = [&](const QPointF &p) { return s.zero + s.rest + p * k; };
    if (n.color != before.color) it.color = n.color;
    if (n.fill != before.fill) it.fill = n.fill;
    if (n.opacity != before.opacity) it.opacity = n.opacity;
    if (n.width != before.width) it.width = n.width * k;
    if (n.fontSize != before.fontSize) it.fontSize = n.fontSize * k;
    if (n.nibAngle != before.nibAngle) it.nibAngle = n.nibAngle;
    if (n.angle != before.angle) it.angle = n.angle;
    if (n.textColor != before.textColor) it.textColor = n.textColor;
    it.dash = n.dash;
    it.pen = n.pen;
    it.shape = n.shape;
    it.cols = n.cols;
    it.rows = n.rows;
    it.cells = n.cells;
    it.headerRow = n.headerRow;
    it.text = n.text;
    it.family = n.family;
    it.bold = n.bold;
    it.italic = n.italic;
    it.align = n.align;
    it.textTop = n.textTop;
    it.crop = n.crop;
    it.image = n.image;
    it.imageData = n.imageData;
    if (n.rect != before.rect)
        it.rect = QRectF(back(n.rect.topLeft()), n.rect.size() * k);
    if (n.pts != before.pts) {
        const bool lines = n.pts.size() == it.pts.size();
        const QPointF d = n.pts.isEmpty() || before.pts.isEmpty() ? QPointF() : (n.pts[0].pos() - before.pts[0].pos()) * k;
        if (it.type == ItemType::Stroke) { // nur verschoben
            for (StrokePoint &p : it.pts) {
                p.x = float(p.x + d.x());
                p.y = float(p.y + d.y());
            }
        } else if (lines) { // Enden einer Linie
            for (int i = 0; i < it.pts.size(); ++i) {
                const QPointF q = back(n.pts[i].pos());
                it.pts[i].x = float(q.x());
                it.pts[i].y = float(q.y());
            }
        }
    }
    return thing(finalize(std::move(it)), was.frame);
}

World Sheet::edited(const World &w, const ItemList &before, const ItemList &after)
{
    // Der häufigste Fall: Es kam nur etwas dazu
    const bool grew = after.size() > before.size() && std::equal(before.begin(), before.end(), after.begin());
    // Vorn und hinten bleibt meist alles gleich, dort muss nichts verglichen werden
    qsizetype head = 0, tail = 0;
    if (!grew) {
        const qsizetype most = std::min(before.size(), after.size());
        while (head < most && before[head] == after[head])
            ++head;
        while (tail < most - head && before[before.size() - 1 - tail] == after[after.size() - 1 - tail])
            ++tail;
    }
    QSet<const Item *> had, has;
    QHash<quint64, ItemPtr> gone;
    if (!grew) {
        for (qsizetype i = head; i < after.size() - tail; ++i)
            has << after[i].get();
        for (qsizetype i = head; i < before.size() - tail; ++i) {
            had << before[i].get();
            if (!has.contains(before[i].get()))
                gone.insert(before[i]->id, before[i]);
        }
    }
    QHash<quint64, Thing> was;
    if (!gone.isEmpty())
        was = w.find(QSet<quint64>(gone.keyBegin(), gone.keyEnd()));

    QHash<quint64, QVector<Thing>> replace, under;
    for (auto g = gone.cbegin(); g != gone.cend(); ++g)
        replace.insert(g.key(), {});
    QVector<Thing> waiting; // gehört unter das nächste bleibende Objekt, ohne ein solches ganz nach oben
    const qsizetype end = grew ? after.size() : std::min(after.size(), after.size() - tail + 1); // eins mehr: darunter kann Neues liegen
    for (qsizetype i = grew ? before.size() : head; i < end; ++i) {
        const ItemPtr &p = after[i];
        if (!grew && (had.contains(p.get()) || i >= after.size() - tail)) {
            if (!waiting.isEmpty())
                under[p->id] += std::exchange(waiting, {});
            continue;
        }
        const auto made = m_made.constFind(p.get());
        const quint64 from = made != m_made.cend() && made->from ? made->from : p->id;
        Thing t;
        if (made != m_made.cend())
            t = made->thing;
        else if (const auto old = was.constFind(p->id); old != was.cend())
            t = carried(*old, *gone[p->id], p);
        else
            t = thing(p, m_frame);
        if (std::max(p->bounds.width(), p->bounds.height()) < kCut || made != m_made.cend()) // sonst muss es erst zugeschnitten werden
            m_reuse.insert(t.id, p);
        if (const auto r = replace.find(from); r != replace.end())
            *r << t;
        else
            waiting << t;
    }
    QVector<ChunkPtr> touched;
    World n = grew ? w : w.edited(replace, under, &touched);
    if (!waiting.isEmpty()) {
        if (!n.chunks.isEmpty())
            touched << n.chunks.last();
        n = n.appended(waiting);
    }
    for (const ChunkPtr &c : std::as_const(touched))
        if (const auto k = m_known.constFind(c); k != m_known.cend())
            for (const ItemPtr &i : k->items)
                if (!m_reuse.contains(i->id))
                    m_reuse.insert(i->id, i);
    m_made.clear();
    return n;
}

// ---------------------------------------------------------------- Zwischenablage

Sheet::Copy Sheet::copy(const World &w, const ItemList &l) const
{
    QSet<quint64> ids;
    for (const ItemPtr &i : l)
        ids << i->id;
    const QHash<quint64, Thing> known = w.find(ids);
    Copy c;
    c.from = m_frame;
    for (const ItemPtr &i : l)
        if (const auto k = known.constFind(i->id); k != known.cend())
            c.things << *k;
    return c;
}

ItemList Sheet::pasted(const Copy &c, const QPointF &by)
{
    ItemList out;
    QHash<const Frame *, FramePtr> frames;
    for (const Thing &t : c.things) {
        FramePtr &f = frames[t.frame.get()];
        if (!f) {
            Frame n = *t.frame;
            const Big dx = t.frame->x - c.from->x, dy = t.frame->y - c.from->y;
            const double ratio = m_frame->unit / c.from->unit;
            const int bits = m_frame->exp - c.from->exp;
            n.x = m_frame->x + dx.times(ratio).shifted(bits) + Big(by.x()).times(m_frame->unit).shifted(m_frame->exp);
            n.y = m_frame->y + dy.times(ratio).shifted(bits) + Big(by.y()).times(m_frame->unit).shifted(m_frame->exp);
            n.unit *= ratio;
            n.exp += bits;
            n.trim();
            f = std::make_shared<const Frame>(n);
        }
        Item it = *t.item;
        it.id = newItemId();
        const ItemPtr p = std::make_shared<const Item>(std::move(it));
        out << add({p, f, p->id, t.tint}, 0);
    }
    return out;
}

Frame framing(const Frame &f, const QRectF &box, const QSizeF &room)
{
    const double w = std::max(box.width(), 1e-6), h = std::max(box.height(), 1e-6);
    return f.at(box.center()).scaled(std::max(w / room.width(), h / room.height()));
}

} // namespace inf
