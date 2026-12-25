#include "Stretcher.h"

#include "Canvas.h"
#include "Theme.h"
#include "Widgets.h"
#include "model/DocState.h"

#include <QCoreApplication>
#include <QHBoxLayout>
#include <QKeyEvent>
#include <QLabel>
#include <QMouseEvent>
#include <QPainter>
#include <cmath>

using theme::colors;

constexpr double kEdgeGap = 14;   // so viel bleibt an der festen Kante frei
constexpr double kReach = 34;     // so weit neben der Kante fasst der Finger sie noch

Stretcher::Stretcher(Canvas *canvas) : QWidget(canvas), m_canvas(canvas)
{
    setAttribute(Qt::WA_NoMousePropagation); // Finger und Stift gehen sonst an das Papier darunter
    setMouseTracking(true);
    setFocusPolicy(Qt::ClickFocus);
    m_bar = new Surface(this, 24, 2);
    auto *l = new QHBoxLayout(m_bar);
    l->setContentsMargins(20, 6, 6, 6);
    l->setSpacing(14);
    l->addWidget(m_hint = new QLabel(tr("Am Griff ziehen, bis der Platz reicht")));
    auto *ok = new TextButton(tr("Fertig"), TextButton::Primary);
    ok->setObjectName("stretch-done");
    ok->setHeightPx(40);
    connect(ok, &QAbstractButton::clicked, this, &Stretcher::finish);
    l->addWidget(ok);
    m_pull.setInterval(16);
    connect(&m_pull, &QTimer::timeout, this, &Stretcher::pull);
    canvas->installEventFilter(this);
    connect(canvas, &Canvas::viewChanged, this, [this] { update(); });
    connect(canvas, &Canvas::pagesChanged, this, [this] {
        if (!active())
            return;
        if (page() < 0)
            return finish(); // anderes Dokument, oder die Seite ist weg
        if (!m_down)
            m_space = stored(); // auch nach Zurück und Vor
        update();
    });
    hide();
}

int Stretcher::page() const { return m_canvas->document() ? m_canvas->document()->indexOf(m_page) : -1; }

double Stretcher::base() const
{
    const QSizeF s = m_canvas->document()->page(page()).size;
    return std::max(1.0, sideways() ? s.width() : s.height());
}

double Stretcher::stored() const
{
    const Extension &e = m_canvas->document()->page(page()).ext;
    return m_side == 0 ? e.r : m_side == 1 ? e.l : m_side == 2 ? e.b : e.t;
}

double Stretcher::fraction() const { return page() < 0 ? 0 : m_space / base(); }

QRectF Stretcher::free() const { return QRectF(rect()).marginsRemoved(m_canvas->insets()); }

double Stretcher::edge() const
{
    const double at = m_side == 0 || m_side == 2 ? base() + m_space : -m_space;
    const QPointF p = m_canvas->mapFromPage(page(), sideways() ? QPointF(at, 0) : QPointF(0, at));
    return sideways() ? p.x() : p.y();
}

QRectF Stretcher::spaceRect(double from, double to) const
{
    const PageState &p = m_canvas->document()->page(page());
    const QRectF f = p.rect(), b = p.baseRect();
    switch (m_side) {
    case 0: return {b.right() + from, f.top(), to - from, f.height()};
    case 1: return {-to, f.top(), to - from, f.height()};
    case 2: return {b.left(), b.bottom() + from, b.width(), to - from};
    default: return {b.left(), -to, b.width(), to - from};
    }
}

// Der Griff sitzt in der Mitte des sichtbaren Teils der Kante
QPointF Stretcher::grip() const
{
    const QRectF r = m_canvas->document()->page(page()).rect(), f = free();
    const QPointF a = m_canvas->mapFromPage(page(), r.topLeft()), b = m_canvas->mapFromPage(page(), r.bottomRight());
    const auto middle = [](double a, double b, double lo, double hi) {
        const double from = std::max(a, lo), to = std::min(b, hi);
        return from < to ? (from + to) / 2 : (lo + hi) / 2;
    };
    return sideways() ? QPointF(edge(), middle(a.y(), b.y(), f.top(), f.bottom())) : QPointF(middle(a.x(), b.x(), f.left(), f.right()), edge());
}

QRectF Stretcher::gripRect() const
{
    QRectF r(QPointF(), sideways() ? QSizeF(30, 92) : QSizeF(92, 30));
    r.moveCenter(grip());
    return r;
}

// Kante und alles, was davor noch frei ist. Auf der Seite selbst endet das Ziehen
bool Stretcher::grabs(const QPointF &p) const
{
    if (gripRect().adjusted(-16, -16, 16, 16).contains(p))
        return true;
    const double at = sideways() ? p.x() : p.y(), e = edge();
    return m_side == 0 || m_side == 2 ? at > e - kReach : at < e + kReach;
}

// ---------------------------------------------------------------- Ablauf

void Stretcher::start(int side, const Template &t)
{
    if (!m_canvas->document())
        return;
    if (active())
        finish();
    m_side = side;
    m_tpl = t;
    m_page = m_canvas->document()->page(m_canvas->currentPage()).id;
    m_space = stored();
    m_down = m_moved = m_changed = false;
    m_canvas->clearSelection();
    setGeometry(m_canvas->rect());
    show();
    raise();
    setFocus();
    m_hint->setVisible(width() > 520);
    arrange(true);
    placeBar();
}

void Stretcher::finish()
{
    if (!active())
        return;
    m_pull.stop();
    m_down = false;
    hide();
    unsetCursor();
    const int i = page();
    m_canvas->setRoom({});
    m_canvas->setFocus();
    if (i < 0)
        return;
    m_canvas->fitWidth();
    m_canvas->goToPage(i);
}

void Stretcher::arrange(bool smooth)
{
    const int i = page();
    const PageState &p = m_canvas->document()->page(i);
    const QRectF r = p.rect(), f = free();
    const double len = (sideways() ? r.width() : r.height()) + m_space - stored(), room = sideways() ? f.width() : f.height();
    // Neben der Seite soll noch einmal eine ganze Seite Platz haben
    const double scale = std::min(m_canvas->view().scale, (room - 2 * kEdgeGap) / (len + base()));
    const double most = base() * (kMost + 1) + room / scale;
    m_canvas->setRoom({m_side == 1 ? most : 0, m_side == 3 ? most : 0, m_side == 0 ? most : 0, m_side == 2 ? most : 0});
    // Die feste Kante liegt am Rand gegenüber, quer dazu bleibt stehen, was gerade zu sehen ist
    const QPointF mid = f.center();
    QPointF seen(r.center());
    if (sideways()) {
        const double y = (mid.y() - m_canvas->mapFromPage(i, {0, 0}).y()) / m_canvas->view().scale;
        seen.setY(std::clamp(y, r.top(), r.bottom()));
    }
    switch (m_side) {
    case 0: m_canvas->showAt(i, {r.left(), seen.y()}, {f.left() + kEdgeGap, mid.y()}, scale, smooth); break;
    case 1: m_canvas->showAt(i, {r.right(), seen.y()}, {f.right() - kEdgeGap, mid.y()}, scale, smooth); break;
    case 2: m_canvas->showAt(i, {seen.x(), r.top()}, {mid.x(), f.top() + kEdgeGap}, scale, smooth); break;
    default: m_canvas->showAt(i, {seen.x(), r.bottom()}, {mid.x(), f.bottom() - kEdgeGap}, scale, smooth); break;
    }
    update();
}

void Stretcher::follow()
{
    const double at = (sideways() ? m_pos.x() : m_pos.y()) - m_grab;
    const QPointF o = m_canvas->mapFromPage(page(), {0, 0});
    const double pt = (at - (sideways() ? o.x() : o.y())) / m_canvas->view().scale;
    double s = m_side == 0 || m_side == 2 ? pt - base() : -pt;
    // Ganz weg und genau eine Seite rasten leicht ein
    if (s < base() * 0.03)
        s = 0;
    else if (std::abs(s - base()) < base() * 0.015)
        s = base();
    m_space = std::min(s, base() * kMost);
    update();
}

void Stretcher::pull()
{
    if (!m_down || m_space >= base() * kMost)
        return m_pull.stop();
    const int i = page();
    const QRectF r = m_canvas->document()->page(i).rect();
    const QPointF fixed = m_side == 0 ? QPointF(r.left(), 0) : m_side == 1 ? QPointF(r.right(), 0) : m_side == 2 ? QPointF(0, r.top()) : QPointF(0, r.bottom());
    const QPointF at = m_canvas->mapFromPage(i, fixed);
    m_canvas->showAt(i, fixed, at, m_canvas->view().scale * 0.985, false);
    follow();
}

// ---------------------------------------------------------------- Eingabe

void Stretcher::mousePressEvent(QMouseEvent *e)
{
    if (e->button() != Qt::LeftButton)
        return;
    m_start = m_pos = e->position();
    m_down = true;
    m_moved = false;
    m_pulling = grabs(m_pos);
    m_grab = (sideways() ? m_pos.x() : m_pos.y()) - edge();
    update();
}

void Stretcher::mouseMoveEvent(QMouseEvent *e)
{
    m_pos = e->position();
    if (!m_down) {
        setCursor(!grabs(m_pos) ? Qt::ArrowCursor : sideways() ? Qt::SizeHorCursor : Qt::SizeVerCursor);
        return;
    }
    if (!m_moved && (m_pos - m_start).manhattanLength() < 6)
        return;
    m_moved = true;
    if (!m_pulling)
        return;
    follow();
    const QRectF f = free();
    const double left = m_side == 0 ? f.right() - m_pos.x() : m_side == 1 ? m_pos.x() - f.left() : m_side == 2 ? f.bottom() - m_pos.y() : m_pos.y() - f.top();
    if (left > 40)
        m_pull.stop();
    else if (!m_pull.isActive())
        m_pull.start();
}

void Stretcher::mouseReleaseEvent(QMouseEvent *e)
{
    if (!m_down || e->button() != Qt::LeftButton)
        return;
    m_pull.stop();
    m_down = false;
    if (!m_pulling)
        return finish(); // daneben getippt
    if (m_moved && std::abs(m_space - stored()) > 0.01) {
        // Die Seite bleibt stehen, auch wenn durch die neue Breite alles umrückt
        const QPointF at = m_canvas->mapFromPage(page(), {0, 0});
        const double scale = m_canvas->view().scale;
        emit stretched(m_side, fraction(), m_tpl);
        if (!active())
            return;
        m_canvas->showAt(page(), {0, 0}, at, scale, false);
        const QRectF f = free();
        const double left = m_side == 0 ? f.right() - edge() : m_side == 1 ? edge() - f.left() : m_side == 2 ? f.bottom() - edge() : edge() - f.top();
        if (left < 70)
            arrange(true); // für das nächste Stück wieder Platz machen
    }
    update();
}

void Stretcher::keyPressEvent(QKeyEvent *e)
{
    if (e->key() == Qt::Key_Escape || e->key() == Qt::Key_Return || e->key() == Qt::Key_Enter)
        finish();
    else
        QWidget::keyPressEvent(e);
}

bool Stretcher::event(QEvent *e)
{
    if (e->type() == QEvent::ShortcutOverride)
        if (const int k = static_cast<QKeyEvent *>(e)->key(); k == Qt::Key_Escape || k == Qt::Key_Return || k == Qt::Key_Enter)
            e->accept();
    if (e->type() == QEvent::Wheel || e->type() == QEvent::NativeGesture) // rollen und zoomen wie sonst
        return QCoreApplication::sendEvent(m_canvas, e);
    return QWidget::event(e);
}

bool Stretcher::eventFilter(QObject *o, QEvent *e)
{
    if (o == m_canvas && e->type() == QEvent::Resize && active()) {
        setGeometry(m_canvas->rect());
        QTimer::singleShot(0, this, [this] {
            if (active() && page() >= 0)
                arrange(false), placeBar();
        });
    }
    return false;
}

// ---------------------------------------------------------------- Anzeige

void Stretcher::placeBar()
{
    m_bar->adjustSize();
    const QRectF f = free();
    // Unten in der Mitte. Wird nach unten gezogen, ist sie oben aus dem Weg
    m_bar->move(qRound(f.center().x() - m_bar->width() / 2.0), qRound(m_side == 2 ? f.top() + 8 : f.bottom() - m_bar->height() - 8));
}

void Stretcher::paintEvent(QPaintEvent *)
{
    const int i = page();
    if (i < 0)
        return;
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing);
    const theme::Colors &c = colors();
    const double had = stored(), scale = m_canvas->view().scale;
    const auto onScreen = [&](const QRectF &r) { return QRectF(m_canvas->mapFromPage(i, r.topLeft()), r.size() * scale); };
    if (m_space < had - 0.01) { // eingeschoben: das alte Stück verschwindet
        const double m = theme::shadowMargin(1);
        QRectF gone = onScreen(spaceRect(m_space, had));
        gone.adjust(m_side == 1 ? -m : sideways() ? 0 : -m, m_side == 3 ? -m : sideways() ? -m : 0, m_side == 0 ? m : sideways() ? 0 : m, m_side == 2 ? m : sideways() ? m : 0);
        p.fillRect(gone, c.canvas);
    } else if (m_space > had + 0.01) { // gewachsen: nur das neue Stück, auf dem alten steht vielleicht etwas
        const QRectF grown = onScreen(spaceRect(had, m_space));
        p.save();
        p.setClipRect(grown);
        const QPointF o = m_canvas->mapFromPage(i, {0, 0});
        p.translate(o);
        p.scale(scale, scale);
        p.fillRect(spaceRect(had, m_space), m_tpl.paper);
        paintOps(p, m_tpl.ops(spaceRect(0, m_space)), 1, false);
        p.restore();
    }
    if (m_space > 0) {
        p.setPen(QPen(c.accent, 1.6, Qt::DashLine));
        p.setBrush(Qt::NoBrush);
        p.drawRect(onScreen(spaceRect(0, m_space)));
    }
    // Die gezogene Kante
    const QRectF line = onScreen(spaceRect(m_space, m_space));
    p.setPen(QPen(c.accent, 3));
    p.drawLine(line.topLeft(), line.bottomRight());
    const QRectF g = gripRect();
    theme::shadow(p, g, 15, 1);
    p.setPen(QPen(c.onAccent, 2));
    p.setBrush(c.accent);
    p.drawRoundedRect(g, 15, 15);
    const QPointF m = g.center(), d = sideways() ? QPointF(0, 21) : QPointF(21, 0);
    theme::icon(p, sideways() ? "left" : "up", m - d, 22, c.onAccent);
    theme::icon(p, sideways() ? "right" : "down", m + d, 22, c.onAccent);
    p.setBrush(c.onAccent);
    p.setPen(Qt::NoPen);
    p.drawEllipse(m, 2.4, 2.4);
    // Wie viel es ist
    if (m_space > 0) {
        const QString t = QLocale().toString(m_space / kMm / 10, 'f', 1) + " cm  ·  " + QString::number(qRound(fraction() * 100)) + tr(" %");
        p.setFont(theme::font(15, 650));
        QRectF b(QPointF(), QSizeF(p.fontMetrics().horizontalAdvance(t) + 28, 38));
        const QRectF f = free().adjusted(6, 6, -6, -6);
        b.moveCenter(sideways() ? QPointF(m.x(), g.top() - 32) : QPointF(m.x(), m_side == 2 ? g.top() - 28 : g.bottom() + 28));
        b.moveLeft(std::clamp(b.left(), f.left(), std::max(f.left(), f.right() - b.width())));
        b.moveTop(std::clamp(b.top(), f.top(), std::max(f.top(), f.bottom() - b.height())));
        theme::shadow(p, b, 19, 1);
        p.setBrush(c.text);
        p.drawRoundedRect(b, 19, 19);
        p.setPen(c.panel);
        p.drawText(b, Qt::AlignCenter, t);
    }
}
