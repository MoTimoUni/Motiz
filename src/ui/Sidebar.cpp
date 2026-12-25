#include "Sidebar.h"

#include "Contents.h"
#include "Theme.h"
#include "core/TextIndex.h"
#include "pdf/PdfSource.h"

#include <QApplication>
#include <QContextMenuEvent>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QPainter>
#include <QPointer>
#include <QStackedWidget>
#include <QThreadPool>
#include <QVBoxLayout>

using theme::colors;

// ================================================================ Seitenbilder

PageGrid::PageGrid(Canvas *c, bool wide, QWidget *parent) : QWidget(parent), m_c(c), m_wide(wide)
{
    setObjectName(wide ? "pages-wide" : "pages");
    setFocusPolicy(Qt::NoFocus);
    m_hold.setSingleShot(true);
    m_hold.setInterval(380);
    connect(&m_hold, &QTimer::timeout, this, [this] {
        if (m_press < 0 || m_moved)
            return;
        m_lift = true;
        m_gap = -1;
        update();
    });
    m_fling.setInterval(8);
    connect(&m_fling, &QTimer::timeout, this, [this] {
        const double dt = std::min<qint64>(m_clock.restart(), 40) / 1000.0, before = m_off;
        scrollTo(m_off + m_vel * dt);
        m_vel *= std::exp(-3.4 * dt);
        if (std::abs(m_vel) < 20 || before == m_off)
            m_fling.stop();
    });
    // Beim Ziehen am Rand weiterrollen
    m_edge.setInterval(16);
    connect(&m_edge, &QTimer::timeout, this, [this] {
        const double d = m_pos.y() < 50 ? m_pos.y() - 50 : m_pos.y() > height() - 50 ? m_pos.y() - height() + 50 : 0;
        if (d != 0) {
            scrollTo(m_off + d * 0.3);
            m_gap = gapAt(m_pos);
        }
    });
    connect(&c->tiles(), &TileRenderer::previewReady, this, qOverload<>(&QWidget::update));
    // Seitenleiste und Übersicht hören beide selbst zu, sonst zeigt eine von beiden Seiten, die es nicht mehr gibt
    connect(c, &Canvas::pagesChanged, this, &PageGrid::reset);
    connect(c, &Canvas::marksChanged, this, qOverload<>(&QWidget::update));
    connect(c, &Canvas::currentPageChanged, this, [this](int p) {
        update();
        if (isVisible() && m_press < 0)
            showPage(p);
    });
}

void PageGrid::reset()
{
    // Auswahl nur behalten, soweit es die Seiten noch gibt
    QSet<quint64> keep;
    if (Document *d = m_c->document())
        for (quint64 id : std::as_const(m_sel))
            if (d->indexOf(id) >= 0)
                keep << id;
    m_sel = keep;
    if (m_sel.isEmpty())
        m_select = false;
    m_scaled.clear();
    // Ein laufendes Ziehen meint vielleicht eine Seite, die es nicht mehr gibt
    m_hold.stop();
    m_edge.stop();
    m_press = m_gap = -1;
    m_lift = m_moved = false;
    layoutPages();
    scrollTo(m_off);
    emit selectionChanged();
}

QSizeF PageGrid::thumbSize(int i) const
{
    const QSizeF s = m_c->document()->page(i).rect().size();
    const double w = m_wide ? 168 : 156, h = m_wide ? 226 : 214;
    const double k = std::min(w / s.width(), h / s.height());
    return {std::max(24.0, s.width() * k), std::max(24.0, s.height() * k)};
}

void PageGrid::layoutPages()
{
    m_cells.clear();
    const int n = m_c->document() ? m_c->document()->pageCount() : 0;
    const int cols = m_wide ? std::max(2, (width() - 24) / 200) : 1;
    const double cw = m_wide ? (width() - 24.0) / cols : width();
    double y = 8;
    for (int i = 0; i < n; i += cols) {
        double h = 0;
        for (int k = i; k < std::min(i + cols, n); ++k)
            h = std::max(h, thumbSize(k).height());
        for (int k = i; k < std::min(i + cols, n); ++k)
            m_cells << QRectF((m_wide ? 12 : 0) + (k - i) * cw, y, cw, h + 38);
        y += h + 38 + (m_wide ? 10 : 2);
    }
    m_h = y + 8;
}

void PageGrid::scrollTo(double y)
{
    m_off = std::clamp(y, 0.0, std::max(0.0, m_h - height()));
    update();
}

void PageGrid::showPage(int i)
{
    if (i < 0 || i >= m_cells.size())
        return;
    const QRectF r = m_cells[i];
    if (r.top() < m_off)
        scrollTo(r.top() - 10);
    else if (r.bottom() > m_off + height())
        scrollTo(r.bottom() - height() + 10);
}

// Im anderen Reiter weitergeblättert: gleich dort zeigen, wo man jetzt ist
void PageGrid::showEvent(QShowEvent *) { showPage(m_c->currentPage()); }

QRect PageGrid::pageRect(int i) const { return m_cells.value(i).translated(0, -m_off).toRect(); }

QVector<int> PageGrid::selected() const
{
    QVector<int> r;
    if (Document *d = m_c->document())
        for (quint64 id : m_sel)
            if (const int i = d->indexOf(id); i >= 0)
                r << i;
    std::sort(r.begin(), r.end());
    return r;
}

void PageGrid::setSelecting(bool on)
{
    m_select = on;
    m_sel.clear();
    update();
    emit selectionChanged();
}

void PageGrid::selectAll()
{
    if (!m_c->document())
        return;
    m_select = true;
    for (const PagePtr &p : m_c->document()->state().pages)
        m_sel << p->id;
    update();
    emit selectionChanged();
}

int PageGrid::at(const QPointF &p) const
{
    for (int i = 0; i < m_cells.size(); ++i)
        if (m_cells[i].contains(p + QPointF(0, m_off)))
            return i;
    return -1;
}

int PageGrid::gapAt(const QPointF &pt) const
{
    const QPointF p = pt + QPointF(0, m_off);
    int best = int(m_cells.size());
    double bd = 1e18;
    for (int i = 0; i <= m_cells.size(); ++i) {
        const QRectF c = m_cells[std::min<int>(i, m_cells.size() - 1)];
        const bool end = i == m_cells.size();
        const QPointF g = m_wide ? QPointF(end ? c.right() : c.left(), c.center().y()) : QPointF(c.center().x(), end ? c.bottom() : c.top());
        const double d = std::hypot((p.x() - g.x()) * (m_wide ? 1 : 0.1), (p.y() - g.y()) * (m_wide ? 1.6 : 1));
        if (d < bd) {
            bd = d;
            best = i;
        }
    }
    return best;
}

void PageGrid::paintThumb(QPainter &p, int i, const QRectF &r, bool lifted)
{
    const theme::Colors &c = colors();
    const PagePtr &page = m_c->document()->state().pages[i];
    const bool cur = i == m_c->currentPage(), sel = m_sel.contains(page->id);
    theme::shadow(p, r, 5, lifted ? 2 : 1);
    const QImage img = m_c->tiles().preview(page);
    QPainterPath clip;
    clip.addRoundedRect(r, 5, 5);
    p.save();
    p.setClipPath(clip);
    p.fillRect(r, Qt::white);
    if (!img.isNull()) {
        // sauber verkleinern statt pixelig, einmal je Fassung
        const double k = p.device()->devicePixelRatioF();
        QPair<qint64, QPixmap> &s = m_scaled[page->id];
        if (s.first != img.cacheKey() || s.second.isNull()) {
            s.first = img.cacheKey();
            s.second = QPixmap::fromImage(img.scaled((r.size() * k).toSize(), Qt::IgnoreAspectRatio, Qt::SmoothTransformation));
        }
        p.drawPixmap(r, s.second, QRectF(s.second.rect()));
    }
    p.restore();
    if (page->marked)
        theme::icon(p, "bookmarked", QPointF(r.left() + 16, r.top() + 11), 24, c.accent);
    if (cur || sel) {
        p.setPen(QPen(c.accent, 3));
        p.setBrush(Qt::NoBrush);
        p.drawRoundedRect(r.adjusted(-2.5, -2.5, 2.5, 2.5), 7, 7);
    }
    if (m_select) {
        const QPointF m(r.right() - 15, r.top() + 15);
        p.setPen(QPen(sel ? c.accent : QColor(120, 128, 145), 1.8));
        p.setBrush(sel ? c.accent : QColor(255, 255, 255, 220));
        p.drawEllipse(m, 11, 11);
        if (sel)
            theme::icon(p, "check", m, 16, c.onAccent);
    }
}

void PageGrid::paintEvent(QPaintEvent *)
{
    QPainter p(this);
    p.setRenderHints(QPainter::Antialiasing | QPainter::SmoothPixmapTransform);
    const theme::Colors &c = colors();
    Document *d = m_c->document();
    if (!d || m_cells.size() != d->pageCount())
        return;
    const QVector<int> moving = m_lift && m_moved ? (m_sel.contains(d->page(m_press).id) ? selected() : QVector<int>{m_press}) : QVector<int>{};
    for (int i = 0; i < m_cells.size(); ++i) {
        const QRectF cell = m_cells[i].translated(0, -m_off);
        if (cell.bottom() < 0 || cell.top() > height())
            continue;
        const QSizeF t = thumbSize(i);
        QRectF r(QPointF(cell.center().x() - t.width() / 2, cell.bottom() - 32 - t.height()), t);
        const bool lifted = m_lift && !m_moved && i == m_press;
        if (lifted)
            r.adjust(-5, -6, 5, 6);
        p.setOpacity(moving.contains(i) ? 0.25 : 1);
        paintThumb(p, i, r, lifted);
        const bool cur = i == m_c->currentPage();
        const QRectF n(cell.center().x() - 18, r.bottom() + (lifted ? 0 : 6), 36, 20);
        if (cur) {
            p.setPen(Qt::NoPen);
            p.setBrush(c.accent);
            p.drawRoundedRect(n, 10, 10);
        }
        p.setFont(theme::font(12, cur ? 700 : 550));
        p.setPen(cur ? c.onAccent : c.dim);
        p.drawText(n, Qt::AlignCenter, QString::number(i + 1));
    }
    p.setOpacity(1);
    if (!moving.isEmpty()) {
        if (m_gap >= 0) { // Einfügestelle
            const QRectF e = m_cells[std::min<int>(m_gap, m_cells.size() - 1)].translated(0, -m_off);
            const bool end = m_gap == m_cells.size();
            p.setPen(QPen(c.accent, 4, Qt::SolidLine, Qt::RoundCap));
            if (m_wide)
                p.drawLine(QPointF(end ? e.right() : e.left(), e.top() + 10), QPointF(end ? e.right() : e.left(), e.bottom() - 34));
            else
                p.drawLine(QPointF(24, end ? e.bottom() + 1 : e.top() + 1), QPointF(width() - 24, end ? e.bottom() + 1 : e.top() + 1));
        }
        const QSizeF t = thumbSize(m_press) * 0.8;
        const QRectF r(m_pos - QPointF(t.width() / 2, t.height() / 2), t);
        p.setOpacity(0.94);
        paintThumb(p, m_press, r, true);
        p.setOpacity(1);
        if (moving.size() > 1) {
            p.setPen(Qt::NoPen);
            p.setBrush(c.accent);
            p.drawEllipse(r.topLeft(), 15, 15);
            p.setPen(c.onAccent);
            p.setFont(theme::font(14, 700));
            p.drawText(QRectF(r.left() - 15, r.top() - 15, 30, 30), Qt::AlignCenter, QString::number(moving.size()));
        }
    }
    if (m_h > height()) {
        const double h = std::max(40.0, height() * height() / m_h), y = (height() - h) * m_off / (m_h - height());
        p.setPen(Qt::NoPen);
        p.setBrush(c.pressed);
        p.drawRoundedRect(QRectF(width() - 6, y + 2, 4, h - 4), 2, 2);
    }
}

void PageGrid::resizeEvent(QResizeEvent *)
{
    layoutPages();
    scrollTo(m_off);
    showPage(m_c->currentPage());
}

void PageGrid::mousePressEvent(QMouseEvent *e)
{
    if (e->button() != Qt::LeftButton)
        return;
    const bool stop = m_fling.isActive();
    m_fling.stop();
    m_press = stop ? -1 : at(e->position());
    m_moved = m_lift = false;
    m_start = m_pos = e->position();
    m_startOff = m_off;
    m_vel = 0;
    m_time = e->timestamp();
    if (m_press >= 0)
        m_hold.start();
}

void PageGrid::mouseMoveEvent(QMouseEvent *e)
{
    if (!(e->buttons() & Qt::LeftButton))
        return;
    const QPointF last = m_pos;
    m_pos = e->position();
    if (!m_moved && QLineF(m_start, m_pos).length() < 10)
        return;
    if (!m_moved) {
        m_moved = true;
        m_hold.stop();
        if (m_lift)
            m_edge.start();
    }
    if (m_lift) {
        m_gap = gapAt(m_pos);
        update();
        return;
    }
    const double dt = std::max<double>(1, double(e->timestamp() - m_time)) / 1000;
    m_vel = m_vel * 0.55 + (last.y() - m_pos.y()) / dt * 0.45;
    m_time = e->timestamp();
    scrollTo(m_startOff + m_start.y() - m_pos.y());
}

void PageGrid::mouseReleaseEvent(QMouseEvent *e)
{
    m_hold.stop();
    m_edge.stop();
    const int i = m_press, gap = m_gap;
    const bool lift = m_lift, moved = m_moved;
    Document *d = m_c->document();
    m_press = m_gap = -1;
    m_lift = m_moved = false;
    update();
    if (!d || i >= d->pageCount())
        return;
    if (lift && moved) {
        if (gap >= 0)
            d->movePages(m_sel.contains(d->page(i).id) ? selected() : QVector<int>{i}, gap);
        return;
    }
    if (moved) {
        if (e->timestamp() - m_time < 70 && std::abs(m_vel) > 120) {
            m_clock.start();
            m_fling.start();
        }
        return;
    }
    if (i < 0)
        return;
    if (lift || m_select || (e->modifiers() & Qt::ControlModifier)) {
        m_select = true;
        const quint64 id = d->page(i).id;
        if (!m_sel.remove(id))
            m_sel << id;
        if (m_sel.isEmpty())
            m_select = false;
        emit selectionChanged();
        return;
    }
    m_c->goToPage(i);
    emit opened(i);
}

void PageGrid::contextMenuEvent(QContextMenuEvent *e)
{
    // Rechtsklick wirkt wie langes Drücken
    if (const int i = at(e->pos()); i >= 0) {
        m_select = true;
        m_sel << m_c->document()->page(i).id;
        update();
        emit selectionChanged();
    }
}

void PageGrid::wheelEvent(QWheelEvent *e)
{
    m_fling.stop();
    scrollTo(m_off - (e->pixelDelta().isNull() ? e->angleDelta().y() * 0.9 : e->pixelDelta().y()));
    e->accept();
}

// ================================================================ Leiste

Sidebar::Sidebar(Canvas *canvas, QWidget *parent) : QWidget(parent), m_c(canvas)
{
    setObjectName("sidebar");
    setFixedWidth(264);
    auto *v = new QVBoxLayout(this);
    v->setContentsMargins(10, 8, 11, 8);
    v->setSpacing(8);
    m_tabs = new Segments({tr("Seiten"), tr("Inhalt"), tr("Suche")});
    v->addWidget(m_tabs);
    m_stack = new QStackedWidget;
    v->addWidget(m_stack, 1);
    connect(m_tabs, &Segments::changed, m_stack, &QStackedWidget::setCurrentIndex);

    // Seiten
    auto *pw = new QWidget;
    auto *pl = new QVBoxLayout(pw);
    pl->setContentsMargins(0, 0, 0, 0);
    pl->setSpacing(4);
    m_selHead = new QWidget;
    auto *sh = new QHBoxLayout(m_selHead);
    sh->setContentsMargins(6, 0, 0, 0);
    m_count = new QLabel;
    m_count->setObjectName("heading");
    sh->addWidget(m_count, 1);
    auto *ok = new TextButton(tr("Fertig"), TextButton::Tonal);
    ok->setHeightPx(46);
    sh->addWidget(ok);
    pl->addWidget(m_selHead);
    m_selHead->hide();
    m_pages = new PageGrid(canvas, false);
    pl->addWidget(m_pages, 1);
    connect(ok, &QAbstractButton::clicked, this, [this] { m_pages->setSelecting(false); });
    connect(m_pages, &PageGrid::selectionChanged, this, &Sidebar::refreshTools);
    auto *row = new QHBoxLayout;
    row->setSpacing(0);
    const auto btn = [&](const QString &ic, const QString &name, const std::function<void(IconButton *)> &f) {
        auto *b = new IconButton(ic, name);
        b->setCaption(true);
        b->setSize(38, 22);
        b->setObjectName("side-" + ic);
        connect(b, &QAbstractButton::clicked, this, [=] { f(b); });
        row->addWidget(b, 1);
    };
    const auto pages = [this] {
        const QVector<int> s = selectedPages();
        return s.isEmpty() ? QVector<int>{m_c->currentPage()} : s;
    };
    btn("addpage", tr("Neu"), [this](IconButton *b) { emit addPage(b); });
    btn("duplicate", tr("Kopie"), [=, this](IconButton *) { if (m_c->document()) m_c->document()->duplicatePages(pages()); });
    btn("rotate", tr("Drehen"), [=, this](IconButton *) { if (m_c->document()) m_c->document()->rotatePages(pages(), 90); });
    btn("trash", tr("Löschen"), [=, this](IconButton *) { emit removePages(pages()); });
    btn("more", tr("Mehr"), [this](IconButton *b) { emit pageMenu(b); });
    pl->addLayout(row);
    m_stack->addWidget(pw);

    m_contents = new Contents(canvas);
    m_stack->addWidget(m_contents);

    // Suche
    auto *sw = new QWidget;
    auto *sl = new QVBoxLayout(sw);
    sl->setContentsMargins(0, 0, 0, 0);
    sl->setSpacing(8);
    m_edit = new QLineEdit;
    m_edit->setPlaceholderText(tr("Im Dokument suchen"));
    sl->addWidget(m_edit);
    auto *hits = new QHBoxLayout;
    hits->setContentsMargins(6, 0, 0, 0);
    m_info = new QLabel;
    m_info->setObjectName("dim");
    m_info->setWordWrap(true);
    hits->addWidget(m_info, 1);
    for (const int step : {-1, 1}) {
        auto *b = new IconButton(step < 0 ? "up" : "down", step < 0 ? tr("Voriger Treffer") : tr("Nächster Treffer"));
        b->setSize(48, 24);
        connect(b, &QAbstractButton::clicked, this, [this, step] {
            if (m_results->count())
                m_results->setCurrentRow((m_results->currentRow() + step + m_results->count()) % m_results->count());
        });
        hits->addWidget(b);
    }
    sl->addLayout(hits);
    m_results = new QListWidget;
    m_results->setWordWrap(true);
    m_results->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    Flick::on(m_results);
    sl->addWidget(m_results, 1);
    m_stack->addWidget(sw);
    m_delay.setSingleShot(true);
    m_delay.setInterval(220);
    connect(m_edit, &QLineEdit::textChanged, &m_delay, qOverload<>(&QTimer::start));
    connect(&m_delay, &QTimer::timeout, this, [this] { startSearch(m_edit->text()); });
    connect(m_edit, &QLineEdit::returnPressed, this, [this] {
        if (m_hits.isEmpty())
            return;
        const int step = QApplication::keyboardModifiers() & Qt::ShiftModifier ? -1 : 1;
        m_results->setCurrentRow((m_results->currentRow() + step + m_results->count()) % m_results->count());
    });
    connect(m_results, &QListWidget::currentRowChanged, this, &Sidebar::goToHit);
    connect(m_results, &QListWidget::itemClicked, this, [this] { goToHit(m_results->currentRow()); });
}

void Sidebar::paintEvent(QPaintEvent *)
{
    QPainter p(this);
    p.fillRect(rect(), colors().bar);
    p.fillRect(width() - 1, 0, 1, height(), colors().border);
}

void Sidebar::refreshTools()
{
    const int n = int(m_pages->selected().size());
    m_selHead->setVisible(m_pages->selecting());
    m_count->setText(tr("%n ausgewählt", nullptr, n));
}

void Sidebar::setDocument(Document *doc)
{
    ++*m_gen;
    m_hits.clear();
    m_results->clear();
    m_info->clear();
    m_pages->setSelecting(false);
    m_pages->reset();
    if (!doc)
        return;
    if (!m_edit->text().isEmpty())
        m_delay.start();
}

QVector<int> Sidebar::selectedPages() const { return m_pages->selecting() ? m_pages->selected() : QVector<int>{}; }

void Sidebar::openTab(int tab)
{
    m_tabs->setValue(tab);
    m_stack->setCurrentIndex(tab);
}

void Sidebar::setEndless(bool on)
{
    if (on == m_tabs->isHidden())
        return;
    m_tabs->setVisible(!on);
    if (on)
        m_before = m_stack->currentIndex();
    openTab(on ? 2 : std::max(0, m_before));
}

void Sidebar::showContents() { openTab(1); }

void Sidebar::find(const QString &needle, int page, int nth)
{
    openTab(2);
    {
        const QSignalBlocker b(m_edit);
        m_edit->setText(needle);
    }
    m_delay.stop();
    startSearch(needle, page, nth);
}

void Sidebar::showSearch()
{
    openTab(2);
    m_edit->setFocus();
    m_edit->selectAll();
}

// ================================================================ Suche

void Sidebar::startSearch(const QString &needle, int page, int nth)
{
    const int gen = ++*m_gen;
    m_hits.clear();
    m_results->clear();
    m_c->setSearchHits({});
    Document *doc = m_c->document();
    if (!doc || needle.trimmed().size() < 2) {
        m_info->setText(needle.isEmpty() ? QString() : tr("Mindestens zwei Zeichen"));
        return;
    }
    m_info->setText(tr("Suche …"));
    struct Found {
        quint64 page;
        int number;
        QVector<QRectF> rects;
        QString context;
        inf::FramePtr frame;
    };
    const DocState st = doc->state();
    auto g = m_gen;
    QPointer<Sidebar> self(this);
    QThreadPool::globalInstance()->start([=] {
        QVector<Found> all;
        const auto look = [&](const ItemPtr &it, quint64 page, int number, const inf::FramePtr &frame) {
            const QString s = TextIndex::itemText(*it);
            const int at = int(s.indexOf(needle.simplified(), 0, Qt::CaseInsensitive));
            if (at >= 0)
                all << Found{page, number, {it->bounds}, s.mid(std::max(0, at - 28), 80).simplified(), frame};
        };
        if (st.world)
            for (const inf::ChunkPtr &c : st.world->chunks)
                for (const inf::Thing &t : c->things)
                    if (*g == gen && all.size() < 2000)
                        look(t.item, 0, 0, t.frame);
        for (int i = 0; !st.world && i < st.pages.size() && *g == gen && all.size() < 2000; ++i) {
            const PageState &p = *st.pages[i];
            if (p.src && !p.blank) {
                const auto t = p.src->text(p.srcPage, p.rot);
                for (const auto &h : t->find(needle)) {
                    const int a = std::max(0, h.first - 28), b = std::min<int>(t->text.size(), h.second + 40);
                    all << Found{p.id, i, t->quads(h.first, h.second), t->text.mid(a, b - a).simplified(), {}};
                }
            }
            for (const ItemPtr &it : p.items)
                look(it, p.id, i, {});
        }
        QMetaObject::invokeMethod(qApp, [=] {
            if (!self || *g != gen)
                return;
            QHash<quint64, QVector<QRectF>> marks;
            for (const Found &f : all) {
                self->m_hits << Hit{f.page, f.rects, f.frame};
                if (!f.frame)
                    marks[f.page] += f.rects;
                self->m_results->addItem(f.frame ? QStringLiteral("… %1 …").arg(f.context) : tr("Seite %1\n… %2 …").arg(f.number + 1).arg(f.context));
            }
            self->m_info->setText(all.isEmpty() ? tr("Nichts gefunden") : tr("%n Treffer", nullptr, int(all.size())));
            self->m_c->setSearchHits(marks);
            // Von der Startseite aus: genau zu der angetippten Stelle
            for (int i = 0, k = nth; page >= 0 && i < all.size(); ++i)
                if (all[i].number == page && k-- == 0) {
                    self->m_results->setCurrentRow(i);
                    return;
                }
            // Zum ersten Treffer ab der aktuellen Seite springen
            for (int i = 0; i < all.size(); ++i)
                if (all[i].number >= self->m_c->currentPage()) {
                    self->m_results->setCurrentRow(i);
                    return;
                }
            if (!all.isEmpty())
                self->m_results->setCurrentRow(0);
        });
    });
}

void Sidebar::goToHit(int i)
{
    if (i >= 0 && i < m_hits.size() && m_hits[i].frame) {
        if (m_c->endless())
            m_c->flyTo(m_c->framed(*m_hits[i].frame, m_hits[i].rects.first()));
    } else if (i >= 0 && i < m_hits.size())
        m_c->setActiveHit(m_hits[i].page, m_hits[i].rects);
}
