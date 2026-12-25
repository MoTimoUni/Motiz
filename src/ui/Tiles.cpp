#include "Tiles.h"

#include "pdf/PdfSource.h"

#include <QCache>
#include <QPainter>
#include <QPointer>
#include <QThread>

constexpr qint64 kTileBudget = 320ll << 20;
constexpr int kPreviewSide = 720;
constexpr int kPreviewCount = 80;

size_t qHash(const TileKey &k, size_t seed) { return qHashMulti(seed, k.page, k.zoom, k.x, k.y); }

TileRenderer::TileRenderer(QObject *parent) : QObject(parent)
{
    m_pool.setMaxThreadCount(std::clamp(QThread::idealThreadCount() - 1, 2, 4));
}

TileRenderer::~TileRenderer()
{
    {
        QMutexLocker l(&m_shared->mutex);
        m_shared->stop = true;
        m_shared->wanted.clear();
    }
    m_pool.clear();
    m_pool.waitForDone();
}

// ---------------------------------------------------------------- Zeichnen

static void paintClipSharp(QPainter &p, const Item &it, double scale, bool allowRender)
{
    // Vorschau reicht bis ca. 216 dpi; darüber wird der Ausschnitt passend nachgerendert
    static QMutex mutex;
    static QCache<QPair<quint64, int>, QImage> cache(64 * 1024); // Kosten in KB
    const double need = it.rect.width() * scale;
    if (need > it.image.width() * 1.15 && it.clipSrc) {
        const QRectF &c = it.clipRect;
        const QPair<quint64, int> key(it.id ^ (quint64(qHashMulti(7, c.x(), c.y(), c.width(), c.height())) << 1), qRound(need));
        QImage img;
        {
            QMutexLocker l(&mutex);
            if (const QImage *c = cache.object(key))
                img = *c;
        }
        if (img.isNull() && allowRender) {
            img = renderClip(it, need / it.clipRect.width(), 4200);
            QMutexLocker l(&mutex);
            cache.insert(key, new QImage(img), std::max<qsizetype>(1, img.sizeInBytes() / 1024));
        }
        if (!img.isNull()) {
            DrawOps ops = it.ops;
            ops[0].image = img;
            paintOps(p, ops, it.opacity, false);
            return;
        }
    }
    paintItem(p, it);
}

void TileRenderer::paintItems(QPainter &p, const PageState &page, const QRectF &area, double scale, bool allowRender)
{
    if (const Endless *e = page.endless.get()) {
        // Tausende Objekte: erst grob aussortieren, und die Tupfer an der richtigen Stelle dazwischen
        const float l = float(area.left()), t = float(area.top()), r = float(area.right()), b = float(area.bottom());
        qsizetype k = 0;
        const auto specks = [&](qsizetype upTo) {
            for (; k < e->specks.size() && e->specks[k].before <= upTo; ++k)
                if (const Endless::Speck &s = e->specks[k]; s.x < r && s.y < b && s.x + s.w > l && s.y + s.h > t)
                    p.fillRect(QRectF(s.x, s.y, s.w, s.h), QColor::fromRgba(s.color));
        };
        for (qsizetype i = 0; i < page.items.size(); ++i) {
            const Endless::Box &x = e->boxes[i];
            if (x.l > r || x.t > b || x.r < l || x.b < t)
                continue;
            specks(i);
            paintItem(p, *page.items[i]);
        }
        specks(page.items.size());
        return;
    }
    for (const ItemPtr &it : page.items) {
        if (!it->bounds.intersects(area))
            continue;
        if (it->type == ItemType::PdfClip)
            paintClipSharp(p, *it, scale, allowRender);
        else
            paintItem(p, *it);
    }
}

// Papier der endlosen Fläche. Jede Zoomstufe hat ihr eigenes Raster, das genau in das nächstgröbere passt;
// die Zwischenlinien blenden beim Hineinzoomen langsam ein.
static QImage endlessPaper(const PageState &pg, double scale, const QRect &dev, double coarse)
{
    static QMutex lock;
    static QHash<QRgb, QImage> plain;
    const Template &t = pg.tpl;
    QImage img;
    if (dev.size() == QSize(TileRenderer::kSize, TileRenderer::kSize)) {
        QMutexLocker l(&lock);
        QImage &one = plain[t.paper.rgb()];
        if (one.isNull()) {
            one = QImage(dev.size(), kPaperFormat);
            one.fill(t.paper);
        }
        img = one;
    } else {
        img = QImage(dev.size(), kPaperFormat);
        img.fill(t.paper);
    }
    const double least = t.effectiveSpacing() * coarse;
    if (t.kind == Template::Blank || pg.endless->step <= 0 || !(least > 0))
        return img;
    double step = pg.endless->step;
    step = std::ldexp(step, -int(std::floor(std::log2(step / least)))); // jetzt zwischen least und 2 * least
    const double fresh = std::clamp(step / least - 1, 0.0, 1.0);
    QPainter p(&img);
    const auto each = [&](double knot, double from, double to, double gap, auto f) {
        for (double i = std::ceil((from - knot) / gap); knot + i * gap <= to; ++i)
            f(knot + i * gap, std::fmod(i, 2.0) != 0);
    };
    const QPointF k = pg.endless->knot;
    const double x0 = dev.left() / scale, x1 = (dev.right() + 1) / scale, y0 = dev.top() / scale, y1 = (dev.bottom() + 1) / scale;
    const bool dots = t.kind == Template::Dots;
    const double px = scale * coarse, line = std::max(1.0, 0.45 * px), dot = std::max(1.6, 1.5 * px);
    // step/2 wäre die nächste Stufe: Ihre Linien liegen genau in der Mitte und kommen mit wachsendem Abstand hervor
    const auto shade = [&](bool half) {
        QColor c = dots ? t.line.darker(112) : t.line;
        c.setAlphaF(float(half ? fresh * fresh : 1.0));
        return c;
    };
    const double gap = step / 2;
    p.translate(-dev.topLeft());
    if (dots) {
        p.setRenderHint(QPainter::Antialiasing);
        p.setPen(Qt::NoPen);
        const double r = dot / 2;
        each(k.y(), y0 - dot, y1 + dot, gap, [&](double y, bool hy) {
            each(k.x(), x0 - dot, x1 + dot, gap, [&](double x, bool hx) {
                if ((hx || hy) && fresh < 0.1)
                    return;
                p.setBrush(shade(hx || hy));
                p.drawEllipse(QPointF(x * scale, y * scale), r, r);
            });
        });
        return img;
    }
    const auto lines = [&](bool upright, bool half) {
        each(upright ? k.x() : k.y(), (upright ? x0 : y0) - line, (upright ? x1 : y1) + line, gap, [&](double at, bool h) {
            if (h != half)
                return;
            const double a = std::round(at * scale - line / 2); // auf ganze Bildpunkte, sonst wirken die Linien verschieden kräftig
            p.fillRect(upright ? QRectF(a, dev.top(), std::round(line), dev.height()) : QRectF(dev.left(), a, dev.width(), std::round(line)), shade(half));
        });
    };
    for (bool half : {true, false}) {
        if (half && fresh < 0.05)
            continue;
        lines(false, half);
        if (t.kind != Template::Lined)
            lines(true, half);
    }
    return img;
}

QImage TileRenderer::renderBase(const PageState &pg, double scale, const QRect &dev, double paper)
{
    if (pg.endless)
        return endlessPaper(pg, scale, dev, paper);
    QImage img;
    if (pg.src && !pg.blank) {
        img = pg.src->render(pg.srcPage, scale, dev, pg.rot);
    } else {
        img = QImage(dev.size(), kPaperFormat);
        img.fill(Qt::white);
    }
    const DrawOps bg = backgroundOps(pg);
    if (!bg.isEmpty()) {
        QPainter p(&img);
        p.setRenderHint(QPainter::Antialiasing);
        p.translate(-dev.topLeft());
        p.scale(scale, scale);
        paintOps(p, bg, 1, false);
    }
    return img;
}

QImage TileRenderer::compose(const PageState &pg, const QImage &base, double scale, const QRect &dev, bool allowRender)
{
    const QRectF area(dev.x() / scale, dev.y() / scale, dev.width() / scale, dev.height() / scale);
    bool any = false;
    if (pg.endless) {
        const auto in = [&](double l, double t, double r, double b) { return l < area.right() && t < area.bottom() && r > area.left() && b > area.top(); };
        any = std::any_of(pg.endless->boxes.begin(), pg.endless->boxes.end(), [&](const Endless::Box &b) { return in(b.l, b.t, b.r, b.b); }) ||
              std::any_of(pg.endless->specks.begin(), pg.endless->specks.end(), [&](const Endless::Speck &s) { return in(s.x, s.y, s.x + s.w, s.y + s.h); });
    } else {
        any = std::any_of(pg.items.begin(), pg.items.end(), [&](const ItemPtr &it) { return it->bounds.intersects(area); });
    }
    if (!any)
        return base; // teilt sich den Speicher
    QImage out = base.copy();
    QPainter p(&out);
    p.setRenderHint(QPainter::Antialiasing);
    p.translate(-dev.topLeft());
    p.scale(scale, scale);
    paintItems(p, pg, area, scale, allowRender);
    return out;
}

QImage TileRenderer::renderPage(const PageState &pg, double scale)
{
    const QRectF r = pg.rect();
    const QRect dev(qRound(r.x() * scale), qRound(r.y() * scale), std::max(1, qRound(r.width() * scale)),
                    std::max(1, qRound(r.height() * scale)));
    return compose(pg, renderBase(pg, scale, dev), scale, dev, true);
}

// ---------------------------------------------------------------- Verwaltung

static bool sameBase(const PageState &a, const PageState &b)
{
    return a.src == b.src && a.srcPage == b.srcPage && a.blank == b.blank && a.tpl == b.tpl && a.ext == b.ext && a.rot == b.rot &&
           a.size == b.size;
}

const QImage *TileRenderer::tile(const TileKey &k)
{
    const auto it = m_tiles.find(k);
    if (it == m_tiles.end())
        return nullptr;
    it->used = ++m_clock;
    return &it->comp;
}

void TileRenderer::want(const QVector<Want> &list)
{
    QVector<const Want *> start;
    {
        QMutexLocker l(&m_shared->mutex);
        m_shared->wanted.clear();
        for (const Want &w : list) {
            if (m_tiles.contains(w.key))
                continue;
            m_shared->wanted.insert(w.key);
            if (!m_pending.contains(w.key))
                start << &w;
        }
    }
    for (const Want *w : start) {
        m_pending.insert(w->key);
        m_current.insert(w->key.page, w->page);
        const int epoch = m_epoch.value(w->key.page);
        auto shared = m_shared;
        QPointer<TileRenderer> self(this);
        const TileKey key = w->key;
        const PagePtr page = w->page;
        const double scale = w->scale, paper = w->paper;
        m_pool.start([=] {
            bool go;
            {
                QMutexLocker l(&shared->mutex);
                go = !shared->stop && shared->wanted.contains(key);
            }
            QImage base, comp;
            if (go) {
                const QRect dev(key.x * kSize, key.y * kSize, kSize, kSize);
                base = renderBase(*page, scale, dev, paper);
                comp = compose(*page, base, scale, dev, true);
            }
            QMutexLocker l(&shared->mutex);
            if (shared->stop)
                return;
            QMetaObject::invokeMethod(self, [=] { self->finished(key, page, scale, epoch, base, comp); }, Qt::QueuedConnection);
        }, w->priority);
    }
}

void TileRenderer::finished(const TileKey &k, const PagePtr &page, double scale, int epoch, const QImage &base, const QImage &comp)
{
    m_pending.remove(k);
    if (base.isNull()) {
        emit ready(); // wurde übersprungen; falls doch noch nötig, fordert die Ansicht neu an
        return;
    }
    const PagePtr now = m_current.value(k.page, page);
    if (epoch != m_epoch.value(k.page) || !sameBase(*now, *page)) {
        emit ready();
        return;
    }
    Tile t;
    t.base = base;
    // Während des Renderns kann weitergeschrieben worden sein
    t.comp = now == page || (now->items == page->items && now->endless == page->endless)
                 ? comp
                 : compose(*now, base, scale, QRect(k.x * kSize, k.y * kSize, kSize, kSize), false);
    t.used = ++m_clock;
    m_tiles.insert(k, t);
    trim();
    emit ready();
}

void TileRenderer::updateItems(const PagePtr &page, const QRectF &dirty, double scale)
{
    m_current.insert(page->id, page);
    const int z = zoomKey(scale);
    for (auto it = m_tiles.begin(); it != m_tiles.end();) {
        if (it.key().page != page->id) {
            ++it;
            continue;
        }
        const QRect dev(it.key().x * kSize, it.key().y * kSize, kSize, kSize);
        const double s = it.key().zoom / 4096.0;
        const QRect d = QRectF(dirty.x() * s, dirty.y() * s, dirty.width() * s, dirty.height() * s).toAlignedRect().adjusted(-2, -2, 2, 2);
        const QRect hit = d & dev;
        if (hit.isEmpty()) {
            ++it;
            continue;
        }
        if (it.key().zoom != z) {
            it = m_tiles.erase(it);
            continue;
        }
        Tile &t = it.value();
        if (t.comp.constBits() == t.base.constBits())
            t.comp = t.base.copy();
        QPainter p(&t.comp);
        p.setRenderHint(QPainter::Antialiasing);
        const QRect local = hit.translated(-dev.topLeft());
        p.setClipRect(local);
        p.setCompositionMode(QPainter::CompositionMode_Source);
        p.drawImage(local.topLeft(), t.base, local);
        p.setCompositionMode(QPainter::CompositionMode_SourceOver);
        p.translate(-dev.topLeft());
        p.scale(scale, scale);
        paintItems(p, *page, QRectF(hit.x() / scale, hit.y() / scale, hit.width() / scale, hit.height() / scale), scale, false);
        ++it;
    }
    // Vorschau etwas später nachziehen, nicht bei jedem Strich
    if (m_previews.contains(page->id))
        QTimer::singleShot(900, this, [this, id = page->id] {
            const auto it = m_previews.constFind(id);
            if (it != m_previews.constEnd() && it->of != m_current.value(id))
                emit previewReady(id); // Ansicht fragt neu an und bekommt solange das alte Bild
        });
}

void TileRenderer::invalidatePage(quint64 id)
{
    ++m_epoch[id];
    m_current.remove(id);
    m_tiles.removeIf([id](const auto &it) { return it.key().page == id; });
    m_previews.remove(id);
}

void TileRenderer::drop(quint64 id, const QRectF &dirty)
{
    m_tiles.removeIf([&](const auto &it) {
        const double s = it.key().zoom / 4096.0;
        return it.key().page == id && QRectF(it.key().x * kSize / s, it.key().y * kSize / s, kSize / s, kSize / s).intersects(dirty);
    });
}

void TileRenderer::syncPages(const QVector<PagePtr> &pages, double scale)
{
    QHash<quint64, PagePtr> now;
    for (const PagePtr &p : pages)
        now.insert(p->id, p);
    const auto known = m_current;
    for (auto it = known.cbegin(); it != known.cend(); ++it) {
        const PagePtr p = now.value(it.key());
        if (!p || !sameBase(*p, *it.value()))
            invalidatePage(it.key());
        else if (p->items != it.value()->items)
            updateItems(p, p->rect(), scale);
    }
}

void TileRenderer::clear()
{
    for (auto it = m_current.cbegin(); it != m_current.cend(); ++it)
        ++m_epoch[it.key()];
    m_tiles.clear();
    m_previews.clear();
    m_current.clear();
}

void TileRenderer::trim()
{
    qint64 sum = 0;
    for (const Tile &t : std::as_const(m_tiles))
        sum += t.base.sizeInBytes() + (t.comp.constBits() != t.base.constBits() ? t.comp.sizeInBytes() : 0);
    if (sum <= kTileBudget)
        return;
    QVector<QPair<quint64, TileKey>> order;
    for (auto it = m_tiles.cbegin(); it != m_tiles.cend(); ++it)
        order << qMakePair(it->used, it.key());
    std::sort(order.begin(), order.end(), [](const auto &a, const auto &b) { return a.first < b.first; });
    for (const auto &o : order) {
        if (sum <= kTileBudget * 3 / 4)
            break;
        const Tile &t = m_tiles[o.second];
        sum -= t.base.sizeInBytes() + (t.comp.constBits() != t.base.constBits() ? t.comp.sizeInBytes() : 0);
        m_tiles.remove(o.second);
    }
}

QImage TileRenderer::preview(const PagePtr &page)
{
    Preview &pv = m_previews[page->id];
    pv.used = ++m_clock;
    if (pv.of != page && !pv.pending) {
        pv.pending = true;
        auto shared = m_shared;
        QPointer<TileRenderer> self(this);
        m_pool.start([=] {
            const QRectF r = page->rect();
            const QImage img = renderPage(*page, kPreviewSide / std::max(r.width(), r.height()));
            QMutexLocker l(&shared->mutex);
            if (shared->stop)
                return;
            QMetaObject::invokeMethod(self, [=] {
                const auto it = self->m_previews.find(page->id);
                if (it == self->m_previews.end())
                    return;
                it->img = img;
                it->of = page;
                it->pending = false;
                emit self->previewReady(page->id);
            }, Qt::QueuedConnection);
        }, -5);
    }
    const QImage out = pv.img;
    if (m_previews.size() > kPreviewCount) {
        quint64 oldest = 0, used = ~0ull;
        for (auto it = m_previews.cbegin(); it != m_previews.cend(); ++it)
            if (!it->pending && it->used < used) {
                used = it->used;
                oldest = it.key();
            }
        if (oldest != page->id)
            m_previews.remove(oldest);
    }
    return out;
}
