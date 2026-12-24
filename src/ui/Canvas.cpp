#include "Canvas.h"

#include "Theme.h"
#include "pdf/PdfSource.h"

#include <QApplication>
#include <QBuffer>
#include <QClipboard>
#include <QDesktopServices>
#include <QImageReader>
#include <QMimeData>
#include <QNativeGestureEvent>
#include <QPainter>
#include <QTabletEvent>
#include <QTextEdit>
#include <QTouchEvent>
#include <QUrl>
#include <QtMath>

constexpr double kMargin = 14, kGap = 12, kAddArea = 64; // Punkte
constexpr double kMinScale = 0.08, kMaxScale = 16;       // Pixel pro Punkt bei dpr 1

static QElapsedTimer &penClock()
{
    static QElapsedTimer t;
    return t;
}
static bool penWithin(int ms) { return penClock().isValid() && penClock().elapsed() < ms; }
bool Canvas::penActive() { return penWithin(450); }

static double dist(const QPointF &a, const QPointF &b) { return std::hypot(a.x() - b.x(), a.y() - b.y()); }

Canvas::Canvas(ToolState *tools, QWidget *parent) : QWidget(parent), m_tools(tools)
{
    setAttribute(Qt::WA_AcceptTouchEvents);
    setAttribute(Qt::WA_OpaquePaintEvent);
    setMouseTracking(true);
    setTabletTracking(true);
    setFocusPolicy(Qt::StrongFocus);
    m_settle.setSingleShot(true);
    connect(&m_settle, &QTimer::timeout, this, &Canvas::settleZoom);
    m_fling.setInterval(8);
    connect(&m_fling, &QTimer::timeout, this, [this] {
        const double dt = std::min<qint64>(m_flingClock.restart(), 40) / 1000.0;
        const QPointF before = m_off;
        scrollBy(m_vel * dt);
        m_vel *= std::exp(-3.2 * dt);
        if (std::hypot(m_vel.x(), m_vel.y()) < 25 * dpr() || before == m_off)
            m_fling.stop();
    });
    m_hold.setSingleShot(true);
    m_hold.setInterval(600);
    connect(&m_hold, &QTimer::timeout, this, &Canvas::holdElapsed);
    m_long.setSingleShot(true);
    m_long.setInterval(520);
    connect(&m_long, &QTimer::timeout, this, &Canvas::longPress);
    m_hoverEnd.setSingleShot(true);
    connect(&m_hoverEnd, &QTimer::timeout, this, &Canvas::penLeft);
    connect(&m_tiles, &TileRenderer::ready, this, [this] {
        requestTiles();
        update();
    });
    connect(&m_tiles, &TileRenderer::previewReady, this, qOverload<>(&QWidget::update));
    connect(m_tools, &ToolState::toolChanged, this, [this] {
        finishEditing();
        m_placed = {};
        if (m_tools->tool() != Tool::Select && m_tools->tool() != Tool::Hand)
            clearSelection();
        if (m_hoverOn)
            updateCursor(); // Werkzeug per Taste gewechselt, die Maus steht still
        update();
    });
    m_lastShape = m_tools->shape;
    connect(m_tools, &ToolState::stateChanged, this, [this] {
        // Eine andere Form gewählt: Jetzt wird gezeichnet, etwa ein Pfeil vom Rand des letzten Kastens aus
        if (std::exchange(m_lastShape, m_tools->shape) != m_tools->shape && m_tools->tool() == Tool::Shape)
            clearSelection();
        if (m_hoverOn) { // andere Farbe oder Breite
            updateCursor();
            update();
        }
    });
}

void Canvas::setDocument(Document *doc)
{
    if (m_doc == doc)
        return;
    finishEditing();
    cancelAction();
    clearSelection();
    if (m_doc)
        disconnect(m_doc, nullptr, this, nullptr);
    m_doc = doc;
    m_tiles.clear();
    m_hits.clear();
    m_activeHit.clear();
    m_curPage = 0;
    if (doc) {
        connect(doc, &Document::itemsChanged, this, [this](quint64 id, const QRectF &dirty) {
            const int i = m_doc->indexOf(id);
            if (i < 0)
                return;
            validateSelection();
            m_tiles.updateItems(shownPage(i), dirty, m_tileScale);
            updateDev(toDev(i, dirty).adjusted(-3, -3, 3, 3));
        });
        connect(doc, &Document::structureChanged, this, [this] {
            finishEditing();
            validateSelection();
            m_tiles.syncPages(m_doc->state().pages, m_tileScale);
            relayout();
            emit pagesChanged();
            clampOffset();
            updateCurrentPage();
            requestTiles();
            update();
            emit viewChanged();
        });
    }
    relayout();
    emit pagesChanged();
    if (m_fit)
        fitWidth();
    m_off = QPointF(m_off.x(), -1e9);
    clampOffset();
    settleZoom();
    updateCurrentPage();
    update();
    emit viewChanged();
}

// ================================================================ Layout

void Canvas::relayout()
{
    m_rects.clear();
    m_docSize = {};
    if (!m_doc)
        return;
    const auto &pages = m_doc->state().pages;
    double w = 0;
    QVector<QSizeF> sizes;
    for (const PagePtr &p : pages)
        sizes << p->rect().size();
    for (int i = 0; i < sizes.size(); i += m_cols) {
        double rw = 0;
        for (int k = i; k < std::min<int>(i + m_cols, sizes.size()); ++k)
            rw += sizes[k].width() + (k > i ? kGap : 0);
        w = std::max(w, rw);
    }
    w += 2 * kMargin;
    double y = kMargin;
    for (int i = 0; i < sizes.size(); i += m_cols) {
        double rw = 0, rh = 0;
        const int e = std::min<int>(i + m_cols, sizes.size());
        for (int k = i; k < e; ++k) {
            rw += sizes[k].width() + (k > i ? kGap : 0);
            rh = std::max(rh, sizes[k].height());
        }
        double x = (w - rw) / 2;
        for (int k = i; k < e; ++k) {
            m_rects << QRectF(QPointF(x, y), sizes[k]);
            x += sizes[k].width() + kGap;
        }
        y += rh + kGap;
    }
    m_addRect = QRectF(w / 2 - 100, y + 6, 200, 40);
    m_docSize = QSizeF(w, y + kAddArea);
}

void Canvas::clampOffset()
{
    const QSizeF v = devSize(), d = m_docSize * m_scale;
    const double k = dpr();
    // a und b: Randstreifen vorn und hinten
    const auto axis = [](double off, double view, double doc, double a, double b, bool center) {
        const double free = view - a - b;
        if (doc <= free)
            return center ? (doc - free) / 2 - a : -a;
        return std::clamp(off, -a, doc - view + b);
    };
    m_off = QPointF(axis(m_off.x(), v.width(), d.width(), m_in.left() * k, m_in.right() * k, true),
                    axis(m_off.y(), v.height(), d.height(), m_in.top() * k, m_in.bottom() * k, false));
}

QPoint Canvas::originDev(int i) const
{
    const QPointF o = (m_rects[i].topLeft() - m_doc->page(i).rect().topLeft()) * m_scale - m_off;
    return {qRound(o.x()), qRound(o.y())};
}

QRect Canvas::pageDev(int i) const
{
    const QRectF r = m_doc->page(i).rect();
    const QPoint o = originDev(i);
    const int x0 = qRound(r.left() * m_scale), y0 = qRound(r.top() * m_scale);
    return QRect(o + QPoint(x0, y0), QSize(qRound(r.right() * m_scale) - x0, qRound(r.bottom() * m_scale) - y0));
}

QPointF Canvas::toPage(int i, const QPointF &dev) const { return (dev - originDev(i)) / m_scale; }
QPointF Canvas::toDev(int i, const QPointF &pt) const { return pt * m_scale + originDev(i); }
QRectF Canvas::toDev(int i, const QRectF &r) const { return {toDev(i, r.topLeft()), r.size() * m_scale}; }
QTransform Canvas::pageToDev(int i) const
{
    const QPoint o = originDev(i);
    return QTransform(m_scale, 0, 0, m_scale, o.x(), o.y());
}

int Canvas::pageAt(const QPointF &dev, bool nearest) const
{
    int best = -1;
    double bd = 1e18;
    for (int i = 0; i < m_rects.size(); ++i) {
        const QRectF r = pageDev(i);
        if (r.contains(dev))
            return i;
        const double dx = std::max({r.left() - dev.x(), 0.0, dev.x() - r.right()});
        const double dy = std::max({r.top() - dev.y(), 0.0, dev.y() - r.bottom()});
        if (const double d = dx * dx + dy * dy; d < bd) {
            bd = d;
            best = i;
        }
    }
    return nearest ? best : -1;
}

void Canvas::updateDev(const QRectF &dev)
{
    const double k = dpr();
    update(QRectF(dev.x() / k, dev.y() / k, dev.width() / k, dev.height() / k).toAlignedRect().adjusted(-1, -1, 1, 1));
}

QRectF Canvas::freeDev() const
{
    const double k = dpr();
    return QRectF(QPointF(0, 0), devSize()).adjusted(m_in.left() * k, m_in.top() * k, -m_in.right() * k, -m_in.bottom() * k);
}

void Canvas::setInsets(const QMargins &m)
{
    if (m == m_in)
        return;
    const bool top = m_off.y() <= -m_in.top() * dpr() + 1; // ganz oben bleibt ganz oben
    m_in = m;
    if (top)
        m_off.setY(-1e9);
    if (m_fit)
        fitWidth();
    else
        clampOffset();
    requestTiles();
    placeEditor();
    revealEditor();
    update();
    emit viewChanged();
}

double Canvas::zoomPercent() const { return m_scale / dpr() / (96.0 / 72.0) * 100; }
void Canvas::setZoomPercent(double p) { setScale(p / 100 * 96 / 72 * dpr(), freeDev().center()); }
void Canvas::zoomBy(double f) { setScale(m_scale * f, freeDev().center()); }

void Canvas::setScale(double s, const QPointF &anchor)
{
    if (!m_doc)
        return;
    s = std::clamp(s, kMinScale * dpr(), kMaxScale * dpr());
    if (qFuzzyCompare(s, m_scale))
        return;
    const QPointF doc = (anchor + m_off) / m_scale;
    m_scale = s;
    m_fit = false;
    m_off = doc * s - anchor;
    clampOffset();
    placeEditor();
    clearLive();
    m_settle.start(110);
    updateCurrentPage();
    update();
    emit viewChanged();
}

void Canvas::settleZoom()
{
    if (TileRenderer::zoomKey(m_tileScale) != TileRenderer::zoomKey(m_scale)) {
        m_prevTileScale = m_tileScale;
        m_tileScale = m_scale;
    }
    requestTiles();
    update();
}

double Canvas::fitScale(bool whole) const
{
    if (!m_doc || m_rects.isEmpty())
        return m_scale;
    const QSizeF v = freeDev().size();
    const QRectF r = m_rects[std::clamp<int>(m_curPage, 0, m_rects.size() - 1)];
    const double w = m_cols == 2 ? m_docSize.width() : r.width() + 2 * kMargin;
    double s = v.width() / w;
    if (whole)
        s = std::min(s, v.height() / (r.height() + 2 * kMargin));
    return s;
}

void Canvas::fitWidth()
{
    const int page = m_curPage;
    if (!m_doc || m_rects.isEmpty())
        return;
    setScale(fitScale(false), QPointF(freeDev().center().x(), freeDev().top()));
    // Seite (nicht das Dokument) mittig stellen, wichtig bei unterschiedlich breiten Seiten
    if (page < m_rects.size())
        m_off.setX(m_rects[page].center().x() * m_scale - freeDev().center().x());
    clampOffset();
    m_fit = true;
    settleZoom();
    emit viewChanged();
}

void Canvas::fitPage()
{
    if (!m_doc || m_rects.isEmpty())
        return;
    const int page = m_curPage;
    setScale(fitScale(true), QPointF(freeDev().center().x(), 0));
    m_off = m_rects[page].center() * m_scale - freeDev().center();
    clampOffset();
    settleZoom();
    updateCurrentPage();
    emit viewChanged();
}

void Canvas::setView(const View &v)
{
    if (v.scale <= 0)
        return;
    m_scale = std::clamp(v.scale, kMinScale, kMaxScale) * dpr();
    m_off = v.offset * dpr();
    m_fit = false;
    clampOffset();
    settleZoom();
    updateCurrentPage();
    emit viewChanged();
}

void Canvas::scrollBy(const QPointF &d)
{
    const QPointF before = m_off;
    m_off += d;
    clampOffset();
    if (m_off == before)
        return;
    if (m_action != Action::Stroke)
        clearLive();
    placeEditor();
    updateCurrentPage();
    requestTiles();
    update();
    emit viewChanged();
}

void Canvas::goToPage(int i, double y)
{
    if (i < 0 || i >= m_rects.size())
        return;
    m_fling.stop();
    const double top = m_rects[i].top() + (y >= 0 ? y - m_doc->page(i).rect().top() - 20 : -kMargin / 2);
    const QRectF f = freeDev();
    m_off = QPointF(m_docSize.width() * m_scale <= f.width() ? m_off.x() : m_rects[i].center().x() * m_scale - f.center().x(), top * m_scale - f.top());
    clampOffset();
    m_curPage = i;
    updateCurrentPage();
    requestTiles();
    placeEditor();
    update();
    emit viewChanged();
}

void Canvas::ensureVisible(int page, const QRectF &r)
{
    const QRectF d = toDev(page, r);
    const QRectF v = freeDev().adjusted(30, 60, -30, -60);
    if (v.contains(d))
        return;
    scrollBy(d.center() - v.center());
}

void Canvas::updateCurrentPage()
{
    if (m_rects.isEmpty())
        return;
    // Seite mit der größten sichtbaren Fläche
    const QRect view(QPoint(0, 0), devSize().toSize());
    int best = m_curPage;
    qint64 area = -1;
    for (int i = 0; i < m_rects.size(); ++i) {
        const QRect r = pageDev(i) & view;
        const qint64 a = r.isEmpty() ? 0 : qint64(r.width()) * r.height();
        if (a > area) {
            area = a;
            best = i;
        }
    }
    best = std::clamp<int>(best, 0, m_rects.size() - 1);
    if (best != m_curPage || area < 0) {
        m_curPage = best;
        emit currentPageChanged(best);
    }
}

int Canvas::visiblePageCount() const
{
    const QRect view(QPoint(0, 0), devSize().toSize());
    int n = 0;
    for (int i = 0; i < m_rects.size(); ++i)
        n += pageDev(i).intersects(view);
    return n;
}

void Canvas::setTwoColumns(bool on)
{
    m_cols = on ? 2 : 1;
    const int page = m_curPage;
    relayout();
    fitWidth();
    goToPage(page);
}

void Canvas::resizeEvent(QResizeEvent *)
{
    m_live = QImage();
    if (m_fit)
        fitWidth();
    else {
        clampOffset();
        requestTiles();
    }
    updateCurrentPage();
    placeEditor();
    emit viewChanged();
}

// ================================================================ Zeichnen

PagePtr Canvas::shownPage(int i) const
{
    const PagePtr &p = m_doc->state().pages[i];
    if (!m_lifted || p->id != m_sel.page)
        return p;
    if (m_shownOf != p) {
        PageState s = *p;
        s.items.removeIf([this](const ItemPtr &it) { return m_sel.items.contains(it) || it == m_editItem; });
        m_shownCache = std::make_shared<const PageState>(std::move(s));
        m_shownOf = p;
    }
    return m_shownCache;
}

void Canvas::requestTiles()
{
    if (!m_doc || m_rects.isEmpty() || TileRenderer::zoomKey(m_scale) != TileRenderer::zoomKey(m_tileScale))
        return;
    QVector<TileRenderer::Want> w;
    const QSize v = devSize().toSize();
    const QRect view(QPoint(0, 0), v), wide = view.adjusted(0, -v.height() * 3 / 4, 0, v.height());
    constexpr int T = TileRenderer::kSize;
    for (int i = 0; i < m_rects.size(); ++i) {
        const QRect r = pageDev(i) & wide;
        if (r.isEmpty())
            continue;
        const QPoint o = originDev(i);
        const PagePtr page = shownPage(i);
        const QRect local = r.translated(-o);
        for (int ty = qFloor(double(local.top()) / T); ty <= qFloor(double(local.bottom()) / T); ++ty)
            for (int tx = qFloor(double(local.left()) / T); tx <= qFloor(double(local.right()) / T); ++tx) {
                const QRect td = QRect(tx * T, ty * T, T, T).translated(o);
                w << TileRenderer::Want{{page->id, TileRenderer::zoomKey(m_tileScale), tx, ty}, page, m_tileScale, td.intersects(view) ? 10 : 0};
            }
    }
    m_tiles.want(w);
}

void Canvas::paintPage(QPainter &p, int i, const QRect &clip)
{
    constexpr int T = TileRenderer::kSize;
    const QRect full = pageDev(i), r = full & clip;
    if (r.isEmpty())
        return;
    const QPoint o = originDev(i);
    const quint64 id = m_doc->state().pages[i]->id;
    p.save();
    p.setClipRect(r);

    // Kacheln eines Maßstabs zeichnen; gibt false zurück, wenn welche fehlen
    auto layer = [&](double tileScale, bool exact) {
        const double k = m_scale / tileScale;
        const int z = TileRenderer::zoomKey(tileScale);
        const QRectF local((r.left() - o.x()) / k, (r.top() - o.y()) / k, r.width() / k, r.height() / k);
        bool all = true;
        for (int ty = qFloor(local.top() / T); ty * T < local.bottom(); ++ty)
            for (int tx = qFloor(local.left() / T); tx * T < local.right(); ++tx) {
                const QImage *img = m_tiles.tile({id, z, tx, ty});
                if (!img) {
                    all = false;
                    continue;
                }
                if (exact) {
                    p.drawImage(o + QPoint(tx * T, ty * T), *img);
                } else {
                    const QPoint a(qRound(tx * T * k), qRound(ty * T * k)), b(qRound((tx + 1) * T * k), qRound((ty + 1) * T * k));
                    p.drawImage(QRect(o + a, QSize(b.x() - a.x(), b.y() - a.y())), *img);
                }
            }
        return all;
    };
    auto complete = [&](double tileScale) {
        const double k = m_scale / tileScale;
        const int z = TileRenderer::zoomKey(tileScale);
        const QRectF local((r.left() - o.x()) / k, (r.top() - o.y()) / k, r.width() / k, r.height() / k);
        for (int ty = qFloor(local.top() / T); ty * T < local.bottom(); ++ty)
            for (int tx = qFloor(local.left() / T); tx * T < local.right(); ++tx)
                if (!m_tiles.tile({id, z, tx, ty}))
                    return false;
        return true;
    };
    const bool exact = TileRenderer::zoomKey(m_scale) == TileRenderer::zoomKey(m_tileScale);
    if (!complete(m_tileScale)) {
        // Bis die scharfen Kacheln da sind: Seitenansicht, darüber die Kacheln der alten Zoomstufe
        const QImage pv = m_tiles.preview(m_doc->state().pages[i]);
        if (pv.isNull())
            p.fillRect(r, Qt::white);
        else
            p.drawImage(full, pv);
        if (m_prevTileScale > 0)
            layer(m_prevTileScale, false);
    }
    layer(m_tileScale, exact);

    // Suchtreffer
    if (const auto h = m_hits.constFind(id); h != m_hits.constEnd()) {
        p.setCompositionMode(QPainter::CompositionMode_Multiply);
        for (const QRectF &q : *h)
            p.fillRect(toDev(i, q).adjusted(-1, -1, 1, 1), QColor(255, 226, 90));
        if (id == m_activeHitPage)
            for (const QRectF &q : m_activeHit)
                p.fillRect(toDev(i, q).adjusted(-2, -2, 2, 2), QColor(255, 150, 40));
        p.setCompositionMode(QPainter::CompositionMode_SourceOver);
    }
    p.restore();
}

void Canvas::paintEvent(QPaintEvent *e)
{
    const double k = dpr();
    QPainter p(this);
    p.scale(1 / k, 1 / k);
    const QRect b = e->rect();
    const QRect clip(qFloor(b.x() * k), qFloor(b.y() * k), qCeil(b.width() * k) + 1, qCeil(b.height() * k) + 1);
    const theme::Colors &col = theme::colors();
    p.fillRect(clip, col.canvas);
    if (!m_doc)
        return;
    for (int i = 0; i < m_rects.size(); ++i) {
        const QRect r = pageDev(i);
        const int m = qCeil(theme::shadowMargin(1) * k);
        if (!r.adjusted(-m, -m, m, m).intersects(clip))
            continue;
        if (!r.contains(clip)) { // mitten auf der Seite ist vom Schatten nichts zu sehen
            p.scale(k, k);
            theme::shadow(p, QRectF(r.x() / k, r.y() / k, r.width() / k, r.height() / k), 2, 1);
            p.scale(1 / k, 1 / k);
        }
        paintPage(p, i, clip);
    }

    // "+ Seite" am Ende
    const QRectF add((m_addRect.topLeft() * m_scale - m_off), m_addRect.size() * m_scale);
    if (add.intersects(clip)) {
        p.setRenderHint(QPainter::Antialiasing);
        const double r = std::min(add.height() / 2, 24 * k);
        p.setPen(Qt::NoPen);
        p.setBrush(col.panel);
        p.drawRoundedRect(add, r, r);
        p.setPen(col.accent);
        p.setFont(theme::font(std::clamp(qRound(add.height() * 0.36), 8, qRound(17 * k)), 650));
        p.drawText(add, Qt::AlignCenter, tr("+  Neue Seite"));
    }

    // Live-Strich
    if (!m_liveRect.isEmpty() && !m_live.isNull()) {
        const QRect r = m_liveRect & clip;
        if (!r.isEmpty()) {
            p.save();
            if (m_action == Action::Stroke || m_action == Action::ShapeDrag)
                p.setClipRect(pageDev(m_page) & r);
            p.setOpacity(m_liveOpacity);
            if (m_liveMultiply)
                p.setCompositionMode(QPainter::CompositionMode_Multiply);
            p.drawImage(r.topLeft(), m_live, r);
            p.restore();
        }
    }
    p.setRenderHint(QPainter::Antialiasing);

    // Textmarkierung in Arbeit
    if (m_action == Action::TextMark && m_text && m_textFrom >= 0) {
        p.save();
        p.setCompositionMode(QPainter::CompositionMode_Multiply);
        const QColor c = m_tools->markCopyOnly ? QColor(150, 200, 255) : m_tools->markColor.lighter(115);
        for (const QRectF &q : m_text->quads(m_textFrom, m_textTo))
            p.fillRect(toDev(m_page, q), c);
        p.restore();
    }

    // Lasso / Ausschnitt
    const QColor accent = theme::accents()[theme::accent()].light; // auf Papier immer der kräftige Ton
    if ((m_action == Action::Lasso || m_action == Action::SnipDrag) && m_lasso.size() > 1) {
        p.setPen(QPen(accent, 2 * k, Qt::DashLine, Qt::RoundCap, Qt::RoundJoin));
        p.setBrush(QColor(accent.red(), accent.green(), accent.blue(), 26));
        if (m_action == Action::SnipDrag || m_tools->selectRect)
            p.drawRect(QRectF(m_lasso.first(), m_lasso.last()).normalized());
        else
            p.drawPolygon(m_lasso);
    }
    if (hasSelection() || m_lifted)
        paintSelection(p);

    // Zeiger
    if (m_hoverOn && m_action != Action::Pan) {
        const Tool t = m_tools->tool();
        const bool erasing = t == Tool::Eraser || m_action == Action::Erase;
        if (erasing) {
            const double r = m_tools->eraserSize / 2 * k;
            p.setPen(QPen(QColor(60, 60, 60, 200), 1.2 * k));
            p.setBrush(QColor(255, 255, 255, 110));
            p.drawEllipse(m_hover, r, r);
        } else if (t == Tool::Pen && m_action == Action::None) {
            const double r = std::max(1.6 * k, m_tools->pen().width * m_scale / 2);
            p.setPen(QPen(QColor(255, 255, 255, 170), 1 * k));
            p.setBrush(m_tools->pen().color);
            p.drawEllipse(m_hover, r, r);
        }
    }
}

// ================================================================ Strich

static QTransform grainXf(double scale, const QPoint &o)
{
    return QTransform::fromScale(kGrainScale * scale, kGrainScale * scale) * QTransform::fromTranslate(o.x(), o.y());
}

void Canvas::clearLive()
{
    if (m_liveRect.isEmpty())
        return;
    const QRect r = m_liveRect;
    if (!m_live.isNull()) {
        QPainter p(&m_live);
        p.setCompositionMode(QPainter::CompositionMode_Source);
        p.fillRect(r, Qt::transparent);
    }
    m_liveRect = {};
    updateDev(r);
}

void Canvas::beginStroke(const Input &in, int page)
{
    m_action = Action::Stroke;
    m_page = page;
    m_pen = m_tools->pen();
    m_pts.clear();
    m_recognized = false;
    m_liveItem.reset();
    m_simPressure = 0.4;
    m_liveOpacity = m_pen.opacity;
    m_liveMultiply = m_pen.kind == PenKind::Highlighter;
    if (m_live.size() != devSize().toSize()) {
        m_live = QImage(devSize().toSize(), QImage::Format_ARGB32_Premultiplied);
        m_live.fill(Qt::transparent);
        m_liveRect = {};
    }
    clearLive();
    m_holdPos = in.pos;
    if (m_tools->holdToShape)
        m_hold.start();
    addStrokePoint(in, false);
}

void Canvas::addStrokePoint(const Input &in, bool last)
{
    const QPointF pt = toPage(m_page, in.pos);
    double pr;
    if (in.pressure >= 0) {
        pr = m_tools->mapPressure(in.pressure);
        if (!m_pts.isEmpty())
            pr = 0.65 * pr + 0.35 * m_pts.last().p;
    } else {
        // Maus und Finger: Druck aus der Geschwindigkeit ableiten
        const double dt = std::max<double>(1.0, double(in.time - m_last.time));
        const double v = m_pts.isEmpty() ? 0 : dist(in.pos, m_last.pos) / dpr() / dt;
        m_simPressure += (std::clamp(0.72 - v * 0.22, 0.2, 0.72) - m_simPressure) * 0.25;
        pr = m_simPressure;
    }
    if (m_pts.isEmpty()) {
        m_pts << StrokePoint{float(pt.x()), float(pt.y()), float(pr)};
    } else {
        const StrokePoint &q = m_pts.last();
        const double a = last ? 1.0 : 1.0 - std::clamp(m_tools->smoothing, 0.0, 0.92);
        const QPointF n = q.pos() + (pt - q.pos()) * a;
        if (dist(n, q.pos()) * m_scale < 0.35 && !last)
            return;
        m_pts << StrokePoint{float(n.x()), float(n.y()), float(pr)};
    }
    if (m_pen.dash != LineDash::Solid)
        redrawLive();
    else
        drawLive(m_pts.size() - 1);
}

// Zeichnet nur das neueste Stück; dadurch bleibt die Verzögerung unabhängig von der Strichlänge.
void Canvas::drawLive(int n)
{
    if (m_live.isNull())
        return;
    QPainter p(&m_live);
    p.setRenderHint(QPainter::Antialiasing);
    const QPoint o = originDev(m_page);
    auto dev = [&](const QPointF &q) { return q * m_scale + o; };
    const auto radius = [&](double pr) { return std::max(strokeRadius(m_pen.kind, m_pen.width, pr) * m_scale, 0.35); };
    QBrush brush(m_pen.color);
    if (m_pen.kind == PenKind::Pencil) {
        const QImage &g = grainTile();
        QImage im(g.size(), QImage::Format_ARGB32_Premultiplied);
        for (int y = 0; y < g.height(); ++y)
            for (int x = 0; x < g.width(); ++x)
                im.setPixel(x, y, g.constScanLine(y)[x] ? m_pen.color.rgb() : 0);
        brush = QBrush(im);
        brush.setTransform(grainXf(m_scale, o));
    }
    QRectF dirty;
    auto grow = [&](const QPointF &q, double r) {
        const QRectF b(q.x() - r - 2, q.y() - r - 2, 2 * r + 4, 2 * r + 4);
        dirty = dirty.isNull() ? b : dirty.united(b);
    };
    auto piece = [&](const QPointF &a, double pa, const QPointF &b, double pb) {
        if (m_pen.kind == PenKind::Calligraphy) {
            p.setPen(Qt::NoPen);
            p.setBrush(brush);
            p.drawPolygon(nibHull(a, radius(pa), b, radius(pb), m_pen.nibAngle));
        } else {
            QPen pen(brush, radius((pa + pb) / 2) * 2, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin);
            p.setPen(pen);
            if (dist(a, b) < 0.01)
                p.drawPoint(a);
            else
                p.drawLine(a, b);
        }
        grow(a, radius(pa));
        grow(b, radius(pb));
    };
    const StrokePoint &c = m_pts[n];
    if (n == 0) {
        piece(dev(c.pos()), c.p, dev(c.pos()), c.p);
    } else {
        const StrokePoint &b = m_pts[n - 1];
        const QPointF start = n >= 2 ? (m_pts[n - 2].pos() + b.pos()) / 2 : b.pos();
        const double ps = n >= 2 ? (m_pts[n - 2].p + b.p) / 2 : b.p;
        const QPointF end = (b.pos() + c.pos()) / 2;
        const double pe = (b.p + c.p) / 2;
        const QPointF s = dev(start), m = dev(b.pos()), f = dev(end);
        const int steps = std::clamp(int((dist(s, m) + dist(m, f)) / 2.5), 1, 40);
        QPointF prev = s;
        double pp = ps;
        for (int i = 1; i <= steps; ++i) {
            const double t = double(i) / steps, u = 1 - t;
            const QPointF q = s * (u * u) + m * (2 * u * t) + f * (t * t);
            const double pr = ps + (pe - ps) * t;
            piece(prev, pp, q, pr);
            prev = q;
            pp = pr;
        }
        // Rest bis zur Stiftspitze sofort zeigen
        piece(f, pe, dev(c.pos()), c.p);
    }
    const QRect d = dirty.toAlignedRect() & m_live.rect();
    m_liveRect = m_liveRect.united(d);
    updateDev(d);
}

// Komplette Vorschau neu zeichnen (gestrichelt, Formen)
void Canvas::redrawLive()
{
    if (m_live.size() != devSize().toSize()) {
        m_live = QImage(devSize().toSize(), QImage::Format_ARGB32_Premultiplied);
        m_live.fill(Qt::transparent);
        m_liveRect = {};
    }
    clearLive();
    ItemPtr it = m_liveItem;
    if (!it && m_action == Action::Stroke) {
        Item s;
        s.type = ItemType::Stroke;
        s.pen = m_pen.kind;
        s.color = m_pen.color;
        s.width = m_pen.width;
        s.dash = m_pen.dash;
        s.nibAngle = m_pen.nibAngle;
        s.pts = m_pts.size() > 400 ? fitStroke(m_pts) : m_pts;
        it = finalize(std::move(s));
    }
    if (!it)
        return;
    QPainter p(&m_live);
    p.setRenderHint(QPainter::Antialiasing);
    p.setTransform(pageToDev(m_page));
    paintOps(p, it->ops, 1, false);
    m_liveRect = toDev(m_page, it->bounds).toAlignedRect().adjusted(-3, -3, 3, 3) & m_live.rect();
    updateDev(m_liveRect);
}

void Canvas::holdElapsed()
{
    if (m_action != Action::Stroke || m_recognized || m_pts.size() < 4)
        return;
    Item s;
    s.type = ItemType::Stroke;
    s.pen = m_pen.kind;
    s.color = m_pen.color;
    s.width = m_pen.width;
    s.opacity = m_pen.opacity;
    s.dash = m_pen.dash;
    s.pts = fitStroke(m_pts, 0.3);
    ItemPtr shape = recognizeShape(s);
    if (!shape)
        return;
    if (m_pen.kind == PenKind::Highlighter) {
        // Textmarker: nur gerade Linien, und als Strich, damit er durchscheint
        if (shape->shape != ShapeKind::Line)
            return;
        s.pts = shape->pts;
        s.opacity = m_pen.opacity;
        shape = finalize(s);
    }
    m_recognized = true;
    m_liveItem = shape;
    redrawLive();
}

void Canvas::endStroke()
{
    m_hold.stop();
    ItemPtr item;
    if (m_recognized) {
        item = m_liveItem;
    } else {
        Item s;
        s.type = ItemType::Stroke;
        s.pen = m_pen.kind;
        s.color = m_pen.color;
        s.width = m_pen.width;
        s.opacity = m_pen.opacity;
        s.dash = m_pen.dash;
        s.nibAngle = m_pen.nibAngle;
        if (m_start.pressure < 0 && m_pen.kind == PenKind::Brush && m_pts.size() > 6) {
            // Pinsel mit der Maus: Enden auslaufen lassen
            const int n = std::min<int>(8, m_pts.size() / 3);
            for (int i = 0; i < n; ++i) {
                m_pts[i].p *= float(i + 1) / (n + 1);
                m_pts[m_pts.size() - 1 - i].p *= float(i + 1) / (n + 1);
            }
        }
        // Genauigkeit an den Zoom koppeln: bei starker Vergrößerung feiner
        const double px = dpr() / m_scale; // ein Bildschirmpunkt auf der Seite
        s.pts = fitStroke(smoothStroke(m_pts, std::min(7.5 * m_tools->smoothing, 5.0) * px), std::clamp(0.22 * px, 0.015, 0.12));
        item = finalize(std::move(s));
    }
    m_action = Action::None;
    m_liveItem.reset();
    if (m_recognized)
        placeShape(item);
    else
        m_doc->addItems(m_page, {item});
    clearLive();
}

// ================================================================ Radierer

void Canvas::eraseAt(const QPointF &a, const QPointF &b)
{
    const int page = pageAt(b, false);
    if (page < 0)
        return;
    const QPointF pa = toPage(page, a), pb = toPage(page, b);
    const double r = m_tools->eraserSize / 2 * dpr() / m_scale;
    const QRectF area = QRectF(pa, pb).normalized().adjusted(-r, -r, r, r);
    const ItemList &items = m_doc->page(page).items;
    ItemList out;
    QRectF dirty;
    bool any = false;
    const int steps = std::max(1, int(std::ceil(dist(pa, pb) / std::max(r, 0.2))));
    for (const ItemPtr &it : items) {
        const bool erasable = it->type == ItemType::Stroke || it->type == ItemType::Shape || it->type == ItemType::TextMark;
        if (!erasable || !it->bounds.intersects(area)) {
            out << it;
            continue;
        }
        if (it->type == ItemType::Stroke && !m_tools->eraseWhole) {
            bool changed = false;
            const auto rest = eraseFromStroke(*it, pa, pb, r, changed);
            if (!changed) {
                out << it;
                continue;
            }
            out += rest;
        } else {
            bool hit = false;
            for (int i = 0; i <= steps && !hit; ++i)
                hit = it->hit(pa + (pb - pa) * (double(i) / steps), r * 0.8);
            if (!hit) {
                out << it;
                continue;
            }
        }
        any = true;
        dirty = dirty.united(it->bounds);
    }
    if (any)
        m_doc->setItems(page, out, dirty);
}

// ================================================================ Auswahl

bool Canvas::singleBox() const { return m_sel.items.size() == 1 && m_sel.items[0]->isBox(); }
bool Canvas::singleLine() const
{
    return m_sel.items.size() == 1 && m_sel.items[0]->type == ItemType::Shape && isLineShape(m_sel.items[0]->shape);
}

int Canvas::selectionPage() const { return m_doc ? m_doc->indexOf(m_sel.page) : -1; }

QPolygonF Canvas::selectionOutline() const
{
    const ItemList &l = m_changed.isEmpty() ? m_sel.items : m_changed;
    if (l.size() == 1 && l[0]->isBox()) {
        const QRectF r = l[0]->rect;
        return m_xf.map(l[0]->boxTransform().map(QPolygonF({r.topLeft(), r.topRight(), r.bottomRight(), r.bottomLeft()})));
    }
    QRectF b;
    for (const ItemPtr &it : l)
        b = b.united(it->bounds);
    return m_xf.map(QPolygonF({b.topLeft(), b.topRight(), b.bottomRight(), b.bottomLeft()}));
}

QVector<QPair<int, QPointF>> Canvas::handles() const
{
    QVector<QPair<int, QPointF>> h;
    const int page = selectionPage();
    if (page < 0 || m_sel.items.isEmpty())
        return h;
    const ItemList &l = m_changed.isEmpty() ? m_sel.items : m_changed;
    if (singleLine()) {
        h << qMakePair(int(HP0), toDev(page, m_xf.map(l[0]->pts[0].pos()))) << qMakePair(int(HP1), toDev(page, m_xf.map(l[0]->pts[1].pos())));
        return h;
    }
    const QPolygonF o = selectionOutline();
    QPointF c[4];
    for (int i = 0; i < 4; ++i)
        c[i] = toDev(page, o[i]);
    // Rahmen bei winzigen Objekten nach außen rücken
    for (int i = 0; i < 4; ++i)
        h << qMakePair(i, c[i]);
    if (singleBox()) {
        const double w = dist(c[0], c[1]), hh = dist(c[1], c[2]), min = 44 * dpr();
        const bool text = l[0]->type == ItemType::Text;
        if (w > min && !text)
            h << qMakePair(int(HTop), (c[0] + c[1]) / 2) << qMakePair(int(HBottom), (c[2] + c[3]) / 2);
        if (hh > min || text)
            h << qMakePair(int(HRight), (c[1] + c[2]) / 2) << qMakePair(int(HLeft), (c[0] + c[3]) / 2);
    }
    if (m_fresh)
        return h;
    const QPointF top = (c[0] + c[1]) / 2, mid = (c[0] + c[2]) / 2;
    const QPointF up = dist(top, mid) > 0.1 ? (top - mid) / dist(top, mid) : QPointF(0, -1);
    h << qMakePair(int(HRotate), top + up * 36 * dpr());
    return h;
}

QRect Canvas::selectionRect() const
{
    const int page = selectionPage();
    if (page < 0 || m_sel.items.isEmpty())
        return {};
    QRectF r = pageToDev(page).map(selectionOutline()).boundingRect();
    const double k = dpr();
    return QRectF(r.x() / k, r.y() / k, r.width() / k, r.height() / k).toAlignedRect();
}

void Canvas::paintSelection(QPainter &p)
{
    const int page = selectionPage();
    if (page < 0 || m_sel.items.isEmpty())
        return;
    const double k = dpr();
    const QColor accent = theme::accents()[theme::accent()].light;
    if (m_lifted) {
        p.save();
        if (!m_changed.isEmpty() || m_selImage.isNull()) {
            // Der Painter rechnet in logischen Pixeln; pageToDev liefert Gerätepixel
            p.setTransform(m_xf * pageToDev(page) * QTransform::fromScale(1 / k, 1 / k), false);
            for (const ItemPtr &it : m_changed.isEmpty() ? m_sel.items : m_changed)
                paintItem(p, *it);
        } else {
            p.setTransform(m_xf * pageToDev(page) * QTransform::fromScale(1 / k, 1 / k), false);
            p.setRenderHint(QPainter::SmoothPixmapTransform, m_action != Action::Move);
            p.drawImage(m_selImageRect, m_selImage);
        }
        p.restore();
    }
    if (m_action == Action::Move)
        p.setOpacity(0.5);
    p.setBrush(Qt::NoBrush);
    if (!singleLine()) {
        p.setPen(QPen(accent, 1.8 * k, singleBox() ? Qt::SolidLine : Qt::DashLine));
        p.drawPolygon(pageToDev(page).map(selectionOutline()));
    }
    if (m_action == Action::Move) {
        p.setOpacity(1);
        return;
    }
    const auto hs = handles();
    for (const auto &h : hs) {
        if (h.first == HRotate && hs.size() > 4) {
            const QPolygonF o = pageToDev(page).map(selectionOutline());
            p.setPen(QPen(accent, 1.8 * k));
            p.drawLine((o[0] + o[1]) / 2, h.second);
        }
        const bool side = h.first >= HTop && h.first <= HLeft;
        const double r = (h.first == HRotate ? 10 : side ? 6 : 8.5) * k;
        p.setPen(QPen(accent, 2.4 * k));
        p.setBrush(h.first == HRotate ? accent : QColor(Qt::white));
        p.drawEllipse(h.second, r, r);
        if (h.first == HRotate)
            p.drawPixmap(QRectF(h.second.x() - 6.5 * k, h.second.y() - 6.5 * k, 13 * k, 13 * k), theme::pixmap("rotate", 13, Qt::white, k), QRectF(0, 0, qRound(13 * k), qRound(13 * k)));
    }
    // Spalten- und Zeilengriffe bei Tabellen
    if (singleBox() && m_sel.items[0]->type == ItemType::Table && m_action == Action::None) {
        const Item &t = *m_sel.items[0];
        const QTransform x = t.boxTransform() * pageToDev(page);
        p.setPen(Qt::NoPen);
        p.setBrush(accent);
        double c = 0;
        for (int i = 0; i + 1 < t.cols.size(); ++i) {
            c += t.cols[i];
            const QPointF q = x.map(QPointF(t.rect.x() + c * t.rect.width(), t.rect.top()));
            p.drawRoundedRect(QRectF(q.x() - 4 * k, q.y() - 13 * k, 8 * k, 20 * k), 4 * k, 4 * k);
        }
        c = 0;
        for (int i = 0; i + 1 < t.rows.size(); ++i) {
            c += t.rows[i];
            const QPointF q = x.map(QPointF(t.rect.left(), t.rect.y() + c * t.rect.height()));
            p.drawRoundedRect(QRectF(q.x() - 13 * k, q.y() - 4 * k, 20 * k, 8 * k), 4 * k, 4 * k);
        }
    }
}

void Canvas::lift(bool on)
{
    if (on == m_lifted)
        return;
    const int page = selectionPage();
    m_lifted = on;
    m_shownOf.reset();
    m_selImage = QImage();
    if (page < 0)
        return;
    QRectF b;
    for (const ItemPtr &it : m_sel.items)
        b = b.united(it->bounds);
    if (on && m_sel.items.size() > 25) {
        // Viele Objekte: einmal als Bild, dann nur noch verschieben
        const double s = std::min({m_scale, 4000 / std::max(b.width(), 1.0), 4000 / std::max(b.height(), 1.0)});
        m_selImage = QImage(qCeil(b.width() * s) + 1, qCeil(b.height() * s) + 1, QImage::Format_ARGB32_Premultiplied);
        m_selImage.fill(Qt::transparent);
        m_selImageRect = QRectF(b.topLeft(), QSizeF(m_selImage.width() / s, m_selImage.height() / s));
        QPainter p(&m_selImage);
        p.setRenderHint(QPainter::Antialiasing);
        p.scale(s, s);
        p.translate(-b.topLeft());
        for (const ItemPtr &it : m_sel.items)
            paintOps(p, it->ops, it->opacity, false);
    }
    m_tiles.updateItems(shownPage(page), b, m_tileScale);
    update();
}

void Canvas::clearSelection()
{
    if (m_lifted)
        lift(false);
    const bool had = hasSelection();
    m_sel = m_placed = {};
    m_fresh = false;
    m_changed.clear();
    m_xf = {};
    if (had) {
        update();
        emit selectionChanged();
    }
}

void Canvas::validateSelection()
{
    if (m_sel.items.isEmpty() || m_action != Action::None)
        return;
    const int page = selectionPage();
    ItemList keep;
    if (page >= 0)
        for (const ItemPtr &it : m_sel.items)
            if (m_doc->page(page).items.contains(it))
                keep << it;
    if (keep.size() != m_sel.items.size()) {
        m_sel.items = keep;
        update();
        emit selectionChanged();
    }
}

void Canvas::select(int page, const ItemList &items, bool fresh)
{
    if (m_lifted)
        lift(false);
    m_fresh = fresh;
    m_sel.page = m_doc->page(page).id;
    m_sel.items = items;
    m_changed.clear();
    m_xf = {};
    setFocus(); // der Finger holt den Tastaturfokus nicht von selbst
    update();
    emit selectionChanged();
}

void Canvas::selectAll()
{
    if (!m_doc || m_doc->page(m_curPage).items.isEmpty())
        return;
    m_tools->setTool(Tool::Select);
    select(m_curPage, m_doc->page(m_curPage).items);
}

ItemPtr Canvas::itemAt(int page, const QPointF &pt, double radius) const
{
    const ItemList &l = m_doc->page(page).items;
    for (int i = l.size() - 1; i >= 0; --i)
        if (l[i]->hit(pt, radius))
            return l[i];
    // Leere Formen lassen sich auch in der Mitte antippen
    for (int i = l.size() - 1; i >= 0; --i)
        if (l[i]->type == ItemType::Shape && l[i]->isBox() && l[i]->rect.contains(l[i]->boxTransform().inverted().map(pt)))
            return l[i];
    return nullptr;
}

bool Canvas::pageFrame(int page, const Item &it) const
{
    const QRectF p = m_doc->page(page).rect();
    return holdsText(it) && it.text.isEmpty() && it.rect.width() * it.rect.height() > 0.35 * p.width() * p.height();
}

ItemPtr Canvas::tapTarget(int page, const QPointF &pt, double radius) const
{
    if (m_tools->tool() != Tool::Hand && m_tools->tool() != Tool::Shape)
        return itemAt(page, pt, radius);
    // Beim Schieben und Zeichnen zählen nur eingefügte Objekte. Auf Handschrift tippt man auch zum Zoomen.
    const ItemList &l = m_doc->page(page).items;
    const auto usable = [](const Item &it) { return it.type != ItemType::Stroke && it.type != ItemType::TextMark; };
    for (int i = l.size() - 1; i >= 0; --i)
        if (usable(*l[i]) && l[i]->hit(pt, radius))
            return l[i];
    for (int i = l.size() - 1; i >= 0; --i)
        if (l[i]->type == ItemType::Shape && l[i]->isBox() && !pageFrame(page, *l[i]) && l[i]->rect.contains(l[i]->boxTransform().inverted().map(pt)))
            return l[i];
    return nullptr;
}

void Canvas::finishLasso()
{
    const QPolygonF poly = m_lasso;
    m_lasso.clear();
    const QRectF b = poly.boundingRect();
    const double k = dpr();
    if (b.width() < 8 * k && b.height() < 8 * k) {
        // Antippen
        const ItemPtr it = itemAt(m_page, toPage(m_page, poly.isEmpty() ? m_start.pos : poly.first()), 6 * k / m_scale);
        if (it)
            select(m_page, {it});
        else
            clearSelection();
        update();
        return;
    }
    QPainterPath path;
    if (m_tools->selectRect)
        path.addRect(QRectF(toPage(m_page, poly.first()), toPage(m_page, poly.last())).normalized());
    else {
        QPolygonF q;
        for (const QPointF &d : poly)
            q << toPage(m_page, d);
        path.addPolygon(q);
        path.closeSubpath();
        path.setFillRule(Qt::WindingFill);
    }
    ItemList l;
    for (const ItemPtr &it : m_doc->page(m_page).items)
        if (it->insideFraction(path) >= 0.6)
            l << it;
    if (l.isEmpty())
        clearSelection();
    else
        select(m_page, l);
    update();
}

void Canvas::beginTransform(const Input &in, Action a, int handle)
{
    m_action = a;
    m_handle = handle;
    m_fresh = m_dragging = false;
    m_page = selectionPage();
    m_start = in;
    m_xf = {};
    m_changed.clear();
    lift(true);
    emit selectionChanged(); // Leiste ausblenden
}

void Canvas::editSelected()
{
    const int page = selectionPage();
    if (page < 0 || m_sel.items.size() != 1)
        return;
    const ItemPtr it = m_sel.items[0];
    if (it->type == ItemType::Text)
        editText(page, it->rect.topLeft(), it);
    else if (it->type == ItemType::Table)
        editCell(page, it, 0);
    else if (holdsText(*it))
        editText(page, it->rect.center(), it);
    emit selectionChanged();
}

void Canvas::updateTransform(const Input &in)
{
    const QPointF p0 = toPage(m_page, m_start.pos), p = toPage(m_page, in.pos);
    const QPolygonF o = [&] {
        const QTransform keep = m_xf;
        const ItemList ch = m_changed;
        m_xf = {};
        m_changed.clear();
        const QPolygonF r = selectionOutline();
        m_xf = keep;
        m_changed = ch;
        return r;
    }();
    const Item &one = *m_sel.items[0];
    switch (m_action) {
    case Action::Move: {
        QPointF d = p - p0;
        if (in.mods & Qt::ShiftModifier)
            std::abs(d.x()) > std::abs(d.y()) ? d.setY(0) : d.setX(0);
        m_xf = QTransform::fromTranslate(d.x(), d.y());
        break;
    }
    case Action::Rotate: {
        const QPointF c = (o[0] + o[2]) / 2;
        double a = qRadiansToDegrees(std::atan2(p.y() - c.y(), p.x() - c.x()) - std::atan2(p0.y() - c.y(), p0.x() - c.x()));
        const double base = singleBox() ? one.angle : 0;
        const double abs = base + a, snap = std::round(abs / 15) * 15; // rastet alle 15° ein
        if (std::abs(abs - snap) < 3)
            a = snap - base;
        m_xf = QTransform::fromTranslate(-c.x(), -c.y()) * QTransform().rotate(a) * QTransform::fromTranslate(c.x(), c.y());
        break;
    }
    case Action::Scale: {
        const QPointF anchor = o[(m_handle + 2) % 4], corner = o[m_handle];
        const bool freeform = singleBox() && (one.type == ItemType::Shape || one.type == ItemType::Table);
        if (freeform && !(in.mods & Qt::ShiftModifier)) {
            const QTransform inv = one.boxTransform().inverted();
            QRectF r(inv.map(anchor), inv.map(corner + (p - p0)));
            r = r.normalized();
            r.setSize(r.size().expandedTo(QSizeF(4, 4)));
            m_changed = {withRect(one, r)};
        } else {
            const QPointF d0 = corner - anchor, d1 = corner + (p - p0) - anchor;
            const double l2 = QPointF::dotProduct(d0, d0);
            const double s = std::max(l2 > 0 ? QPointF::dotProduct(d0, d1) / l2 : 1, 0.03);
            m_xf = QTransform::fromTranslate(-anchor.x(), -anchor.y()) * QTransform::fromScale(s, s) *
                   QTransform::fromTranslate(anchor.x(), anchor.y());
        }
        break;
    }
    case Action::Side: {
        const QTransform inv = one.boxTransform().inverted();
        const QPointF d = inv.map(p) - inv.map(p0);
        QRectF r = one.rect;
        if (m_handle == HRight) r.setRight(std::max(r.left() + 6, r.right() + d.x()));
        if (m_handle == HLeft) r.setLeft(std::min(r.right() - 6, r.left() + d.x()));
        if (m_handle == HTop) r.setTop(std::min(r.bottom() - 6, r.top() + d.y()));
        if (m_handle == HBottom) r.setBottom(std::max(r.top() + 6, r.bottom() + d.y()));
        m_changed = {withRect(one, r)};
        break;
    }
    case Action::Endpoint: {
        Item it = one;
        const int i = m_handle == HP1;
        const QPointF other = it.pts[1 - i].pos();
        QPointF q = it.pts[i].pos() + (p - p0);
        const QPointF d = q - other;
        if (std::abs(d.y()) < 0.04 * std::abs(d.x()))
            q.setY(other.y());
        else if (std::abs(d.x()) < 0.04 * std::abs(d.y()))
            q.setX(other.x());
        it.pts[i].x = float(q.x());
        it.pts[i].y = float(q.y());
        m_changed = {finalize(std::move(it))};
        break;
    }
    case Action::TableLine: {
        Item it = one;
        const QTransform inv = one.boxTransform().inverted();
        const QPointF d = inv.map(p) - inv.map(p0);
        const bool col = m_handle < 1000;
        const int i = col ? m_handle : m_handle - 1000;
        QVector<double> &v = col ? it.cols : it.rows;
        const double f = col ? d.x() / it.rect.width() : d.y() / it.rect.height();
        const double m = std::clamp(f, -v[i] + 0.015, v[i + 1] - 0.015);
        v[i] += m;
        v[i + 1] -= m;
        m_changed = {finalize(std::move(it))};
        break;
    }
    default: break;
    }
    update();
}

void Canvas::endTransform(const Input &in)
{
    const Action a = m_action;
    const int from = m_page;
    ItemList result = m_changed;
    if (result.isEmpty())
        for (const ItemPtr &it : m_sel.items) {
            ItemPtr n = m_xf.isIdentity() ? it : transformed(*it, m_xf);
            result << n;
        }
    const bool changed = result != m_sel.items;
    // Vorschau vergrößerter PDF-Ausschnitte nachschärfen
    for (ItemPtr &it : result)
        if (it->type == ItemType::PdfClip && !m_sel.items.contains(it) && it->rect.width() * 3 > it->image.width() * 1.3 && it->image.width() < 2300)
            it = withClipPreview(it);

    // Auf eine andere Seite gezogen?
    int to = from;
    if (a == Action::Move) {
        const int hit = pageAt(in.pos, true);
        if (hit >= 0 && hit != from) {
            to = hit;
            const QPointF d = (QPointF(originDev(from)) - QPointF(originDev(to))) / m_scale;
            for (ItemPtr &it : result)
                it = transformed(*it, QTransform::fromTranslate(d.x(), d.y()));
        }
    }
    QRectF dirty;
    for (const ItemPtr &it : m_sel.items)
        dirty = dirty.united(it->bounds);
    const ItemList old = m_sel.items;
    m_lifted = false;
    m_shownOf.reset();
    m_selImage = QImage();
    m_changed.clear();
    m_xf = {};
    if (!changed) {
        m_action = Action::None;
        m_tiles.updateItems(shownPage(from), dirty, m_tileScale);
        update();
        // Antippen eines schon ausgewählten Textes oder einer Tabelle öffnet die Eingabe (die Maus nimmt den Doppelklick).
        // Der Tipp, der eine Eingabe gerade beendet hat, öffnet sie nicht gleich wieder; in Tabellen führt er zur nächsten Zelle.
        const ItemPtr one = old.size() == 1 ? old.first() : nullptr;
        const QPointF pt = toPage(from, in.pos);
        const bool onIt = a == Action::Move || ((a == Action::Scale || a == Action::Side) && selectionOutline().containsPoint(pt, Qt::WindingFill));
        const bool table = one && one->type == ItemType::Table;
        if (onIt && in.src != Src::Mouse && one && dist(m_start.pos, in.pos) < 12 * dpr() && (table || (!m_tapEnds && (one->type == ItemType::Text || holdsText(*one))))) {
            if (table)
                editCell(from, one, tableCellAt(*one, pt));
            else
                editText(from, pt, one);
        }
        emit selectionChanged();
        return;
    }
    m_doc->beginGesture();
    if (to == from) {
        ItemList l = m_doc->page(from).items;
        for (int i = 0; i < l.size(); ++i)
            if (const int k = old.indexOf(l[i]); k >= 0)
                l[i] = result[k];
        for (const ItemPtr &it : result)
            dirty = dirty.united(it->bounds);
        m_sel.items = result;
        m_doc->setItems(from, l, dirty);
    } else {
        ItemList l = m_doc->page(from).items;
        l.removeIf([&](const ItemPtr &it) { return old.contains(it); });
        m_doc->setItems(from, l, dirty);
        m_sel.page = m_doc->page(to).id;
        m_sel.items = result;
        m_doc->addItems(to, result);
    }
    m_doc->endGesture();
    m_action = Action::None;
    update();
    emit selectionChanged();
}

void Canvas::deleteSelection()
{
    const int page = selectionPage();
    if (page < 0 || !hasSelection())
        return;
    const ItemList old = m_sel.items;
    QRectF dirty;
    for (const ItemPtr &it : old)
        dirty = dirty.united(it->bounds);
    clearSelection();
    ItemList l = m_doc->page(page).items;
    l.removeIf([&](const ItemPtr &it) { return old.contains(it); });
    m_doc->setItems(page, l, dirty);
}

void Canvas::modifySelection(const std::function<void(Item &)> &f)
{
    const int page = selectionPage();
    if (page < 0 || !hasSelection())
        return;
    ItemList l = m_doc->page(page).items, sel;
    QRectF dirty;
    for (ItemPtr &it : l) {
        if (!m_sel.items.contains(it))
            continue;
        Item c = *it;
        f(c);
        const ItemPtr n = finalize(std::move(c));
        dirty = dirty.united(it->bounds).united(n->bounds);
        it = n;
        sel << n;
    }
    m_sel.items = sel;
    m_doc->setItems(page, l, dirty);
    update();
    emit selectionChanged();
}

void Canvas::raiseSelection(bool front)
{
    const int page = selectionPage();
    if (page < 0)
        return;
    ItemList l = m_doc->page(page).items, sel;
    QRectF dirty;
    l.removeIf([&](const ItemPtr &it) {
        if (!m_sel.items.contains(it))
            return false;
        sel << it;
        dirty = dirty.united(it->bounds);
        return true;
    });
    m_doc->setItems(page, front ? l + sel : sel + l, dirty);
}

// ---------------------------------------------------------------- Zwischenablage

namespace {
struct Clip {
    ItemList items;
    QByteArray token;
};
Clip &clip() // wird mit der Zeichenfläche geleert: PDF-Quellen dürfen das Programmende nicht erleben
{
    static Clip c;
    return c;
}
const char *kMime = "application/x-notizblatt-objekte";
} // namespace

Canvas::~Canvas() { clip() = {}; }

void Canvas::copySelection()
{
    if (!hasSelection())
        return;
    clip().items = m_sel.items;
    clip().token = QByteArray::number(newItemId());
    auto *m = new QMimeData;
    m->setData(kMime, clip().token);
    // Für andere Programme zusätzlich als Bild und Text
    QRectF b;
    QStringList text;
    for (const ItemPtr &it : m_sel.items) {
        b = b.united(it->bounds);
        if (!it->text.isEmpty())
            text << it->text;
    }
    const double s = std::min({3.0, 3000 / std::max(b.width(), 1.0), 3000 / std::max(b.height(), 1.0)});
    QImage img((b.size() * s).toSize().expandedTo({1, 1}), QImage::Format_ARGB32_Premultiplied);
    img.fill(Qt::white);
    QPainter p(&img);
    p.setRenderHint(QPainter::Antialiasing);
    p.scale(s, s);
    p.translate(-b.topLeft());
    for (const ItemPtr &it : m_sel.items)
        paintItem(p, *it);
    p.end();
    m->setImageData(img);
    if (!text.isEmpty())
        m->setText(text.join('\n'));
    QApplication::clipboard()->setMimeData(m);
}

void Canvas::cutSelection()
{
    copySelection();
    deleteSelection();
}

static ItemList cloned(const ItemList &src, const QPointF &d)
{
    ItemList out;
    for (const ItemPtr &it : src) {
        Item c = *transformed(*it, QTransform::fromTranslate(d.x(), d.y()));
        c.id = newItemId();
        out << std::make_shared<const Item>(std::move(c));
    }
    return out;
}

void Canvas::duplicateSelection()
{
    const int page = selectionPage();
    if (page < 0 || !hasSelection())
        return;
    const ItemList n = cloned(m_sel.items, {12, 12});
    m_doc->addItems(page, n);
    select(page, n);
}

void Canvas::paste()
{
    if (!m_doc)
        return;
    const QMimeData *m = QApplication::clipboard()->mimeData();
    if (!m)
        return;
    if (!clip().items.isEmpty() && (m->data(kMime) == clip().token || m->formats().isEmpty())) {
        QRectF b;
        for (const ItemPtr &it : clip().items)
            b = b.united(it->bounds);
        const int page = m_curPage;
        // An dieselbe Stelle, falls sie sichtbar ist, sonst in die Mitte
        const QRectF view(toPage(page, freeDev().topLeft()), toPage(page, freeDev().bottomRight()));
        const QRectF vis = view & m_doc->page(page).rect();
        const QPointF target = vis.contains(b.center() + QPointF(14, 14)) ? b.center() + QPointF(14, 14) : vis.center();
        const ItemList n = cloned(clip().items, target - b.center());
        m_tools->setTool(Tool::Select);
        m_doc->addItems(page, n);
        select(page, n);
        return;
    }
    if (m->hasImage()) {
        QByteArray d;
        QBuffer buf(&d);
        buf.open(QIODevice::WriteOnly);
        qvariant_cast<QImage>(m->imageData()).save(&buf, "PNG");
        insertImage(d);
    } else if (m->hasText()) {
        Item it;
        it.type = ItemType::Text;
        it.text = m->text().left(20000);
        it.color = m_tools->textColor;
        it.fontSize = m_tools->textSize;
        it.family = m_tools->textFamily;
        placeItem(it, QSizeF(260, 20));
    }
}

void Canvas::placeItem(Item it, QSizeF size)
{
    if (!m_doc)
        return;
    const int page = m_curPage;
    const QRectF view(toPage(page, freeDev().topLeft()), toPage(page, freeDev().bottomRight()));
    const QRectF pr = m_doc->page(page).rect(), vis = view & pr;
    const double s = std::min({1.0, vis.width() * 0.8 / size.width(), pr.height() * 0.8 / size.height()});
    if (it.type != ItemType::Text)
        size *= s;
    it.rect = QRectF(vis.center() - QPointF(size.width() / 2, std::min(size.height(), vis.height()) / 2), size);
    ItemPtr p = finalize(std::move(it));
    if (p->type == ItemType::PdfClip)
        p = withClipPreview(p);
    m_tools->setTool(Tool::Select);
    m_doc->addItems(page, {p});
    select(page, {p});
}

bool Canvas::insertImage(const QByteArray &data)
{
    QBuffer buf;
    buf.setData(data);
    buf.open(QIODevice::ReadOnly);
    QImageReader r(&buf);
    r.setAutoTransform(true);
    const QByteArray fmt = r.format();
    const bool turned = r.transformation() != QImageIOHandler::TransformationNone;
    QImage img = r.read();
    if (img.isNull())
        return false;
    Item it;
    it.type = ItemType::Image;
    const bool big = std::max(img.width(), img.height()) > 3200;
    if (big)
        img = img.scaled(3200, 3200, Qt::KeepAspectRatio, Qt::SmoothTransformation);
    if (!big && !turned && (fmt == "jpeg" || fmt == "png")) {
        it.imageData = data;
    } else {
        // Drehung aus den Bilddaten fest einrechnen, riesige Fotos verkleinern
        QBuffer o(&it.imageData);
        o.open(QIODevice::WriteOnly);
        img.save(&o, img.hasAlphaChannel() ? "PNG" : "JPG", img.hasAlphaChannel() ? -1 : 90);
    }
    it.image = img;
    placeItem(it, QSizeF(img.size()) * (72.0 / 110));
    return true;
}

void Canvas::insertPdfObject(const std::shared_ptr<PdfSource> &src, int page)
{
    Item it;
    it.type = ItemType::PdfClip;
    it.clipSrc = src;
    it.clipPage = page;
    it.clipRect = QRectF(QPointF(0, 0), src->info(page).size);
    placeItem(it, it.clipRect.size() * 0.6);
}

// ================================================================ Text

void Canvas::editText(int page, const QPointF &pt, const ItemPtr &existing)
{
    finishEditing();
    m_editPage = page;
    m_editCell = -1;
    if (existing) {
        m_editStyle = *existing;
        m_sel = {m_doc->page(page).id, {existing}};
        m_fresh = false;
        m_editItem = existing;
        m_lifted = false;
        if (existing->type == ItemType::Text) {
            lift(true);
        } else if (existing->text.isEmpty()) { // Form bekommt ihren ersten Text
            m_editStyle.fontSize = m_tools->textSize;
            m_editStyle.family = m_tools->textFamily;
            m_editStyle.bold = m_tools->textBold;
            m_editStyle.italic = m_tools->textItalic;
        }
    } else {
        m_editStyle = {};
        m_editStyle.type = ItemType::Text;
        m_editStyle.color = m_tools->textColor;
        m_editStyle.fontSize = m_tools->textSize;
        m_editStyle.family = m_tools->textFamily;
        m_editStyle.bold = m_tools->textBold;
        m_editStyle.italic = m_tools->textItalic;
        const QRectF r = m_doc->page(page).rect();
        const double w = std::clamp(r.right() - pt.x() - 20, 80.0, 280.0);
        m_editStyle.rect = QRectF(pt.x() - 3, pt.y() - m_editStyle.fontSize * 0.75, w, m_editStyle.fontSize * 1.5);
    }
    auto *ed = new QTextEdit(this);
    m_editor = ed;
    ed->setAttribute(Qt::WA_NoMousePropagation); // Stift und Finger gehören dem Textfeld
    ed->setAcceptRichText(false);
    ed->setPlainText(m_editStyle.text);
    if (m_editStyle.type == ItemType::Shape) {
        QTextOption o = ed->document()->defaultTextOption();
        o.setAlignment(Qt::AlignHCenter);
        ed->document()->setDefaultTextOption(o);
    }
    ed->setFrameShape(QFrame::NoFrame);
    ed->setVerticalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    ed->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    ed->installEventFilter(this);
    connect(ed, &QTextEdit::textChanged, this, [this] {
        placeEditor();
        revealEditor();
    });
    placeEditor();
    ed->show();
    ed->setFocus();
    ed->moveCursor(QTextCursor::End);
    revealEditor();
}

void Canvas::textAt(int page, const QPointF &pt)
{
    const ItemPtr hit = itemAt(page, pt, 6);
    if (hit && hit->type == ItemType::Text)
        editText(page, pt, hit);
    else if (hit && hit->type == ItemType::Table)
        editCell(page, hit, tableCellAt(*hit, pt));
    else if (!writeInShape(page, pt))
        editText(page, pt, nullptr);
}

bool Canvas::writeInShape(int page, const QPointF &pt)
{
    const ItemPtr hit = page >= 0 ? itemAt(page, pt, 6) : nullptr;
    if (!hit || !holdsText(*hit))
        return false;
    if (pageFrame(page, *hit)) // kein Kasten zum Beschriften, darin entstehen freie Textfelder
        return false;
    editText(page, pt, hit);
    return true;
}

void Canvas::editCell(int page, const ItemPtr &table, int cell)
{
    finishEditing();
    m_editPage = page;
    m_editItem = table;
    m_editCell = cell;
    m_editStyle = *table;
    auto *ed = new QTextEdit(this);
    m_editor = ed;
    ed->setAttribute(Qt::WA_NoMousePropagation);
    ed->setAcceptRichText(false);
    ed->setPlainText(table->cells.value(cell));
    ed->setFrameShape(QFrame::NoFrame);
    ed->setVerticalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    ed->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    ed->installEventFilter(this);
    placeEditor();
    ed->show();
    ed->setFocus();
    ed->selectAll();
    revealEditor();
}

void Canvas::placeEditor()
{
    if (!m_editor || !m_doc || m_editPage >= m_rects.size())
        return;
    const double k = dpr();
    QRectF r = m_editStyle.rect;
    double size = m_editStyle.fontSize;
    if (m_editCell >= 0) {
        r = tableCellRect(m_editStyle, m_editCell);
    } else if (m_editStyle.type == ItemType::Shape) {
        // Das Feld wächst aus der Mitte und deckt den bisherigen Text ab
        const QRectF room = shapeTextRect(m_editStyle).adjusted(-3, 0, 3, 0);
        const auto fitted = [&](const QString &t) {
            Item s = m_editStyle;
            s.text = t;
            return std::max(shapeFontSize(s), std::min(s.fontSize, kLeastShapeFont));
        };
        const auto high = [&](const QString &t, double pt) { return textHeight(t, m_editStyle.family, pt, m_editStyle.bold, m_editStyle.italic, room.width()) + 6; };
        size = fitted(m_editor->toPlainText());
        r = room;
        r.setHeight(std::max(high(m_editor->toPlainText(), size), m_editStyle.text.isEmpty() ? 0 : high(m_editStyle.text, fitted(m_editStyle.text))));
        r.moveCenter(room.center());
    } else {
        const double h = textHeight(m_editor->toPlainText(), m_editStyle.family, m_editStyle.fontSize, m_editStyle.bold, m_editStyle.italic,
                                    r.width() - 6) + 6;
        r.setHeight(h);
    }
    const QPointF c = m_editStyle.boxTransform().map(r.center());
    r.moveCenter(c);
    const QRectF d = toDev(m_editPage, r);
    m_editor->setGeometry(QRectF(d.x() / k, d.y() / k, d.width() / k, d.height() / k).toAlignedRect().adjusted(-1, -1, 2, 3));
    const double pad = 3 * m_scale / k;
    const QFont f = [&] {
        QFont x(m_editStyle.family == "Serif" ? "Noto Serif" : m_editStyle.family == "Mono" ? "DejaVu Sans Mono" : "Noto Sans");
        x.setPixelSize(std::max(4, m_editStyle.type == ItemType::Shape ? qFloor(size * m_scale / k) : qRound(size * m_scale / k)));
        x.setBold(m_editStyle.bold);
        x.setItalic(m_editStyle.italic);
        return x;
    }();
    if (m_editor->font() != f || m_editor->property("pad").toDouble() != pad) {
        m_editor->setProperty("pad", pad);
        m_editor->setFont(f);
        m_editor->document()->setDocumentMargin(pad);
        const QColor col = m_editStyle.color;
        m_editor->setStyleSheet(QStringLiteral("QTextEdit{background:rgba(255,255,255,240);color:%1;border:2px solid %3;border-radius:3px;font-size:%2px;font-family:\"%4\";padding:0;}")
                                    .arg(col.name()).arg(f.pixelSize()).arg(theme::accents()[theme::accent()].light.name(), f.family()));
    }
}

void Canvas::revealEditor()
{
    if (!m_editor)
        return;
    const QRectF f = freeDev().adjusted(0, 12 * dpr(), 0, -12 * dpr());
    const QRect g = m_editor->geometry(), c = m_editor->cursorRect().translated(g.topLeft());
    // ganz zeigen, wenn es passt, sonst wenigstens die Schreibmarke
    const double top = (g.height() * dpr() <= f.height() ? g.top() : c.top()) * dpr(), bottom = (g.height() * dpr() <= f.height() ? g.bottom() : c.bottom()) * dpr();
    if (bottom > f.bottom())
        scrollBy({0, bottom - f.bottom()});
    else if (top < f.top())
        scrollBy({0, top - f.top()});
}

void Canvas::finishEditing()
{
    if (!m_editor)
        return;
    QTextEdit *ed = m_editor;
    m_editor = nullptr;
    const QString text = ed->toPlainText();
    ed->removeEventFilter(this);
    ed->hide();
    ed->deleteLater();
    setFocus();
    const ItemPtr old = m_editItem;
    const int cell = m_editCell;
    m_editItem.reset();
    m_editCell = -1;
    if (m_lifted)
        lift(false);
    if (!m_doc || m_editPage >= m_doc->pageCount())
        return;
    ItemList l = m_doc->page(m_editPage).items;
    const int at = old ? int(l.indexOf(old)) : -1;
    if (cell >= 0) {
        if (at < 0 || old->cells.value(cell) == text)
            return;
        Item t = *old;
        while (t.cells.size() < t.cols.size() * t.rows.size())
            t.cells << QString();
        t.cells[cell] = text;
        l[at] = finalize(std::move(t));
        const bool selected = m_sel.items.contains(old);
        const ItemPtr n = l[at];
        if (selected)
            m_sel.items = {n};
        m_doc->setItems(m_editPage, l, old->bounds.united(n->bounds));
        return;
    }
    if (at >= 0 && old->type == ItemType::Shape) {
        if (text != old->text && !(text.trimmed().isEmpty() && old->text.isEmpty())) {
            Item t = m_editStyle;
            t.text.clear();
            const ItemPtr n = withShapeText(std::move(t), text);
            l[at] = n;
            m_sel.items = {n};
            m_doc->setItems(m_editPage, l, old->bounds.united(n->bounds));
        }
        emit selectionChanged();
        return;
    }
    if (at >= 0) {
        if (text.trimmed().isEmpty()) {
            m_sel = {};
            l.removeAt(at);
            m_doc->setItems(m_editPage, l, old->bounds);
            emit selectionChanged();
            return;
        }
        if (text == old->text)
            return;
        Item t = *old;
        t.text = text;
        const ItemPtr n = finalize(std::move(t));
        l[at] = n;
        m_sel.items = {n};
        m_doc->setItems(m_editPage, l, old->bounds.united(n->bounds));
        emit selectionChanged();
        return;
    }
    if (text.trimmed().isEmpty())
        return;
    Item t = m_editStyle;
    t.id = 0;
    t.text = text;
    m_doc->addItems(m_editPage, {finalize(std::move(t))});
}

void Canvas::storeEditing()
{
    if (!m_editor || !m_doc)
        return;
    const QString text = m_editor->toPlainText();
    if (m_editItem ? text == (m_editCell >= 0 ? m_editItem->cells.value(m_editCell) : m_editItem->text) : text.trimmed().isEmpty())
        return; // nichts Neues
    const QTextCursor c = m_editor->textCursor();
    const int page = m_editPage, cell = m_editCell, pos = c.position(), anchor = c.anchor();
    const ItemList before = m_doc->page(page).items;
    const int at = m_editItem ? int(before.indexOf(m_editItem)) : int(before.size()); // Neues kommt ans Ende
    const qsizetype least = m_editItem ? before.size() : before.size() + 1;
    finishEditing();
    const ItemList &now = m_doc->page(page).items;
    if (at < 0 || now.size() < least)
        return; // leeres Textfeld, das ist jetzt weg
    if (cell >= 0)
        editCell(page, now[at], cell);
    else
        editText(page, now[at]->rect.center(), now[at]);
    QTextCursor t(m_editor->document());
    const int end = m_editor->document()->characterCount() - 1;
    t.setPosition(std::min(anchor, end));
    t.setPosition(std::min(pos, end), QTextCursor::KeepAnchor);
    m_editor->setTextCursor(t);
    emit selectionChanged(); // Leiste ausblenden
}

bool Canvas::eventFilter(QObject *o, QEvent *e)
{
    if (o == m_editor && e->type() == QEvent::KeyPress) {
        auto *k = static_cast<QKeyEvent *>(e);
        if (k->key() == Qt::Key_Escape || (k->key() == Qt::Key_Return && (k->modifiers() & Qt::ControlModifier))) {
            finishEditing();
            return true;
        }
        if (m_editCell >= 0 && (k->key() == Qt::Key_Tab || k->key() == Qt::Key_Backtab)) {
            const int page = m_editPage, id = m_editCell + (k->key() == Qt::Key_Tab ? 1 : -1);
            const quint64 item = m_editItem->id;
            finishEditing();
            for (const ItemPtr &it : m_doc->page(page).items)
                if (it->id == item && id >= 0 && id < it->cols.size() * it->rows.size())
                    editCell(page, it, id);
            return true;
        }
    }
    return QWidget::eventFilter(o, e);
}

// Buchstaben, Ziffern und Zeichen, aber keine Kürzel mit Strg. AltGr meldet Windows als Strg+Alt.
static bool typesText(const QKeyEvent *e)
{
    const QString t = e->text();
    const auto m = e->modifiers() & (Qt::ControlModifier | Qt::AltModifier | Qt::MetaModifier);
    return !t.isEmpty() && !t[0].isSpace() && (t[0].isPrint() || t[0].isHighSurrogate()) && (!m || m == (Qt::ControlModifier | Qt::AltModifier));
}

void Canvas::placeShape(const ItemPtr &it)
{
    m_doc->addItems(m_page, {it});
    if (m_tools->tool() == Tool::Shape && it->isBox())
        return select(m_page, {it}, true);
    m_placed = {m_doc->page(m_page).id, {it}};
    setFocus();
}

ItemPtr Canvas::typeTarget(int *page) const
{
    const Selection &s = hasSelection() ? m_sel : m_placed;
    if (!m_doc || m_editor || m_action != Action::None || s.items.size() != 1 || !holdsText(*s.items[0]))
        return nullptr;
    const int i = m_doc->indexOf(s.page);
    if (i < 0 || !m_doc->page(i).items.contains(s.items[0]))
        return nullptr; // inzwischen rückgängig gemacht
    if (page)
        *page = i;
    return s.items[0];
}

void Canvas::keyPressEvent(QKeyEvent *e)
{
    int page = 0;
    const ItemPtr it = typesText(e) ? typeTarget(&page) : nullptr;
    if (!it)
        return QWidget::keyPressEvent(e);
    editText(page, it->rect.center(), it);
    m_editor->insertPlainText(e->text());
    emit selectionChanged(); // Leiste ausblenden
}

// ================================================================ Textmarkierung

void Canvas::updateTextMark(const QPointF &pt)
{
    if (!m_text)
        return;
    const int c = m_text->nearestChar(pt);
    if (c >= 0 && c != m_textTo) {
        m_textTo = c;
        update();
    }
}

// ================================================================ Werkzeuge

// Werkzeuge, die eine Auswahl anfassen, statt darüber zu schreiben
static bool grabs(Tool t) { return t == Tool::Select || t == Tool::Hand || t == Tool::Shape; }

Canvas::Grab Canvas::grabAt(const QPointF &dev, Src src) const
{
    const int page = selectionPage();
    if (page < 0 || !hasSelection())
        return {};
    const double k = dpr(), grab = (src == Src::Finger ? 28 : 18) * k;
    const QPolygonF o = pageToDev(page).map(selectionOutline());
    const bool within = !singleLine() && o.containsPoint(dev, Qt::WindingFill);
    // Neben einer frischen Form beginnt oft die nächste. In kleinen Kästen bleibt die Mitte zum Schieben und Beschriften frei.
    double bd = m_fresh ? (src == Src::Finger ? 20 : 12) * k : grab;
    if (within)
        bd = std::clamp(std::min(dist(o[0], o[1]), dist(o[1], o[2])) / 4, 8 * k, bd);
    int best = HNone;
    for (const auto &h : handles())
        if (const double d = dist(h.second, dev); d < bd) {
            bd = d;
            best = h.first;
        }
    if (singleBox() && m_sel.items[0]->type == ItemType::Table) {
        const Item &t = *m_sel.items[0];
        const QTransform x = t.boxTransform() * pageToDev(page);
        double c = 0;
        for (int i = 0; i + 1 < t.cols.size(); ++i) {
            c += t.cols[i];
            if (dist(x.map(QPointF(t.rect.x() + c * t.rect.width(), t.rect.top())), dev) < grab)
                return {Action::TableLine, i};
        }
        c = 0;
        for (int i = 0; i + 1 < t.rows.size(); ++i) {
            c += t.rows[i];
            if (dist(x.map(QPointF(t.rect.left(), t.rect.y() + c * t.rect.height())), dev) < grab)
                return {Action::TableLine, 1000 + i};
        }
    }
    if (best != HNone)
        return {best == HRotate ? Action::Rotate : best >= HP0 ? Action::Endpoint : best >= HTop ? Action::Side : Action::Scale, best};
    if (m_fresh)
        return {};
    // Im Rahmen um die halbe Seite schiebt „Schieben“ weiter das Papier und „Formen“ zeichnet hinein, nur seine Linie fasst ihn an
    const bool line = singleLine() || (m_tools->tool() != Tool::Select && m_sel.items.size() == 1 && pageFrame(page, *m_sel.items[0]));
    const QRectF b = o.boundingRect().adjusted(-6 * k, -6 * k, 6 * k, 6 * k);
    const bool inside = line ? m_sel.items[0]->hit(toPage(page, dev), 9 * k / m_scale)
                             : (within || (std::min(b.width(), b.height()) < 40 * k && b.contains(dev)));
    return {inside ? Action::Move : Action::None, HNone};
}

bool Canvas::grabSelection(const Input &in)
{
    const Grab g = grabAt(in.pos, in.src);
    if (g.action != Action::None)
        beginTransform(in, g.action, g.handle);
    return g.action != Action::None;
}

Qt::CursorShape Canvas::grabCursor(const Grab &g) const
{
    if (g.action == Action::Rotate)
        return Qt::PointingHandCursor;
    if (g.action == Action::TableLine)
        return g.handle < 1000 ? Qt::SplitHCursor : Qt::SplitVCursor;
    if (g.action != Action::Scale && g.action != Action::Side)
        return Qt::SizeAllCursor;
    // Pfeil in Zugrichtung, auch bei gedrehten Formen
    const QPolygonF o = selectionOutline();
    const QPointF c = (o[0] + o[2]) / 2;
    const QPointF h = g.action == Action::Scale ? o[g.handle] : (o[g.handle - HTop] + o[(g.handle - HTop + 1) % 4]) / 2;
    if (g.action == Action::Scale) { // flache Kästen: Die Ecke zieht trotzdem schräg
        const QPointF x = o[1] - o[0], y = o[3] - o[0], d = h - c;
        const double turn = qRadiansToDegrees(std::atan2(x.y(), x.x()));
        const bool down = (QPointF::dotProduct(d, x) > 0) == (QPointF::dotProduct(d, y) > 0);
        const int q = (qRound((turn + (down ? 45 : 135)) / 45) % 4 + 4) % 4;
        return q == 0 ? Qt::SizeHorCursor : q == 1 ? Qt::SizeFDiagCursor : q == 2 ? Qt::SizeVerCursor : Qt::SizeBDiagCursor;
    }
    const int q = (qRound(qRadiansToDegrees(std::atan2(h.y() - c.y(), h.x() - c.x())) / 45) % 4 + 4) % 4;
    return q == 0 ? Qt::SizeHorCursor : q == 1 ? Qt::SizeFDiagCursor : q == 2 ? Qt::SizeVerCursor : Qt::SizeBDiagCursor;
}

void Canvas::press(const Input &in, Tool tool, bool grab)
{
    m_fling.stop();
    m_placed = {};
    m_tapSelects = grab; // gilt für Maus und Stift, den Finger wertet touchEnded aus
    if (!m_doc)
        return;
    m_tapEnds = m_editor;
    if (m_editor) {
        finishEditing();
        if (tool == Tool::Text)
            return; // erster Klick daneben beendet nur die Eingabe
    }
    m_start = m_last = in;
    m_actionSrc = in.src;
    // Langes Drücken: Finger überall, Stift nur beim Auswählen (sonst wird geschrieben)
    if (in.src == Src::Finger || (in.src == Src::Pen && tool == Tool::Select))
        m_long.start();
    // Der Finger rollt auch von hier aus weiter, erst das Antippen legt eine Seite an
    if (in.src != Src::Finger && addButton().contains(in.pos)) {
        emit addPageRequested();
        return;
    }
    if (grab && hasSelection() && grabSelection(in))
        return;
    const int page = pageAt(in.pos, tool == Tool::Select || tool == Tool::Snip);
    if (tool == Tool::Hand) { // auch zwischen den Seiten und am Rand
        m_action = Action::Pan;
        m_vel = {};
        m_track = {{in.time, {}}};
        return;
    }
    if (page < 0) {
        clearSelection();
        return;
    }
    m_page = page;
    const QPointF pt = toPage(page, in.pos);
    switch (tool) {
    case Tool::Pen:
        clearSelection();
        beginStroke(in, page);
        break;
    case Tool::Eraser:
        clearSelection();
        m_action = Action::Erase;
        m_doc->beginGesture();
        eraseAt(in.pos, in.pos);
        break;
    case Tool::Select:
        clearSelection();
        m_action = Action::Lasso;
        m_lasso = QPolygonF({in.pos});
        break;
    case Tool::Snip:
        m_action = Action::SnipDrag;
        m_lasso = QPolygonF({in.pos});
        break;
    case Tool::Shape:
        clearSelection();
        m_action = Action::ShapeDrag;
        m_liveOpacity = 1;
        m_liveMultiply = false;
        break;
    case Tool::Text: textAt(page, pt); break;
    case Tool::TextMark: {
        const PageState &s = m_doc->page(page);
        m_text = s.src ? s.src->text(s.srcPage, s.rot) : nullptr;
        m_textFrom = m_text ? m_text->nearestChar(pt, 14) : -1;
        m_textTo = m_textFrom;
        if (m_textFrom < 0) {
            emit message(m_text && !m_text->text.isEmpty() ? tr("Hier ist kein Text.") : tr("Diese Seite enthält keinen auswählbaren Text."));
            return;
        }
        m_action = Action::TextMark;
        update();
        break;
    }
    default: break;
    }
}

void Canvas::longPress()
{
    if (!m_doc || (m_action != Action::Pan && m_action != Action::Lasso && m_action != Action::Move) || m_fingers.size() > 1 || dist(m_start.pos, m_last.pos) > 10 * dpr())
        return;
    const bool onSelection = m_action == Action::Move;
    const Input at = m_last;
    m_lasso.clear();
    m_action = Action::None;
    if (m_lifted)
        lift(false);
    m_touchBlocked = true; // das Loslassen gehört nicht mehr dazu
    const int i = pageAt(at.pos, false);
    if (!onSelection && i >= 0)
        if (const ItemPtr it = itemAt(i, toPage(i, at.pos), 8 * dpr() / m_scale)) {
            if (m_tools->tool() != Tool::Hand)
                m_tools->setTool(Tool::Select);
            select(i, {it});
            return; // die Leiste an der Auswahl bietet alles Weitere
        }
    update();
    emit selectionChanged();
    emit contextMenuRequested((at.pos / dpr()).toPoint());
}

void Canvas::move(const Input &in)
{
    if (m_long.isActive() && dist(m_start.pos, in.pos) > 10 * dpr())
        m_long.stop();
    switch (m_action) {
    case Action::Stroke:
        if (dist(in.pos, m_holdPos) > 4 * dpr()) {
            m_holdPos = in.pos;
            if (m_hold.isActive())
                m_hold.start();
        }
        if (m_recognized) {
            // Linie folgt dem Stift weiter
            if (m_liveItem->pts.size() == 2) {
                Item it = *m_liveItem;
                const QPointF p = toPage(m_page, in.pos), a = it.pts[0].pos();
                QPointF q = p;
                if (std::abs(q.y() - a.y()) < 0.04 * std::abs(q.x() - a.x()))
                    q.setY(a.y());
                else if (std::abs(q.x() - a.x()) < 0.04 * std::abs(q.y() - a.y()))
                    q.setX(a.x());
                it.pts[1].x = float(q.x());
                it.pts[1].y = float(q.y());
                m_liveItem = finalize(std::move(it));
                redrawLive();
            }
        } else {
            addStrokePoint(in, false);
        }
        break;
    case Action::Erase: eraseAt(m_last.pos, in.pos); break;
    case Action::Lasso:
    case Action::SnipDrag:
        if (dist(m_lasso.last(), in.pos) > 2) {
            m_lasso << in.pos;
            update();
        }
        break;
    case Action::ShapeDrag: {
        const QPointF a = toPage(m_page, m_start.pos);
        QPointF b = toPage(m_page, in.pos);
        Item it;
        it.type = ItemType::Shape;
        it.shape = m_tools->shape;
        it.color = m_tools->shapeColor;
        it.fill = isLineShape(it.shape) ? QColor(0, 0, 0, 0) : m_tools->shapeFill;
        it.width = m_tools->shapeWidth;
        it.dash = m_tools->shapeDash;
        if (isLineShape(it.shape)) {
            const QPointF d = b - a;
            if (std::abs(d.y()) < 0.045 * std::abs(d.x()))
                b.setY(a.y());
            else if (std::abs(d.x()) < 0.045 * std::abs(d.y()))
                b.setX(a.x());
            it.pts = {{float(a.x()), float(a.y()), 0.5f}, {float(b.x()), float(b.y()), 0.5f}};
        } else {
            QPointF d = b - a;
            const double m = std::max(std::abs(d.x()), std::abs(d.y()));
            // nahezu gleichseitig rastet ein, mit Umschalt immer
            if ((in.mods & Qt::ShiftModifier) || std::abs(std::abs(d.x()) - std::abs(d.y())) < 0.05 * m)
                d = QPointF(std::copysign(m, d.x()), std::copysign(m, d.y()));
            it.rect = QRectF(a, a + d).normalized();
        }
        m_liveItem = finalize(std::move(it));
        redrawLive();
        break;
    }
    case Action::TextMark: updateTextMark(toPage(m_page, in.pos)); break;
    case Action::Pan: {
        const QPointF d = m_last.pos - in.pos;
        trackPan(d, in.time);
        scrollBy(d);
        break;
    }
    case Action::None: break;
    default:
        if (!m_dragging && dist(m_start.pos, in.pos) < (in.src == Src::Mouse ? 3 : in.src == Src::Pen ? 6 : 10) * dpr())
            break;
        m_dragging = true;
        updateTransform(in);
    }
    m_last = in;
}

void Canvas::release(const Input &in)
{
    const Action a = m_action;
    const double k = dpr();
    m_long.stop();
    switch (a) {
    case Action::Stroke:
        if (!m_recognized)
            addStrokePoint(in, true);
        endStroke();
        break;
    case Action::Erase:
        m_action = Action::None;
        m_doc->endGesture();
        update();
        break;
    case Action::Lasso:
        m_action = Action::None;
        finishLasso();
        break;
    case Action::SnipDrag: {
        m_action = Action::None;
        const QRectF d = QRectF(m_lasso.first(), m_lasso.last()).normalized();
        m_lasso.clear();
        update();
        const PageState &s = m_doc->page(m_page);
        const QRectF r = QRectF(toPage(m_page, d.topLeft()), toPage(m_page, d.bottomRight())) & s.baseRect();
        if (d.width() < 8 * k || d.height() < 8 * k)
            break;
        if (s.blank || !s.src || r.isEmpty()) {
            emit message(tr("Ausschnitte gehen nur aus PDF-Seiten. Notizen verschiebst du mit dem Auswahlwerkzeug."));
            break;
        }
        std::shared_ptr<PdfSource> src = s.src;
        QRectF cr = r;
        if (s.rot) // Ausschnitt in den Koordinaten der ungedrehten Seite
            cr = PdfSource::rotation(src->info(s.srcPage).size, s.rot).inverted().mapRect(r);
        Item it;
        it.type = ItemType::PdfClip;
        it.clipSrc = src;
        it.clipPage = s.srcPage;
        it.clipRect = cr;
        it.angle = s.rot;
        it.rect = QRectF(QPointF(0, 0), cr.size());
        it.rect.moveCenter(r.center() + QPointF(16, 16));
        const ItemPtr p = withClipPreview(finalize(std::move(it)));
        m_tools->setTool(Tool::Select);
        m_doc->addItems(m_page, {p});
        select(m_page, {p});
        copySelection();
        emit message(tr("Ausschnitt kopiert: hier verschieben oder woanders einfügen."));
        break;
    }
    case Action::ShapeDrag: {
        m_action = Action::None;
        const ItemPtr it = m_liveItem;
        m_liveItem.reset();
        const bool tap = dist(m_start.pos, in.pos) <= 6 * k;
        if (it && !tap)
            placeShape(it);
        clearLive();
        if (tap) { // Antippen wählt aus, dann ändern die Griffe die Größe und ein Doppelklick den Text
            if (const ItemPtr old = tapTarget(m_page, toPage(m_page, in.pos), 6 * k / m_scale))
                select(m_page, {old});
        }
        break;
    }
    case Action::TextMark: {
        m_action = Action::None;
        if (m_textFrom == m_textTo) { // Antippen markiert das Wort
            const auto w = m_text->wordAt(m_textFrom);
            m_textFrom = w.first;
            m_textTo = w.second;
        }
        const int f = std::min(m_textFrom, m_textTo), t = std::max(m_textFrom, m_textTo);
        const QString s = m_text->text.mid(f, t - f + 1);
        if (m_tools->markCopyOnly) {
            QApplication::clipboard()->setText(s);
            emit textCopied(s);
        } else {
            Item it;
            it.type = ItemType::TextMark;
            it.mark = m_tools->markKind;
            it.color = m_tools->markColor;
            it.quads = m_text->quads(f, t);
            if (!it.quads.isEmpty())
                m_doc->addItems(m_page, {finalize(std::move(it))});
        }
        update();
        break;
    }
    case Action::Pan:
        m_action = Action::None;
        if (dist(m_start.pos, in.pos) >= 6 * k) {
            startFling(in.time);
            break;
        }
        if (m_tapSelects) {
            const int i = pageAt(in.pos, false);
            if (const ItemPtr it = i >= 0 ? tapTarget(i, toPage(i, in.pos), 6 * k / m_scale) : nullptr) {
                select(i, {it});
                break;
            }
            clearSelection();
        }
        followLink(in.pos);
        break;
    case Action::None: break;
    default: endTransform(in);
    }
}

void Canvas::cancelAction()
{
    m_hold.stop();
    m_long.stop();
    const Action a = m_action;
    if (a == Action::None)
        return;
    m_action = Action::None;
    m_liveItem.reset();
    m_lasso.clear();
    m_changed.clear();
    m_xf = {};
    clearLive();
    if (a == Action::Erase && m_doc)
        m_doc->endGesture();
    if (m_lifted && !m_editor)
        lift(false);
    update();
}

bool Canvas::followLink(const QPointF &dev)
{
    const int i = pageAt(dev, false);
    if (i < 0)
        return false;
    const PageState &s = m_doc->page(i);
    if (!s.src || s.blank)
        return false;
    for (const PageLink &l : s.src->links(s.srcPage, s.rot)) {
        if (!l.rect.contains(toPage(i, dev)))
            continue;
        if (!l.uri.isEmpty()) {
            QDesktopServices::openUrl(QUrl(l.uri));
            return true;
        }
        for (int k = 0; k < m_doc->pageCount(); ++k)
            if (m_doc->page(k).src == s.src && m_doc->page(k).srcPage == l.page) {
                goToPage(k, l.y);
                return true;
            }
    }
    return false;
}

// ================================================================ Ereignisse

void Canvas::penLeft()
{
    m_hoverOn = false;
    update();
}

void Canvas::hover(const QPointF &dev, bool pen)
{
    // Nicht jedes System meldet, wenn der Stift weggeht: ohne neue Ereignisse blendet der Zeiger selbst aus
    if (pen)
        m_hoverEnd.start(700);
    else
        m_hoverEnd.stop();
    const Tool t = m_tools->tool();
    const double r = (t == Tool::Eraser ? m_tools->eraserSize / 2 : std::max(3.0, m_tools->pen().width * m_scale / dpr() / 2)) * dpr() + 4 * dpr();
    updateDev(QRectF(m_hover.x() - r, m_hover.y() - r, 2 * r, 2 * r));
    m_hover = dev;
    m_hoverOn = true;
    m_hoverPen = pen;
    updateDev(QRectF(dev.x() - r, dev.y() - r, 2 * r, 2 * r));
    updateCursor();
}

void Canvas::updateCursor()
{
    if (m_action != Action::None)
        return; // beim Ziehen bleibt der Zeiger, wie er ist
    const Tool t = m_tools->tool();
    const Grab g = grabs(t) && !m_editor ? grabAt(m_hover, m_hoverPen ? Src::Pen : Src::Mouse) : Grab{};
    // Der echte Stift zeigt selbst, wo er ist: ihm genügt der Punkt auf dem Blatt
    const QCursor c = g.action != Action::None ? QCursor(grabCursor(g))
                      : t == Tool::Pen || t == Tool::Eraser ? (m_hoverPen ? QCursor(Qt::BlankCursor) : toolCursor())
                      : t == Tool::Hand                  ? QCursor(Qt::OpenHandCursor)
                      : t == Tool::Text || t == Tool::TextMark ? QCursor(Qt::IBeamCursor)
                      : t == Tool::Select ? QCursor(Qt::ArrowCursor) : QCursor(Qt::CrossCursor);
    if (cursor() != c)
        setCursor(c);
}

// Kräftig, in der Farbe des Stifts und mit dunklem und hellem Rand, damit man ihn auf jedem Papier
// wiederfindet. Die Spitze liegt genau dort, wo geschrieben oder radiert wird.
const QCursor &Canvas::toolCursor()
{
    const bool eraser = m_tools->tool() == Tool::Eraser;
    const QColor color = eraser ? QColor(0xF4, 0x8F, 0xB1) : QColor(m_tools->pen().color.rgb());
    const double k = dpr();
    if (const std::tuple now{m_tools->tool(), color.rgb(), k}; std::exchange(m_toolCursorFor, now) == now)
        return m_toolCursor;

    QPixmap pm(QSize(32, 32) * k);
    pm.setDevicePixelRatio(k);
    pm.fill(Qt::transparent);
    const QPoint tip = eraser ? QPoint(8, 24) : QPoint(4, 28);
    const QColor ink(0x1E, 0x24, 0x30);
    {
        QPainter p(&pm);
        p.setRenderHint(QPainter::Antialiasing);
        p.translate(tip);
        p.rotate(-45); // liegend gezeichnet, die Spitze im Nullpunkt
        QPainterPath body;
        if (eraser)
            body.addRoundedRect(QRectF(0, -5.5, 22, 11), 2.5, 2.5);
        else
            body.addPolygon(QPolygonF{{0, 0}, {8, -4}, {28, -4}, {28, 4}, {8, 4}, {0, 0}});
        p.strokePath(body, QPen(Qt::white, 5, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
        p.strokePath(body, QPen(ink, 2.4, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
        p.fillPath(body, eraser ? QColor(Qt::white) : color);
        p.setPen(Qt::NoPen);
        if (eraser) {
            p.setClipRect(QRectF(0, -6, 10, 12));
            p.fillPath(body, color);
        } else {
            p.setBrush(Qt::white);
            p.drawPolygon(QPolygonF{{0, 0}, {8, -4}, {8, 4}});
            p.setBrush(color);
            p.drawPolygon(QPolygonF{{0, 0}, {3.6, -1.8}, {3.6, 1.8}});
        }
    }
    // X11 nimmt den Treffpunkt in Bildpunkten, Windows und Wayland rechnen ihn selbst um
    const QPoint hot = QGuiApplication::platformName() == "xcb" ? (QPointF(tip) * k).toPoint() : tip;
    m_toolCursor = QCursor(pm, hot.x(), hot.y());
    return m_toolCursor;
}

void Canvas::leaveEvent(QEvent *)
{
    m_hoverOn = false;
    update();
}

void Canvas::tabletEvent(QTabletEvent *e)
{
    if (!penActive())
        undoPalm();
    penClock().start();
    // Der Stift hat Vorrang: laufende Fingergesten abbrechen
    if (m_actionSrc == Src::Finger && m_action != Action::None)
        cancelAction();
    m_touchBlocked = !m_fingers.isEmpty();
    Input in;
    in.pos = e->position() * dpr();
    in.pressure = e->pressure();
    in.src = Src::Pen;
    in.mods = e->modifiers();
    in.time = e->timestamp();
    e->accept();
    const bool eraserEnd = e->pointerType() == QPointingDevice::PointerType::Eraser;
    const bool barrel = e->buttons() & (Qt::RightButton | Qt::MiddleButton);
    hover(in.pos, true);
    switch (e->type()) {
    case QEvent::TabletPress:
        // Stifttaste in der Luft oder zweite Taste während des Strichs: noch kein Aufsetzen
        if (m_action != Action::None || !(e->buttons() & Qt::LeftButton))
            return;
        setFocus();
        {
            const Tool t = eraserEnd ? Tool::Eraser : barrel ? m_tools->barrelTool : m_tools->tool();
            press(in, t, t == Tool::Select || (grabs(t) && !barrel));
        }
        break;
    case QEvent::TabletMove:
        if (m_action != Action::None)
            move(in);
        break;
    case QEvent::TabletRelease:
        if (m_action != Action::None && !(e->buttons() & Qt::LeftButton))
            release(in);
        break;
    default: break;
    }
}

void Canvas::mousePressEvent(QMouseEvent *e)
{
    if (e->source() != Qt::MouseEventNotSynthesized || (penActive() && m_actionSrc == Src::Pen))
        return; // von Stift oder Finger erzeugt
    if (e->button() == Qt::RightButton) {
        const int i = m_doc ? pageAt(e->position() * dpr(), false) : -1;
        if (i >= 0 && !hasSelection())
            if (const ItemPtr it = itemAt(i, toPage(i, e->position() * dpr()), 5 * dpr() / m_scale)) {
                if (m_tools->tool() != Tool::Hand)
                    m_tools->setTool(Tool::Select);
                select(i, {it});
            }
        emit contextMenuRequested(e->pos());
        return;
    }
    Input in{e->position() * dpr(), -1, Src::Mouse, e->modifiers(), quint64(e->timestamp())};
    const bool middle = e->button() == Qt::MiddleButton;
    const Tool t = middle ? Tool::Hand : m_tools->tool();
    press(in, t, !middle && grabs(t));
}

void Canvas::mouseMoveEvent(QMouseEvent *e)
{
    if (e->source() != Qt::MouseEventNotSynthesized)
        return;
    const Input in{e->position() * dpr(), -1, Src::Mouse, e->modifiers(), quint64(e->timestamp())};
    // X11 schiebt nach Stift und Finger den Mauszeiger hinterher: der soll keinen Punkt hinterlassen
    const bool echo = (penClock().isValid() && penClock().elapsed() < 1200) || (m_touchClock.isValid() && m_touchClock.elapsed() < 2500);
    if (!echo || m_action != Action::None)
        hover(in.pos, false);
    if (m_action != Action::None && m_actionSrc == Src::Mouse)
        move(in);
}

void Canvas::mouseReleaseEvent(QMouseEvent *e)
{
    if (e->source() != Qt::MouseEventNotSynthesized || m_action == Action::None || m_actionSrc != Src::Mouse)
        return;
    release({e->position() * dpr(), -1, Src::Mouse, e->modifiers(), quint64(e->timestamp())});
}

void Canvas::mouseDoubleClickEvent(QMouseEvent *e)
{
    if (!m_doc)
        return;
    const QPointF dev = e->position() * dpr();
    const int i = pageAt(dev, false);
    if (i >= 0 && e->button() == Qt::LeftButton && grabs(m_tools->tool())) {
        const ItemPtr it = tapTarget(i, toPage(i, dev), 3);
        if (it && (it->type == ItemType::Text || holdsText(*it))) {
            cancelAction();
            return editText(i, toPage(i, dev), it);
        }
        if (it && it->type == ItemType::Table) {
            cancelAction();
            return editCell(i, it, tableCellAt(*it, toPage(i, dev)));
        }
    }
    mousePressEvent(e);
}

void Canvas::wheelEvent(QWheelEvent *e)
{
    m_fling.stop();
    if (e->modifiers() & Qt::ControlModifier) {
        setScale(m_scale * std::pow(1.0015, e->angleDelta().y()), e->position() * dpr());
    } else {
        QPointF d = e->pixelDelta().isNull() ? QPointF(e->angleDelta()) * 0.9 : QPointF(e->pixelDelta());
        if (e->modifiers() & Qt::ShiftModifier)
            d = QPointF(d.y(), d.x());
        scrollBy(-d * dpr());
    }
    e->accept();
}

bool Canvas::event(QEvent *e)
{
    switch (e->type()) {
    case QEvent::TouchBegin:
    case QEvent::TouchUpdate:
    case QEvent::TouchEnd:
    case QEvent::TouchCancel: touch(static_cast<QTouchEvent *>(e)); return true;
    case QEvent::NativeGesture: {
        auto *g = static_cast<QNativeGestureEvent *>(e);
        if (g->gestureType() == Qt::ZoomNativeGesture) {
            setScale(m_scale * (1 + g->value()), g->position() * dpr());
            return true;
        }
        break;
    }
    case QEvent::ShortcutOverride: // P, E, 1 … sind hier Text und keine Kürzel
        if (typesText(static_cast<QKeyEvent *>(e)) && typeTarget()) {
            e->accept();
            return true;
        }
        break;
    case QEvent::DevicePixelRatioChange:
        m_live = QImage();
        if (m_fit)
            fitWidth();
        break;
    default: break;
    }
    return QWidget::event(e);
}

// Weg der letzten Augenblicke merken. Mehrere Meldungen können dieselbe Zeit tragen, wenn das
// Zeichnen gerade dauerte: deshalb zählt der Weg über eine Spanne, nicht der letzte Schritt.
void Canvas::trackPan(const QPointF &d, quint64 time)
{
    const QPointF at = (m_track.isEmpty() ? QPointF() : m_track.last().pos) + d;
    if (!m_track.isEmpty() && m_track.last().time == time)
        m_track.last().pos = at;
    else
        m_track << PanStep{time, at};
    while (m_track.size() > 2 && time - m_track[1].time > 90)
        m_track.removeFirst();
}

void Canvas::startFling(quint64 time)
{
    constexpr double kSlow = 150, kFast = 6500; // Punkte pro Sekunde
    if (m_track.size() < 2 || time - m_track.last().time > 60)
        return;
    const double dt = std::max<double>(40, double(m_track.last().time - m_track.first().time)) / 1000;
    m_vel = (m_track.last().pos - m_track.first().pos) / dt;
    // Der Bildschirm verliert den Finger manchmal kurz: der Rest des Wischens bremst nicht ab
    if (time - m_touchBegin < 150 && QPointF::dotProduct(m_vel, m_resumeVel) > 0 && dist(m_resumeVel, {}) > dist(m_vel, {}))
        m_vel = m_resumeVel;
    const double v = dist(m_vel, {});
    if (v < kSlow * dpr())
        return;
    m_vel *= std::min(1.0, kFast * dpr() / v);
    m_flingClock.start();
    m_fling.start();
}

void Canvas::glide(const std::function<void()> &f)
{
    if (m_glide)
        m_glide->stop();
    const double s0 = m_scale;
    const QPointF o0 = m_off;
    f();
    const double s1 = m_scale;
    const QPointF o1 = m_off;
    const bool fit = m_fit;
    if (!theme::animated() || !isVisible() || (s0 == s1 && o0 == o1))
        return;
    m_glide = new QVariantAnimation(this);
    m_glide->setDuration(200);
    m_glide->setEasingCurve(QEasingCurve::InOutCubic);
    m_glide->setStartValue(0.0);
    m_glide->setEndValue(1.0);
    connect(m_glide, &QVariantAnimation::valueChanged, this, [=, this](const QVariant &v) {
        const double t = v.toDouble(), s = s0 * std::pow(s1 / s0, t);
        // Um den Punkt zoomen, der dabei stehen bleibt
        const double part = std::abs(s1 - s0) < 1e-6 * s0 ? t : (s - s0) / (s1 - s0);
        m_scale = t >= 1 ? s1 : s;
        m_off = t >= 1 ? o1 : o0 + (o1 - o0) * part;
        m_fit = t >= 1 && fit;
        placeEditor();
        clearLive();
        m_settle.start(110);
        updateCurrentPage();
        update();
        emit viewChanged();
    });
    m_glide->start(QAbstractAnimation::DeleteWhenStopped);
}

void Canvas::undoPalm()
{
    const bool lying = !m_fingers.isEmpty() && !m_touchBlocked;
    if (!m_panning || m_viewBefore.scale <= 0 || (!lying && (!m_touchClock.isValid() || m_touchClock.elapsed() > 900)))
        return;
    // Weit gewischt oder gezoomt hat eine Hand mit Absicht
    const View v = view();
    const double way = dist(v.offset, m_viewBefore.offset), zoom = v.scale / m_viewBefore.scale;
    m_panning = false;
    if (way > (lying ? 200 : 80) || zoom > 1.25 || zoom < 0.8)
        return;
    m_fling.stop();
    const bool fit = m_fit;
    setView(m_viewBefore);
    m_fit = fit;
}

QRectF Canvas::addButton() const { return {m_addRect.topLeft() * m_scale - m_off, m_addRect.size() * m_scale}; }

bool Canvas::fingerUses(Tool t) const
{
    // Ohne Stift in Reichweite müssen Formen, Marker und Ausschnitt auch mit dem Finger gehen
    return m_tools->fingerDraws || t == Tool::Snip || (!penClock().isValid() && (t == Tool::Shape || t == Tool::TextMark));
}

void Canvas::touch(QTouchEvent *e)
{
    e->accept();
    // Touchpads melden sich ebenfalls hier, gehören aber zum Scrollen
    if (e->device() && e->device()->type() == QInputDevice::DeviceType::TouchPad)
        return;
    const double k = dpr();
    const quint64 now = e->timestamp();
    const bool begin = e->type() == QEvent::TouchBegin;
    if (e->type() == QEvent::TouchCancel) {
        if (m_actionSrc == Src::Finger)
            cancelAction();
        m_fingers.clear();
        m_pinchDist = 0;
        m_touchBlocked = m_zooming = false;
        m_gestureEnd = now;
        return;
    }
    if (begin) {
        // Berührt der Finger rollendes Papier, hält er es nur an
        const bool rolling = m_fling.isActive() || m_glide;
        m_resumeVel = m_fling.isActive() ? m_vel : QPointF();
        m_fling.stop();
        if (m_glide)
            m_glide->stop();
        m_fingers.clear();
        m_pinchDist = m_touchTravel = 0;
        m_maxFingers = 0;
        m_zooming = m_zoomed = m_panning = false;
        m_viewBefore = view();
        m_resumed = m_gestureEnd && now - m_gestureEnd < 150;
        m_touchClock.start();
        m_touchBegin = now;
        m_touchTap = !rolling && (!m_gestureEnd || now - m_gestureEnd > 250);
        // Handballen: Berührungen, solange der Stift in der Nähe ist, zählen nicht
        m_touchBlocked = penActive() || (m_action != Action::None && m_actionSrc == Src::Pen);
    }
    if (penActive())
        m_touchBlocked = true;

    // Schritte der Finger, die schon da waren. Neue und verschwundene zählen nicht, darum springt nichts.
    QVector<int> gone;
    QPointF sum, lead;
    int steps = 0;
    for (const QEventPoint &pt : e->points()) {
        const QPointF pos = pt.position() * k;
        auto f = std::find_if(m_fingers.begin(), m_fingers.end(), [&](const Finger &x) { return x.id == pt.id(); });
        if (f == m_fingers.end()) {
            if (pt.state() == QEventPoint::Released)
                continue;
            m_fingers << Finger{pt.id(), 1, pos, pos, 0, now, now};
            continue;
        }
        const double dt = std::max<double>(8, double(now - f->last)), way = dist(pos, f->pos);
        if (way > 220 * k + 3 * f->speed * dt || pt.state() == QEventPoint::Pressed) {
            // So schnell ist kein Finger: der Bildschirm hat zwei verwechselt (die Nummern werden wiederverwendet)
            f->start = pos;
            f->speed = 0;
            f->seen = 0;
            m_touchTap = false;
            if (f->id == m_pairA || f->id == m_pairB)
                m_pairA = -1;
        } else {
            sum += pos - f->pos;
            ++steps;
            if (f->id == m_lead)
                lead = pos - f->pos;
            f->speed = (f->speed + way / dt) / 2;
            m_touchTravel = std::max(m_touchTravel, dist(pos, f->start));
        }
        f->pos = pos;
        f->last = now;
        ++f->seen;
        if (pt.state() == QEventPoint::Released)
            gone << pt.id();
    }
    m_maxFingers = std::max<int>(m_maxFingers, m_fingers.size());
    const Tool tool = m_tools->tool();
    const bool draws = fingerUses(tool);
    const auto input = [&] { return Input{m_touchPos, -1, Src::Finger, e->modifiers(), now}; };
    // Wer gerade noch geschrieben hat, legt eher die Hand ab, als dass er wischt: dann zählt nur Deutliches
    const bool writer = penWithin(4000);
    const auto pan = [&] { // ab hier rollen und zoomen die Finger
        if (m_action != Action::None && m_actionSrc == Src::Finger)
            cancelAction();
        m_action = Action::Pan;
        m_actionSrc = Src::Finger;
        m_start = m_last = input();
        m_track = {{now, {}}};
    };

    if (!m_touchBlocked && m_doc) {
        if (begin && !m_fingers.isEmpty()) {
            m_lead = m_fingers.first().id;
            m_touchPos = m_fingers.first().pos;
            // Ausgewählte Objekte darf der Finger immer anfassen, daneben schiebt er das Papier
            press(input(), draws ? tool : Tool::Hand, !draws || grabs(tool));
            if (penWithin(1500) && (tool == Tool::Pen || tool == Tool::Eraser))
                m_long.stop();
        } else if (m_action == Action::Pan && m_actionSrc == Src::Finger) {
            m_touchPos += steps ? sum / steps : QPointF();
            // Eine ruhende Hand rutscht ein wenig, das bewegt das Papier noch nicht
            const double slop = (m_resumed ? 0 : writer ? 40 : 8) * k;
            if (m_touchTravel > 10 * k)
                m_long.stop();
            if (m_tools->twoFingerPan && m_fingers.size() < 2) {
                m_last = input();
            } else if (m_panning) {
                move(input());
            } else {
                m_panning = m_touchTravel > slop;
                m_last = input();
                m_track = {{now, {}}};
            }
        } else if (m_action != Action::None && m_actionSrc == Src::Finger) {
            m_touchPos += lead;
            move(input());
        }
        if (m_fingers.size() >= 2) {
            m_long.stop();
            const Finger &a = m_fingers[0], &b = m_fingers[1];
            // Unter 11 mm Abstand ist es eine breite Fingerkuppe, keine Zange
            const double raw = dist(a.pos, b.pos), d = std::max(raw, 65 * k);
            const bool settled = std::min(a.seen, b.seen) >= 3 || now - std::max(a.since, b.since) > 45;
            // Ein Strich, der schon länger läuft, gehört dem Schreibfinger; der zweite ist die Hand
            const bool writing = m_action == Action::Stroke && m_touchTravel > 40 * k && now - m_touchBegin > 300;
            if (settled && raw > 65 * k && !writing && !(m_action == Action::Pan && m_actionSrc == Src::Finger))
                pan();
            if (m_action == Action::Pan) {
                if (m_pinchDist <= 0 || m_pairA != a.id || m_pairB != b.id) {
                    m_pairA = a.id;
                    m_pairB = b.id;
                    m_pinchDist = d;
                    if (!m_zooming)
                        m_pinchStart = d;
                } else if (!m_zooming) {
                    // Erst zoomen, wenn die Finger das deutlich wollen. Kommt einer mitten im Wischen dazu, war es eher Zufall.
                    const bool again = m_zoomEnd && now - m_zoomEnd < 400;
                    const double slop = (again ? 6 : writer || (m_touchTravel > 40 * k && b.since - m_touchBegin > 90) ? 34 : 12) * k;
                    if (settled && std::abs(d - m_pinchStart) > slop) {
                        m_zooming = m_zoomed = m_panning = true;
                        m_touchTap = false;
                        m_pinchDist = m_pinchStart + std::copysign(slop, d - m_pinchStart); // von dort an zählt jeder Punkt
                    } else {
                        m_pinchDist = d;
                    }
                }
                if (m_zooming) {
                    const double f = d / m_pinchDist;
                    if (f > 0.65 && f < 1.55 && std::abs(f - 1) > 0.0005)
                        setScale(m_scale * f, (a.pos + b.pos) / 2);
                    m_pinchDist = d;
                }
            }
        }
    }
    const bool leadGone = gone.contains(m_lead), pairGone = gone.contains(m_pairA) || gone.contains(m_pairB);
    m_fingers.removeIf([&](const Finger &f) { return gone.contains(f.id); });
    if (e->type() == QEvent::TouchEnd) {
        if (!m_touchBlocked && m_doc)
            touchEnded(input(), draws);
        if (m_panning || m_zoomed)
            m_gestureEnd = now;
        m_fingers.clear();
        m_pinchDist = 0;
        m_touchBlocked = m_zooming = false;
        return;
    }
    if (pairGone) {
        if (m_zooming)
            m_zoomEnd = now;
        m_pinchDist = 0;
        m_zooming = false;
        if (m_zoomed)
            m_track = {{now, {}}};
    }
    if (leadGone && !m_fingers.isEmpty() && !m_touchBlocked && m_doc) {
        // Der führende Finger ist weg, ein anderer liegt noch: Zeichnung abschließen, dann rollen
        m_lead = m_fingers.first().id;
        if (m_action != Action::Pan) {
            if (m_action != Action::None && m_actionSrc == Src::Finger)
                release(input());
            pan();
        }
    }
}

void Canvas::touchEnded(const Input &in, bool draws)
{
    const double k = dpr();
    const Tool t = m_tools->tool();
    // Gleich nach dem Schreiben ist eine kurze Berührung die Hand, kein Tipp
    const bool palm = penWithin(1000) && (m_maxFingers > 1 || t == Tool::Pen || t == Tool::Eraser);
    const bool tap = m_touchTap && !palm && !m_zoomed && in.time - m_touchBegin < 260 && m_touchTravel < 12 * k;
    if (m_action == Action::Pan && m_actionSrc == Src::Finger) {
        m_long.stop();
        m_action = Action::None;
        // Nach dem Zoomen heben die Finger nacheinander ab, das ist kein Wischen
        if (m_panning && (!m_zoomed || in.time - m_zoomEnd > 180) && !m_zooming)
            startFling(in.time);
        if (m_touchTravel > 60 * k && m_maxFingers == 1 && !penClock().isValid() && (t == Tool::Pen || t == Tool::Eraser))
            emit fingerOnlyScrolls();
    } else if (m_action != Action::None && m_actionSrc == Src::Finger) {
        release(in);
    }
    const quint64 before = std::exchange(m_tapEnd, 0);
    if (!tap)
        return;
    if (m_maxFingers == 2)
        return m_doc->undo();
    if (m_maxFingers == 3)
        return m_doc->redo();
    if (m_maxFingers != 1 || draws)
        return;
    if (addButton().contains(in.pos)) {
        emit addPageRequested();
        return;
    }
    const int i = pageAt(in.pos, false);
    const QPointF pt = i >= 0 ? toPage(i, in.pos) : QPointF();
    // Verliert der Bildschirm einen ruhenden Finger kurz, ist die Pause kürzer als zwischen zwei Tippern
    const quint64 gap = m_touchBegin - before;
    if (before && gap > 75 && gap < 330 && dist(m_tapPos, in.pos) < 32 * k) {
        // Doppeltipp: Seitenbreite <-> vergrößert
        const bool atFit = std::abs(m_scale - fitScale(false)) < 0.01 * m_scale;
        glide([&] {
            if (atFit)
                setScale(m_scale * 2, in.pos);
            else
                fitWidth();
        });
        return;
    }
    m_tapPos = in.pos;
    if (m_editor)
        return; // der zweite Tipp hat die Eingabe gerade geöffnet
    if (grabs(t)) {
        // Der zweite Tipp auf dasselbe Objekt schreibt hinein, er zoomt nicht
        const ItemPtr it = i >= 0 ? tapTarget(i, pt, 10 * k / m_scale) : nullptr;
        if (it)
            return select(i, {it});
        clearSelection();
    } else if (t == Tool::Text) {
        if (!m_tapEnds && i >= 0) // Tippen neben ein offenes Textfeld schließt nur dieses
            textAt(i, pt);
        return;
    }
    if (!followLink(in.pos))
        m_tapEnd = in.time;
}

// ================================================================ Suche

void Canvas::setSearchHits(const QHash<quint64, QVector<QRectF>> &h)
{
    m_hits = h;
    m_activeHit.clear();
    update();
}

void Canvas::setActiveHit(quint64 page, const QVector<QRectF> &r)
{
    m_activeHitPage = page;
    m_activeHit = r;
    const int i = m_doc ? m_doc->indexOf(page) : -1;
    if (i >= 0 && !r.isEmpty())
        ensureVisible(i, r.first());
    update();
}
