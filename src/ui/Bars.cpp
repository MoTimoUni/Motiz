#include "Bars.h"

#include "Theme.h"

#include <QContextMenuEvent>
#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>
#include <QSettings>

using theme::colors;

// ================================================================ Stift

void paintPen(QPainter &p, const PenPreset &q, double cx, double top, double bottom)
{
    p.save();
    p.translate(cx, top);
    const double h = bottom - top;
    const bool dk = theme::dark();
    const QColor ink = q.color;
    QPen edge(Qt::NoPen);
    if (dk ? ink.lightness() < 95 : ink.lightness() > 215)
        edge = QPen(dk ? QColor(255, 255, 255, 110) : QColor(0, 0, 0, 80), 0.9);
    const auto barrel = [&](double w, const QColor &a, const QColor &b) {
        QLinearGradient g(-w / 2, 0, w / 2, 0);
        g.setColorAt(0, a);
        g.setColorAt(0.35, theme::mix(a, Qt::white, dk ? 0.12 : 0.75));
        g.setColorAt(1, b);
        return QBrush(g);
    };
    const QColor a = dk ? QColor("#6A7080") : QColor("#D3D7E0"), b = dk ? QColor("#454955") : QColor("#B4BAC8");
    const auto body = [&](double y, double w, const QBrush &br, double r = 4) {
        p.setPen(Qt::NoPen);
        p.setBrush(br);
        QPainterPath s;
        s.setFillRule(Qt::WindingFill);
        s.addRoundedRect(QRectF(-w / 2, y, w, std::max(h - y, 8.0)), r, r);
        s.addRect(QRectF(-w / 2, y + 6, w, std::max(h - y - 6, 2.0)));
        p.drawPath(s);
    };
    const auto poly = [&](const QPolygonF &g, const QBrush &br, const QPen &pen) {
        p.setPen(pen);
        p.setBrush(br);
        p.drawPolygon(g);
    };
    const auto band = [&](double y, double w, double bh) {
        p.setPen(Qt::NoPen);
        p.setBrush(ink);
        p.drawRect(QRectF(-w / 2, y, w, bh));
        if (edge.style() != Qt::NoPen) {
            p.setPen(edge);
            p.drawLine(QPointF(-w / 2, y), QPointF(w / 2, y));
            p.drawLine(QPointF(-w / 2, y + bh), QPointF(w / 2, y + bh));
        }
    };
    p.setRenderHint(QPainter::Antialiasing);
    switch (q.kind) {
    case PenKind::Highlighter: {
        poly({{-7.5, 13}, {7.5, 13}, {7.5, 1}, {-7.5, 6}}, ink, edge);
        poly({{-10.5, 20}, {10.5, 20}, {8.5, 12}, {-8.5, 12}}, barrel(20, a, b), Qt::NoPen);
        body(19, 26, barrel(26, a, b), 5);
        band(27, 26, 9);
        break;
    }
    case PenKind::Pencil: {
        body(19, 19, ink, 2);
        p.fillRect(QRectF(-3.2, 21, 6.4, h), QColor(255, 255, 255, 60));
        p.fillRect(QRectF(5.5, 21, 4, h), QColor(0, 0, 0, 45));
        poly({{-9.5, 21}, {9.5, 21}, {2.8, 6.5}, {-2.8, 6.5}}, QColor("#EBCB9F"), Qt::NoPen);
        poly({{-2.9, 6.7}, {2.9, 6.7}, {0, 0}}, ink, edge);
        break;
    }
    case PenKind::Brush: {
        QPainterPath s(QPointF(-6.5, 17));
        s.cubicTo(-9, 9, -2, 8, 0, 0);
        s.cubicTo(2, 8, 9, 9, 6.5, 17);
        s.closeSubpath();
        p.setPen(edge);
        p.setBrush(ink);
        p.drawPath(s);
        body(16, 13, barrel(13, QColor("#D9B871"), QColor("#A98438")), 2);
        body(25, 17, barrel(17, a, b), 5);
        band(31, 17, 5);
        break;
    }
    case PenKind::Fountain:
    case PenKind::Calligraphy: {
        QPainterPath s;
        if (q.kind == PenKind::Fountain) {
            s.moveTo(-6, 17);
            s.cubicTo(-7, 9, -2, 6, 0, 0);
            s.cubicTo(2, 6, 7, 9, 6, 17);
        } else {
            s.addPolygon(QPolygonF({{-7, 17}, {-8, 6}, {8, 1}, {7, 17}}));
        }
        s.closeSubpath();
        p.setPen(edge);
        p.setBrush(ink);
        p.drawPath(s);
        p.setPen(QPen(ink.lightness() > 150 ? QColor(0, 0, 0, 130) : QColor(255, 255, 255, 190), 1));
        p.drawLine(QPointF(0, 5), QPointF(0, 11));
        p.drawEllipse(QPointF(0, 12), 1.3, 1.3);
        poly({{-9, 27}, {9, 27}, {7, 16}, {-7, 16}}, barrel(18, QColor(dk ? "#8C93A5" : "#5D6474"), QColor(dk ? "#5F6575" : "#373C49")), Qt::NoPen);
        body(25, 21, barrel(21, a, b));
        band(31, 21, 5);
        break;
    }
    default:
        poly({{-1.3, 0}, {1.3, 0}, {2.6, 6}, {-2.6, 6}}, QColor(dk ? "#C9CEDA" : "#7D8493"), Qt::NoPen);
        poly({{-9, 20}, {9, 20}, {3.2, 5}, {-3.2, 5}}, ink, edge);
        body(19, 20, barrel(20, a, b), 3);
        band(27, 20, 5);
    }
    p.restore();
}

// ================================================================ Stiftehalter

PenTray::PenTray(ToolState *t, QWidget *parent) : QWidget(parent), m_t(t)
{
    setObjectName("pens");
    setFocusPolicy(Qt::NoFocus);
    m_hold.setSingleShot(true);
    m_hold.setInterval(420);
    connect(&m_hold, &QTimer::timeout, this, [this] {
        if (m_press >= 0 && m_press < m_t->pens().size() && !m_moved) {
            m_drag = m_press;
            update();
        }
    });
    connect(t, &ToolState::stateChanged, this, qOverload<>(&QWidget::update));
    connect(t, &ToolState::toolChanged, this, qOverload<>(&QWidget::update));
}

void PenTray::setTurn(int d)
{
    m_turn = d;
    m_off = 0;
    update();
}

QRect PenTray::penRect(int i) const
{
    // Bei viel Platz mittig, sonst verschiebbar
    const int pad = std::max(0, (length() - contentLength()) / 2), o = pad + i * kCell - qRound(m_off);
    return vertical() ? QRect(0, o, width(), kCell) : QRect(o, 0, kCell, height());
}

int PenTray::at(double pos) const
{
    const int pad = std::max(0, (length() - contentLength()) / 2);
    const int i = qFloor((pos - pad + m_off) / kCell);
    return i >= 0 && i <= m_t->pens().size() ? i : -1;
}

void PenTray::scrollTo(double o)
{
    m_off = std::clamp<double>(o, 0, std::max(0, contentLength() - length()));
    update();
}

void PenTray::showCurrent()
{
    const QRect r = penRect(m_t->penIndex());
    const double a = vertical() ? r.top() : r.left(), b = a + kCell;
    if (a < 14)
        scrollTo(m_off + a - 14);
    else if (b > length() - 14)
        scrollTo(m_off + b - length() + 14);
}

void PenTray::resizeEvent(QResizeEvent *) { showCurrent(); }

void PenTray::paintEvent(QPaintEvent *)
{
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing);
    const theme::Colors &c = colors();
    const int n = int(m_t->pens().size());
    const double thick = vertical() ? width() : height();
    const int target = m_drag >= 0 ? std::clamp(at(m_now) < 0 ? m_drag : at(m_now), 0, n - 1) : -1;
    const auto draw = [&](int i, double center, bool lifted) {
        p.save();
        if (vertical()) {
            p.translate(thick / 2, center);
            p.rotate(m_turn);
        } else {
            p.translate(center, thick / 2);
        }
        const bool sel = m_t->tool() == Tool::Pen && m_t->penIndex() == i;
        const double bottom = thick / 2, top = lifted ? -bottom + 3 : sel ? -bottom + 9 : -bottom + 23;
        if (sel && !lifted) {
            QPainterPath s;
            s.addRoundedRect(QRectF(-kCell / 2.0 + 1, -bottom + 4, kCell - 2, thick + 10), 14, 14);
            p.setPen(Qt::NoPen);
            p.setBrush(c.soft);
            p.drawPath(s);
        } else if (m_press == i && !m_moved) {
            p.setPen(Qt::NoPen);
            p.setBrush(c.field);
            p.drawRoundedRect(QRectF(-kCell / 2.0 + 1, -bottom + 4, kCell - 2, thick + 10), 14, 14);
        }
        paintPen(p, m_t->pens()[i], 0, top, bottom + 6);
        p.restore();
    };
    for (int i = 0; i < n; ++i) {
        if (i == m_drag)
            continue;
        int slot = i;
        if (m_drag >= 0) // die anderen machen Platz
            slot = i > m_drag && i <= target ? i - 1 : i < m_drag && i >= target ? i + 1 : i;
        const QRectF r = penRect(slot);
        if (r.intersects(rect()))
            draw(i, vertical() ? r.center().y() : r.center().x(), false);
    }
    if (m_drag >= 0)
        draw(m_drag, m_now, true);
    theme::icon(p, "plus", QRectF(penRect(n)).center(), 20, c.dim);
    // Rand ausblenden, wenn dort noch Stifte kommen
    const auto fade = [&](bool end) {
        const QRectF r = vertical() ? QRectF(0, end ? height() - 22 : 0, width(), 22) : QRectF(end ? width() - 22 : 0, 0, 22, height());
        QLinearGradient g = vertical() ? QLinearGradient(r.topLeft(), r.bottomLeft()) : QLinearGradient(r.topLeft(), r.topRight());
        QColor clear = c.panel;
        clear.setAlpha(0);
        g.setColorAt(end ? 0 : 1, clear);
        g.setColorAt(end ? 1 : 0, c.panel);
        p.fillRect(r, g);
    };
    if (m_off > 1)
        fade(false);
    if (m_off < contentLength() - length() - 1)
        fade(true);
}

void PenTray::mousePressEvent(QMouseEvent *e)
{
    if (e->button() != Qt::LeftButton)
        return;
    m_start = m_now = along(e->position());
    m_startOff = m_off;
    m_press = at(m_start);
    m_moved = false;
    m_drag = -1;
    m_hold.start();
    update();
}

void PenTray::mouseMoveEvent(QMouseEvent *e)
{
    if (m_press < 0 && !m_moved)
        return;
    m_now = along(e->position());
    if (std::abs(m_now - m_start) > 9 && !m_moved) {
        m_moved = true;
        m_hold.stop();
    }
    if (m_drag >= 0) {
        if (m_now > length() - 20)
            scrollTo(m_off + 6);
        else if (m_now < 20)
            scrollTo(m_off - 6);
        update();
    } else if (m_moved) {
        scrollTo(m_startOff - (m_now - m_start));
    }
}

void PenTray::mouseReleaseEvent(QMouseEvent *)
{
    m_hold.stop();
    const int i = m_press, d = m_drag, n = int(m_t->pens().size());
    const bool moved = m_moved;
    m_press = m_drag = -1;
    m_moved = false;
    update();
    if (d >= 0) {
        if (!moved)
            emit edit(d);
        else if (const int to = at(m_now); to >= 0)
            m_t->movePen(d, std::min(to, n - 1));
        return;
    }
    if (moved || i < 0 || i != at(m_now))
        return;
    if (i == n) {
        m_t->addPen(m_t->pen());
        showCurrent();
        emit edit(m_t->penIndex());
    } else if (m_t->tool() == Tool::Pen && m_t->penIndex() == i) {
        emit edit(i);
    } else {
        m_t->selectPen(i);
        showCurrent();
    }
}

void PenTray::contextMenuEvent(QContextMenuEvent *e)
{
    if (const int i = at(along(e->pos())); i >= 0 && i < m_t->pens().size())
        emit edit(i);
}

// ================================================================ Werkzeugleiste

// Anfasser: ziehen verschiebt die Leiste an einen anderen Rand, antippen öffnet ihre Einstellungen
class DockGrip : public QWidget {
public:
    explicit DockGrip(Dock *d) : QWidget(d), m_d(d)
    {
        setObjectName("dock-grip");
        setAttribute(Qt::WA_NoMousePropagation);
        setCursor(Qt::OpenHandCursor);
    }
protected:
    void paintEvent(QPaintEvent *) override
    {
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing);
        p.setPen(Qt::NoPen);
        p.setBrush(theme::mix(colors().border, colors().dim, 0.35));
        const QPointF c = QRectF(rect()).center();
        const QSizeF s = m_d->vertical() ? QSizeF(26, 4) : QSizeF(4, 26);
        p.drawRoundedRect(QRectF(c.x() - s.width() / 2, c.y() - s.height() / 2, s.width(), s.height()), 2, 2);
    }
    void mousePressEvent(QMouseEvent *e) override
    {
        m_start = e->globalPosition();
        m_drag = false;
    }
    void mouseMoveEvent(QMouseEvent *e) override
    {
        if (!m_drag && QLineF(m_start, e->globalPosition()).length() > 10)
            m_drag = true;
        if (m_drag)
            m_d->dragTo(m_d->parentWidget()->mapFromGlobal(e->globalPosition().toPoint()));
    }
    void mouseReleaseEvent(QMouseEvent *e) override
    {
        if (m_drag)
            m_d->drop(m_d->parentWidget()->mapFromGlobal(e->globalPosition().toPoint()));
        else
            emit m_d->menuRequested(this);
        m_drag = false;
    }
private:
    Dock *m_d;
    QPointF m_start;
    bool m_drag = false;
};

Dock::Dock(ToolState *t, QWidget *stage) : Surface(stage, 24, 2), m_t(t)
{
    setObjectName("dock");
    m_edge = Edge(std::clamp(QSettings().value("dock/edge", int(Top)).toInt(), 0, 3));
    m_grip = new DockGrip(this);
    setProperty("popupSide", 0);
}

bool Dock::captions() { return QSettings().value("dock/captions", true).toBool(); }

void Dock::setCaptions(bool on)
{
    QSettings().setValue("dock/captions", on);
    place();
}

IconButton *Dock::add(IconButton *b)
{
    b->setParent(this);
    m_parts << Part{b};
    return b;
}

void Dock::setShown(QWidget *w, bool on)
{
    if (w->isHidden() != on)
        return;
    w->setVisible(on);
    place();
}

void Dock::addLine() { m_parts << Part{nullptr}; }

void Dock::addTray()
{
    m_tray = new PenTray(m_t, this);
    m_parts << Part{m_tray};
}

void Dock::setEdge(Edge e)
{
    m_edge = e;
    QSettings().setValue("dock/edge", int(e));
    place();
}

QMargins Dock::reserve() const
{
    const int r = kThick + kGap + 4;
    return isHidden() ? QMargins() : QMargins(m_edge == Left ? r : 0, m_edge == Top ? r : 0, m_edge == Right ? r : 0, m_edge == Bottom ? r : 0);
}

void Dock::place()
{
    static const int sides[] = {0, 1, 2, 3}; // unten, darüber, rechts, links davon öffnen
    setProperty("popupSide", sides[m_edge]);
    const QSize st = parentWidget()->size();
    const bool v = vertical();
    const int room = (v ? st.height() : st.width()) - 2 * kGap;
    m_tray->setTurn(m_edge == Left ? 90 : m_edge == Right ? -90 : 0);

    // Beschriftung, wenn alles hineinpasst; sonst erst ohne, dann schmaler, zuletzt rollen die Stifte
    constexpr int kGrip = 30, kLine = 11;
    int total = 0, tray = m_tray->contentLength() + 8;
    const auto measure = [&](bool cap, int size) {
        int s = kGrip + 8;
        for (const Part &p : std::as_const(m_parts)) {
            if (!p.w) {
                s += kLine;
            } else if (auto *b = qobject_cast<IconButton *>(p.w); b && !b->isHidden()) {
                b->setCaption(cap);
                b->setSize(size);
                s += (v ? b->sizeHint().height() : b->sizeHint().width()) + 1;
            }
        }
        return s;
    };
    total = measure(captions(), 52);
    if (total + tray > room) {
        total = measure(false, 48);
        if (total + tray > room)
            total = measure(false, 52);
    }
    if (total + std::min(tray, 4 * PenTray::kCell) > room)
        total = measure(false, 46);
    tray = std::clamp(tray, 2 * PenTray::kCell, std::max(2 * PenTray::kCell, room - total));
    total += tray;

    const auto rectAt = [&](int pos, int len, int thick) {
        const int o = (kThick - thick) / 2;
        return v ? QRect(o, pos, thick, len) : QRect(pos, o, len, thick);
    };
    m_grip->setGeometry(rectAt(0, kGrip, kThick));
    int pos = kGrip;
    for (Part &p : m_parts) {
        p.pos = pos;
        if (!p.w) {
            pos += kLine;
        } else if (p.w == m_tray) {
            m_tray->setGeometry(rectAt(pos, tray, kThick - 2));
            pos += tray;
        } else if (!p.w->isHidden()) {
            const QSize s = p.w->sizeHint();
            const int len = v ? s.height() : s.width();
            p.w->setGeometry(rectAt(pos, len, v ? s.width() : s.height()));
            pos += len + 1;
        }
    }
    const QSize size = v ? QSize(kThick, std::min(total, room)) : QSize(std::min(total, room), kThick);
    if (!m_dragging) {
        const int cx = (st.width() - size.width()) / 2, cy = (st.height() - size.height()) / 2;
        const QPoint at = m_edge == Top ? QPoint(cx, kGap) : m_edge == Bottom ? QPoint(cx, st.height() - size.height() - kGap)
                          : m_edge == Left ? QPoint(kGap, cy) : QPoint(st.width() - size.width() - kGap, cy);
        setGeometry(QRect(at, size));
    } else {
        resize(size);
    }
    m_tray->showCurrent();
    update();
    emit moved();
}

void Dock::dragTo(const QPoint &p)
{
    m_dragging = true;
    const QSize s = parentWidget()->size();
    // Nächster Rand, Seiten etwas bevorzugt, weil sie weiter weg sind
    const double d[4] = {double(p.y()) / s.height(), 1 - double(p.y()) / s.height(), double(p.x()) / s.width(), 1 - double(p.x()) / s.width()};
    const Edge e = Edge(std::min_element(d, d + 4) - d);
    if (e != m_edge) {
        m_edge = e;
        place();
    }
    const QPoint g = m_grip->geometry().center();
    move(std::clamp(p.x() - g.x(), 0, std::max(0, s.width() - width())), std::clamp(p.y() - g.y(), 0, std::max(0, s.height() - height())));
}

void Dock::drop(const QPoint &p)
{
    dragTo(p);
    m_dragging = false;
    setEdge(m_edge);
}

void Dock::paintEvent(QPaintEvent *e)
{
    Surface::paintEvent(e);
    QPainter p(this);
    for (const Part &q : std::as_const(m_parts))
        if (!q.w)
            p.fillRect(vertical() ? QRectF(16, q.pos + 6, kThick - 32, 1) : QRectF(q.pos + 6, 16, 1, kThick - 32), colors().border);
}

// ================================================================ Tabs

TabStrip::TabStrip(QWidget *parent) : QWidget(parent)
{
    setObjectName("tabs");
    setFixedHeight(56);
    setSizePolicy(QSizePolicy::Preferred, QSizePolicy::Fixed);
    m_hold.setSingleShot(true);
    m_hold.setInterval(480);
    connect(&m_hold, &QTimer::timeout, this, [this] {
        if (m_press >= 0 && !m_moved) {
            m_long = true;
            emit menuRequested(m_press, tabRect(m_press));
        }
    });
}

void TabStrip::setTabs(const QStringList &t, int cur)
{
    m_titles = t;
    m_cur = cur;
    updateGeometry();
    reveal();
    update();
}

int TabStrip::natural(int i) const
{
    return std::clamp(QFontMetrics(theme::font(14, 650)).horizontalAdvance(m_titles[i]) + (i == m_cur ? 72 : 34), i == m_cur ? 140 : 90, 250);
}

int TabStrip::total() const
{
    int w = 0;
    for (int i = 0; i < m_titles.size(); ++i)
        w += natural(i) + 4;
    return w;
}

double TabStrip::shrink() const { return std::clamp(double(width()) / std::max(1, total()), 0.62, 1.0); }

QSize TabStrip::sizeHint() const { return {total(), 56}; }

QRect TabStrip::tabRect(int i) const
{
    double x = -m_off;
    const double k = shrink();
    for (int j = 0; j < i; ++j)
        x += (natural(j) + 4) * k;
    return QRectF(x, 5, natural(i) * k, 46).toRect();
}

QRect TabStrip::closeRect(int i) const
{
    const QRect r = tabRect(i);
    return {r.right() - 47, 2, 48, 52};
}

void TabStrip::reveal()
{
    const double max = std::max(0.0, total() * shrink() - width());
    m_off = std::clamp(m_off, 0.0, max);
    if (m_cur < 0 || m_cur >= m_titles.size())
        return;
    const QRect r = tabRect(m_cur);
    if (r.left() < 0)
        m_off += r.left();
    else if (r.right() > width())
        m_off += r.right() - width();
    m_off = std::clamp(m_off, 0.0, max);
}

int TabStrip::tabAt(const QPoint &p) const
{
    for (int i = 0; i < m_titles.size(); ++i)
        if (tabRect(i).adjusted(-2, -6, 2, 6).contains(p))
            return i;
    return -1;
}

void TabStrip::paintEvent(QPaintEvent *)
{
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing);
    const theme::Colors &c = colors();
    for (int i = 0; i < m_titles.size(); ++i) {
        const QRectF r = tabRect(i);
        const bool cur = i == m_cur;
        p.setPen(Qt::NoPen);
        if (cur) {
            theme::shadow(p, r, 13, 1);
            p.setBrush(theme::dark() ? c.field : c.panel);
            p.drawRoundedRect(r, 13, 13);
        } else {
            p.setBrush(m_press == i && !m_moved ? c.pressed : theme::mix(c.bar, c.text, 0.045));
            p.drawRoundedRect(r, 13, 13);
        }
        p.setFont(theme::font(14, cur ? 650 : 550));
        p.setPen(cur ? c.text : c.dim);
        const QRectF t = r.adjusted(16, 0, cur ? -48 : -14, 0);
        p.drawText(t, Qt::AlignLeft | Qt::AlignVCenter, p.fontMetrics().elidedText(m_titles[i], Qt::ElideMiddle, int(t.width())));
        if (cur) {
            const QPointF x = QRectF(closeRect(i)).center();
            if (m_press == i && m_onClose) {
                p.setPen(Qt::NoPen);
                p.setBrush(c.pressed);
                p.drawEllipse(x, 18, 18);
            }
            theme::icon(p, "close", x, 20, c.dim);
        }
    }
}

void TabStrip::mousePressEvent(QMouseEvent *e)
{
    if (e->button() != Qt::LeftButton)
        return;
    m_press = tabAt(e->pos());
    if (m_press < 0) // daneben gegriffen: die Kopfzeile verschiebt das Fenster
        return e->ignore();
    m_onClose = m_press >= 0 && m_press == m_cur && closeRect(m_press).contains(e->pos());
    m_moved = m_long = false;
    m_start = e->position().x();
    m_startOff = m_off;
    if (m_press >= 0 && !m_onClose)
        m_hold.start();
    update();
}

void TabStrip::mouseMoveEvent(QMouseEvent *e)
{
    if (m_press < 0)
        return e->ignore();
    const double d = e->position().x() - m_start;
    if (!m_moved && std::abs(d) > 9) {
        m_moved = true;
        m_hold.stop();
    }
    if (m_moved && !m_long) {
        m_off = std::clamp(m_startOff - d, 0.0, std::max(0.0, total() * shrink() - width()));
        update();
    }
}

void TabStrip::mouseDoubleClickEvent(QMouseEvent *e)
{
    if (tabAt(e->pos()) < 0)
        e->ignore();
    else
        mousePressEvent(e);
}

void TabStrip::mouseReleaseEvent(QMouseEvent *e)
{
    if (m_press < 0)
        e->ignore();
    m_hold.stop();
    const int i = m_press;
    const bool close = m_onClose, skip = m_moved || m_long;
    m_press = -1;
    m_onClose = m_moved = m_long = false;
    update();
    if (skip || i < 0 || i != tabAt(e->pos()))
        return;
    if (close)
        emit closeRequested(i);
    else if (i == m_cur)
        emit menuRequested(i, tabRect(i));
    else
        emit activated(i);
}

void TabStrip::contextMenuEvent(QContextMenuEvent *e)
{
    if (const int i = tabAt(e->pos()); i >= 0)
        emit menuRequested(i, tabRect(i));
}
