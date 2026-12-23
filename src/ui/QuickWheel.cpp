#include "QuickWheel.h"

#include "Theme.h"

#include <QContextMenuEvent>
#include <QMenu>
#include <QMouseEvent>
#include <QPainter>
#include <QSettings>
#include <QtMath>
#include <cmath>

constexpr double R0 = 31, R1a = 36, R1b = 82, R2a = 86, R2b = 128, R3a = 132, R3b = 149, kFull = 154;
constexpr int kSlots = 8;
// Bogen für die Strichstärke: oben offen, 300 Grad
constexpr double kArc0 = 240, kArcLen = 300;
constexpr double kMinW = 0.3, kMaxW = 40;

const QVector<QuickWheel::ActionInfo> &QuickWheel::available()
{
    static const QVector<ActionInfo> a = {
        {"undo", "undo", "Rückgängig"},      {"redo", "redo", "Wiederholen"},      {"eraser", "eraser", "Radierer"},
        {"select", "select", "Auswählen"},   {"hand", "hand", "Verschieben"},      {"text", "text", "Text"},
        {"shape", "shapes", "Formen"},       {"mark", "mark", "PDF-Text markieren"}, {"addpage", "addpage", "Seite hinzufügen"},
        {"extend", "sidenote", "Notizplatz"}, {"table", "table", "Tabelle"},       {"image", "image", "Bild einfügen"},
        {"snip", "snip", "PDF-Ausschnitt"},  {"paste", "copy", "Einfügen"},        {"fit", "fitwidth", "Seitenbreite"},
        {"search", "search", "Suchen"},      {"fullscreen", "fullscreen", "Vollbild"},
    };
    return a;
}

QuickWheel::QuickWheel(ToolState *t, QWidget *parent) : QWidget(parent), m_t(t)
{
    setAttribute(Qt::WA_NoMousePropagation);
    setCursor(Qt::ArrowCursor);
    QSettings s;
    m_slots = s.value("wheel/slots").toStringList();
    if (m_slots.size() != kSlots)
        m_slots = QStringList{"undo", "redo", "addpage", "extend", "select", "hand", "eraser", "shape"};
    m_hold.setSingleShot(true);
    m_hold.setInterval(520);
    connect(&m_hold, &QTimer::timeout, this, &QuickWheel::longPress);
    connect(t, &ToolState::stateChanged, this, qOverload<>(&QWidget::update));
    connect(t, &ToolState::toolChanged, this, qOverload<>(&QWidget::update));
    const QPointF rel = s.value("wheel/pos", QPointF(0.93, 0.8)).toPointF();
    m_open = false;
    applySize(QPointF(rel.x() * parent->width(), rel.y() * parent->height()));
}

void QuickWheel::applySize(const QPointF &c)
{
    const int d = m_open ? int(2 * kFull) : 68;
    setFixedSize(d, d);
    // Nur der Kreis selbst nimmt Eingaben an, die Ecken gehören der Seite darunter
    setMask(QRegion(rect().adjusted(1, 1, -1, -1), QRegion::Ellipse));
    move((c - QPointF(d / 2.0, d / 2.0)).toPoint());
    keepInside();
    update();
}

void QuickWheel::keepInside()
{
    if (!parentWidget() || parentWidget()->width() < 80)
        return;
    const QSize p = parentWidget()->size();
    if (!m_moved) { // bei Größenänderung die relative Lage halten
        const QPointF rel = QSettings().value("wheel/pos", QPointF(0.93, 0.8)).toPointF();
        if (!m_open)
            move((QPointF(rel.x() * p.width(), rel.y() * p.height()) - QPointF(width() / 2.0, height() / 2.0)).toPoint());
    }
    move(std::clamp(x(), 4, std::max(4, p.width() - width() - 4)), std::clamp(y(), 4, std::max(4, p.height() - height() - 4)));
}

void QuickWheel::setExpanded(bool on)
{
    if (m_open == on)
        return;
    const QPointF c = centerInParent();
    if (on) {
        // Lage merken, damit der Kreis nach dem Zuklappen wieder am alten Platz sitzt
        setProperty("home", c);
        m_open = true;
        applySize(c);
    } else {
        const bool wasMoved = property("movedOpen").toBool();
        const QPointF home = wasMoved ? c : property("home").toPointF();
        m_open = false;
        setProperty("movedOpen", false);
        applySize(home);
    }
    raise();
}

void QuickWheel::setUndoState(bool u, bool r)
{
    m_undo = u;
    m_redo = r;
    update();
}

static QPointF polar(const QPointF &c, double r, double deg)
{
    const double a = qDegreesToRadians(deg);
    return c + QPointF(std::cos(a) * r, -std::sin(a) * r);
}

static double slotAngle(int i, int n) { return 90 - 360.0 * i / n; } // Feld 0 oben, im Uhrzeigersinn

QPointF QuickWheel::actionPos(int i) const { return polar(QRectF(rect()).center(), (R1a + R1b) / 2, slotAngle(i, kSlots)); }
QPointF QuickWheel::penPos(int i) const { return polar(QRectF(rect()).center(), (R2a + R2b) / 2, slotAngle(i, penCount())); }

QuickWheel::Hit QuickWheel::hitTest(const QPointF &p) const
{
    const QPointF d = p - QRectF(rect()).center();
    const double r = std::hypot(d.x(), d.y());
    if (!m_open)
        return {r <= 34 ? Center : Outside, 0};
    if (r <= (R0 + R1a) / 2)
        return {Center, 0};
    const double a = qRadiansToDegrees(std::atan2(-d.y(), d.x()));
    auto sector = [&](int n) { return int(std::fmod(std::round((90 - a) / (360.0 / n)) + 2 * n, n)); };
    if (r <= (R1b + R2a) / 2)
        return {ActionRing, sector(kSlots)};
    if (r <= (R2b + R3a) / 2)
        return {PenRing, sector(penCount())};
    if (r <= kFull)
        return {WidthRing, 0};
    return {};
}

static QPainterPath ringSector(const QPointF &c, double r0, double r1, double mid, double span)
{
    const double pad = span >= 359 ? 0 : 1.2;
    QPainterPath p;
    const QRectF o(c.x() - r1, c.y() - r1, 2 * r1, 2 * r1), i(c.x() - r0, c.y() - r0, 2 * r0, 2 * r0);
    const double a0 = mid - span / 2 + pad, len = span - 2 * pad;
    p.arcMoveTo(o, a0);
    p.arcTo(o, a0, len);
    p.arcTo(i, a0 + len, -len);
    p.closeSubpath();
    return p;
}

void QuickWheel::paintEvent(QPaintEvent *)
{
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing);
    const theme::Colors &c = theme::colors();
    const QPointF m = QRectF(rect()).center();
    const double dpr = devicePixelRatioF();
    auto icon = [&](const QString &n, const QPointF &at, int size, const QColor &col) {
        p.drawPixmap(QPointF(at.x() - size / 2.0, at.y() - size / 2.0), theme::pixmap(n, size, col, dpr));
    };
    const PenPreset &pen = m_t->pen();
    const Tool tool = m_t->tool();

    if (m_open) {
        p.setPen(QPen(c.barBorder, 1));
        QColor bg = c.panel;
        bg.setAlpha(246);
        p.setBrush(bg);
        p.drawEllipse(m, kFull - 2, kFull - 2);

        // Aktionen
        for (int i = 0; i < kSlots; ++i) {
            const QString id = m_slots[i];
            const double a = slotAngle(i, kSlots);
            const bool active = (id == "eraser" && tool == Tool::Eraser) || (id == "select" && tool == Tool::Select) || (id == "hand" && tool == Tool::Hand) ||
                                (id == "text" && tool == Tool::Text) || (id == "shape" && tool == Tool::Shape) || (id == "mark" && tool == Tool::TextMark) ||
                                (id == "snip" && tool == Tool::Snip);
            const bool pressed = m_press.zone == ActionRing && m_press.index == i;
            const bool off = (id == "undo" && !m_undo) || (id == "redo" && !m_redo);
            p.setPen(Qt::NoPen);
            p.setBrush(pressed ? c.pressed : active ? c.checked : c.field);
            p.drawPath(ringSector(m, R1a, R1b, a, 360.0 / kSlots));
            for (const ActionInfo &ai : available())
                if (ai.id == id)
                    icon(ai.icon, polar(m, (R1a + R1b) / 2, a), 25, off ? c.barBorder : active ? c.accent : c.text);
        }
        // Stifte
        const int n = penCount();
        for (int i = 0; i < n; ++i) {
            const PenPreset &q = m_t->pens()[i];
            const double a = slotAngle(i, n);
            const bool sel = tool == Tool::Pen && m_t->penIndex() == i;
            const bool pressed = m_press.zone == PenRing && m_press.index == i;
            p.setPen(Qt::NoPen);
            p.setBrush(pressed ? c.pressed : sel ? c.checked : c.field);
            p.drawPath(ringSector(m, R2a, R2b, a, 360.0 / n));
            const QPointF at = polar(m, (R2a + R2b) / 2, a);
            QColor col = q.color;
            col.setAlphaF(float(0.35 + 0.65 * q.opacity));
            p.setPen(QPen(QColor(0, 0, 0, 45), 1));
            p.setBrush(col);
            if (q.kind == PenKind::Highlighter) {
                p.drawRoundedRect(QRectF(at.x() - 11, at.y() - 7, 22, 14), 3, 3);
            } else {
                const double r = std::clamp(4.5 + q.width * 1.5, 5.0, 13.0);
                if (q.kind == PenKind::Calligraphy) {
                    p.save();
                    p.translate(at);
                    p.rotate(-q.nibAngle);
                    p.drawEllipse(QPointF(0, 0), 13, 5);
                    p.restore();
                } else {
                    p.drawEllipse(at, r, r);
                }
            }
        }
        // Strichstärke
        const QRectF arc(m.x() - (R3a + R3b) / 2, m.y() - (R3a + R3b) / 2, R3a + R3b, R3a + R3b);
        p.setBrush(Qt::NoBrush);
        p.setPen(QPen(c.barBorder, 5, Qt::SolidLine, Qt::RoundCap));
        p.drawArc(arc, int(kArc0 * 16), int(-kArcLen * 16));
        const double t = std::clamp(std::log(pen.width / kMinW) / std::log(kMaxW / kMinW), 0.0, 1.0);
        p.setPen(QPen(c.accent, 5, Qt::SolidLine, Qt::RoundCap));
        p.drawArc(arc, int(kArc0 * 16), int(-kArcLen * t * 16));
        p.setPen(QPen(c.accent, 2));
        p.setBrush(c.panel);
        p.drawEllipse(polar(m, (R3a + R3b) / 2, kArc0 - kArcLen * t), 8, 8);
    } else {
        p.setOpacity(underMouse() ? 1 : 0.88);
    }

    // Mitte: zeigt das aktuelle Werkzeug
    p.setPen(QPen(m_open ? c.accent : c.barBorder, m_open ? 2 : 1.4));
    p.setBrush(c.panel);
    p.drawEllipse(m, R0 - 1, R0 - 1);
    if (tool == Tool::Pen) {
        QColor col = pen.color;
        col.setAlphaF(float(0.35 + 0.65 * pen.opacity));
        p.setPen(QPen(QColor(0, 0, 0, 50), 1));
        p.setBrush(col);
        const double r = pen.kind == PenKind::Highlighter ? 17 : std::clamp(8 + pen.width * 1.4, 9.0, 21.0);
        if (pen.kind == PenKind::Highlighter)
            p.drawRoundedRect(QRectF(m.x() - 16, m.y() - 9, 32, 18), 4, 4);
        else
            p.drawEllipse(m, r, r);
        if (m_open && m_press.zone == WidthRing) {
            QFont f = font();
            f.setPixelSize(12);
            f.setBold(true);
            p.setFont(f);
            p.setPen(pen.color.lightness() > 140 ? Qt::black : Qt::white);
            p.drawText(QRectF(m.x() - 24, m.y() - 10, 48, 20), Qt::AlignCenter, QLocale().toString(pen.width, 'f', 1));
        }
    } else {
        static const QHash<int, QString> icons = {{int(Tool::Eraser), "eraser"}, {int(Tool::Select), "select"}, {int(Tool::Hand), "hand"},
                                                  {int(Tool::Shape), "shapes"},  {int(Tool::Text), "text"},     {int(Tool::TextMark), "mark"},
                                                  {int(Tool::Snip), "snip"}};
        icon(icons.value(int(tool)), m, 30, c.accent);
    }
}

void QuickWheel::setWidthFromPos(const QPointF &p)
{
    const QPointF d = p - QRectF(rect()).center();
    double a = kArc0 - qRadiansToDegrees(std::atan2(-d.y(), d.x()));
    a = std::fmod(a + 720, 360);
    if (a > kArcLen)
        a = a > (kArcLen + 360) / 2 ? 0 : kArcLen;
    PenPreset q = m_t->pen();
    q.width = std::round(kMinW * std::pow(kMaxW / kMinW, a / kArcLen) * 10) / 10;
    m_t->updatePen(m_t->penIndex(), q);
}

void QuickWheel::mousePressEvent(QMouseEvent *e)
{
    if (e->button() != Qt::LeftButton)
        return;
    m_press = hitTest(e->position());
    m_pressPos = e->position();
    m_grab = e->position();
    m_moved = m_long = false;
    if (m_press.zone == WidthRing)
        setWidthFromPos(e->position());
    else if (m_press.zone == ActionRing || m_press.zone == PenRing)
        m_hold.start();
    update();
}

void QuickWheel::mouseMoveEvent(QMouseEvent *e)
{
    if (!(e->buttons() & Qt::LeftButton))
        return;
    if (m_press.zone == WidthRing) {
        setWidthFromPos(e->position());
        return;
    }
    if (!m_moved && QLineF(e->position(), m_pressPos).length() > 7) {
        m_moved = true;
        m_hold.stop();
    }
    if (m_moved && m_press.zone == Center) {
        const QPoint to = mapToParent((e->position() - m_grab).toPoint());
        const QSize s = parentWidget()->size();
        move(std::clamp(to.x(), 4, std::max(4, s.width() - width() - 4)), std::clamp(to.y(), 4, std::max(4, s.height() - height() - 4)));
    }
}

void QuickWheel::mouseReleaseEvent(QMouseEvent *e)
{
    m_hold.stop();
    const Hit h = m_press;
    m_press = {};
    update();
    if (m_long)
        return;
    if (h.zone == Center) {
        if (m_moved) {
            const QPointF c = centerInParent();
            QSettings().setValue("wheel/pos", QPointF(c.x() / parentWidget()->width(), c.y() / parentWidget()->height()));
            if (m_open)
                setProperty("movedOpen", true);
        } else {
            setExpanded(!m_open);
        }
        m_moved = false;
        return;
    }
    const Hit now = hitTest(e->position());
    if (now.zone != h.zone || now.index != h.index)
        return;
    if (h.zone == ActionRing)
        emit triggered(m_slots[h.index]);
    else if (h.zone == PenRing)
        m_t->selectPen(h.index);
}

void QuickWheel::longPress()
{
    m_long = true;
    const Hit h = m_press;
    m_press = {};
    update();
    if (h.zone == PenRing)
        emit editPen(h.index, mapToGlobal(m_pressPos.toPoint()));
    else if (h.zone == ActionRing)
        chooseAction(h.index, mapToGlobal(m_pressPos.toPoint()));
}

void QuickWheel::contextMenuEvent(QContextMenuEvent *e)
{
    const Hit h = hitTest(e->pos());
    if (h.zone == PenRing)
        emit editPen(h.index, e->globalPos());
    else if (h.zone == ActionRing)
        chooseAction(h.index, e->globalPos());
}

void QuickWheel::chooseAction(int slot, const QPoint &g)
{
    auto *m = new QMenu(window());
    m->setAttribute(Qt::WA_DeleteOnClose);
    for (const ActionInfo &a : available()) {
        QAction *act = m->addAction(theme::icon(a.icon), a.label);
        act->setCheckable(true);
        act->setChecked(m_slots[slot] == a.id);
        connect(act, &QAction::triggered, this, [this, slot, id = a.id] {
            m_slots[slot] = id;
            QSettings().setValue("wheel/slots", m_slots);
            update();
        });
    }
    m->popup(g);
}
