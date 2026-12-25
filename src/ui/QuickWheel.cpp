#include "QuickWheel.h"

#include "Sheets.h"
#include "Theme.h"
#include "core/Language.h"

#include <QContextMenuEvent>
#include <QMouseEvent>
#include <QPainter>
#include <QSettings>
#include <QtMath>
#include <cmath>

// Mitte, Aktionen, Stifte, Regler für die Stärke
constexpr double R0 = 34, RA = 68, RP = 116, RW = 149, kFull = 164;
constexpr double kChip = 21;
constexpr int kSlots = 8;
// Bogen für die Strichstärke: oben offen, 300 Grad
constexpr double kArc0 = 240, kArcLen = 300;
constexpr double kMinW = 0.3, kMaxW = 40;

const QVector<QuickWheel::ActionInfo> &QuickWheel::available()
{
    static const QVector<ActionInfo> a = {
        {"undo", "undo", "Rückgängig"},      {"redo", "redo", "Wiederholen"},      {"eraser", "eraser", "Radierer"},
        {"select", "select", "Auswählen"},   {"hand", "hand", "Verschieben"},      {"text", "text", "Text"},
        {"shape", "shapes", "Formen"},       {"mark", "mark", "Text markieren"}, {"addpage", "addpage", "Neue Seite"},
        {"extend", "sidenote", "Notizplatz"}, {"table", "table", "Tabelle"},       {"image", "image", "Bild"},
        {"snip", "snip", "Ausschnitt"},      {"paste", "paste", "Einfügen"},        {"fit", "fitwidth", "Seitenbreite"},
        {"search", "search", "Suchen"},      {"fullscreen", "fullscreen", "Vollbild"},
        {"focus", "fullscreen", "Vollbild"}, {"overview", "grid", "Seitenübersicht"},
        {"bookmark", "bookmark", "Lesezeichen"},
    };
    return a;
}

QuickWheel::QuickWheel(ToolState *t, QWidget *parent) : QWidget(parent), m_t(t)
{
    setAttribute(Qt::WA_NoMousePropagation);
    setCursor(Qt::ArrowCursor);
    new Shadow(this, R0, 2);
    QSettings s;
    m_slots = s.value("wheel/slots").toStringList();
    if (m_slots.size() != kSlots)
        m_slots = QStringList{"undo", "redo", "addpage", "extend", "select", "hand", "eraser", "shape"};
    m_hold.setSingleShot(true);
    m_hold.setInterval(520);
    connect(&m_hold, &QTimer::timeout, this, &QuickWheel::longPress);
    connect(t, &ToolState::stateChanged, this, [this] {
        m_chips.clear();
        update();
    });
    connect(t, &ToolState::toolChanged, this, qOverload<>(&QWidget::update));
    const QPointF rel = s.value("wheel/pos", QPointF(0.93, 0.8)).toPointF();
    m_open = false;
    applySize(QPointF(rel.x() * parent->width(), rel.y() * parent->height()));
}

void QuickWheel::applySize(const QPointF &c)
{
    const int d = int(2 * (m_open ? kFull : R0));
    setFixedSize(d, d);
    // Nur der Kreis selbst nimmt Eingaben an, die Ecken gehören der Seite darunter
    setMask(QRegion(rect().adjusted(-1, -1, 1, 1), QRegion::Ellipse));
    Shadow::of(this)->setShape(d / 2.0, m_open ? 3 : 2);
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
    if (m_open || m_moved)
        return;
    // Neben die Leisten rücken, auf dem kürzesten Weg, der im Fenster bleibt
    const QRect all = QRect(QPoint(), p).adjusted(4, 4, -4, -4);
    for (const QRect &bar : std::as_const(m_avoid)) {
        const QRect b = bar.adjusted(-8, -8, 8, 8), g = geometry();
        if (!b.intersects(g))
            continue;
        const QPoint ways[] = {{b.left() - g.width() - g.x(), 0}, {b.right() + 1 - g.x(), 0}, {0, b.top() - g.height() - g.y()}, {0, b.bottom() + 1 - g.y()}};
        QPoint best;
        for (const QPoint &w : ways)
            if (all.contains(g.translated(w)) && (best.isNull() || w.manhattanLength() < best.manhattanLength()))
                best = w;
        move(pos() + best);
    }
}

void QuickWheel::setAvoid(const QVector<QRect> &bars)
{
    m_avoid = bars;
    keepInside();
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
        m_opened.start();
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

QPointF QuickWheel::actionPos(int i) const { return polar(QRectF(rect()).center(), RA, slotAngle(i, kSlots)); }
QPointF QuickWheel::penPos(int i) const { return polar(QRectF(rect()).center(), RP, slotAngle(i, penCount())); }

QuickWheel::Hit QuickWheel::hitTest(const QPointF &p) const
{
    const QPointF d = p - QRectF(rect()).center();
    const double r = std::hypot(d.x(), d.y());
    if (!m_open)
        return {r <= R0 ? Center : Outside, 0};
    if (r <= R0 + 7)
        return {Center, 0};
    const double a = qRadiansToDegrees(std::atan2(-d.y(), d.x()));
    auto sector = [&](int n) { return int(std::fmod(std::round((90 - a) / (360.0 / n)) + 2 * n, n)); };
    if (r <= (RA + RP) / 2)
        return {ActionRing, sector(kSlots)};
    if (r <= RP + kChip + 1)
        return {PenRing, sector(penCount())};
    if (r <= kFull)
        return {WidthRing, 0};
    return {};
}

// Stift als Schriftprobe auf einem runden Stück Papier: zeigt Farbe, Stärke und Art zugleich
static void paintSample(QPainter &p, const PenPreset &q, const QPointF &c, double r)
{
    p.save();
    p.setPen(QPen(theme::dark() ? QColor(255, 255, 255, 60) : QColor(20, 30, 60, 38), 1));
    p.setBrush(Qt::white);
    p.drawEllipse(c, r, r);
    QPainterPath clip;
    clip.addEllipse(c, r - 1, r - 1);
    p.setClipPath(clip);
    Item it;
    it.type = ItemType::Stroke;
    it.pen = q.kind;
    it.color = q.color;
    it.opacity = q.opacity;
    it.dash = q.dash;
    it.nibAngle = q.nibAngle;
    it.width = std::clamp(q.width * 1.25, 1.2, r * 0.8);
    const bool flat = q.kind == PenKind::Highlighter;
    for (int i = 0; i <= 40; ++i) {
        const double t = i / 40.0;
        it.pts << StrokePoint{float(c.x() + r * (flat ? 1.3 : 0.62) * (2 * t - 1)), float(c.y() - r * (flat ? 0 : 0.34) * std::sin(t * 6.28)), float(0.25 + 0.5 * std::sin(t * 3.1))};
    }
    paintItem(p, *finalize(std::move(it)));
    p.restore();
}

void QuickWheel::paintEvent(QPaintEvent *)
{
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing);
    const theme::Colors &c = theme::colors();
    const QPointF m = QRectF(rect()).center();
    const double dpr = devicePixelRatioF();
    const PenPreset &pen = m_t->pen();
    const Tool tool = m_t->tool();
    // Proben einmal zeichnen und merken, der Kreis wird bei jedem Scrollen neu ausgegeben
    const auto chip = [&](int i, const QPointF &at, double r) {
        const int key = i * 100 + int(r);
        QPixmap &pm = m_chips[key];
        if (pm.isNull() || pm.devicePixelRatio() != dpr) {
            pm = QPixmap(qCeil((2 * r + 4) * dpr), qCeil((2 * r + 4) * dpr));
            pm.setDevicePixelRatio(dpr);
            pm.fill(Qt::transparent);
            QPainter q(&pm);
            q.setRenderHint(QPainter::Antialiasing);
            paintSample(q, m_t->pens()[i], {r + 2, r + 2}, r);
        }
        p.drawPixmap(at - QPointF(r + 2, r + 2), pm);
    };
    const auto disc = [&](const QPointF &at, double r, const QBrush &b, const QPen &pn = Qt::NoPen) {
        p.setPen(pn);
        p.setBrush(b);
        p.drawEllipse(at, r, r);
    };
    disc(m, m.x() - 0.5, c.panel, QPen(theme::dark() ? c.border : QColor(20, 24, 48, 22), 1));

    if (m_open) {
        for (double r : {(R0 + RA - kChip) / 2 + 2, (RA + RP) / 2})
            if (r > R0 + 8)
                disc(m, r, Qt::NoBrush, QPen(theme::mix(c.panel, c.border, 0.8), 1));
        // Aktionen
        for (int i = 0; i < kSlots; ++i) {
            const QString id = m_slots[i];
            const QPointF at = polar(m, RA, slotAngle(i, kSlots));
            const bool active = (id == "eraser" && tool == Tool::Eraser) || (id == "select" && tool == Tool::Select) || (id == "hand" && tool == Tool::Hand) ||
                                (id == "text" && tool == Tool::Text) || (id == "shape" && tool == Tool::Shape) || (id == "mark" && tool == Tool::TextMark) ||
                                (id == "snip" && tool == Tool::Snip);
            const bool pressed = m_press.zone == ActionRing && m_press.index == i;
            const bool off = (id == "undo" && !m_undo) || (id == "redo" && !m_redo);
            if (pressed || active)
                disc(at, 22, pressed ? c.pressed : c.soft);
            for (const ActionInfo &ai : available())
                if (ai.id == id) {
                    p.setOpacity(off ? 0.3 : 1);
                    theme::icon(p, ai.icon, at, 25, active ? c.accent : c.text);
                    p.setOpacity(1);
                }
        }
        // Stifte
        const int n = penCount();
        for (int i = 0; i < n; ++i) {
            const QPointF at = polar(m, RP, slotAngle(i, n));
            const bool sel = tool == Tool::Pen && m_t->penIndex() == i;
            if (sel)
                disc(at, kChip + 1.5, Qt::NoBrush, QPen(c.accent, 3));
            chip(i, at, m_press.zone == PenRing && m_press.index == i ? kChip - 4 : sel ? kChip - 2 : kChip - 1);
        }
        // Strichstärke
        const QRectF arc(m.x() - RW, m.y() - RW, 2 * RW, 2 * RW);
        p.setBrush(Qt::NoBrush);
        p.setPen(QPen(c.field, 7, Qt::SolidLine, Qt::RoundCap));
        p.drawArc(arc, int(kArc0 * 16), int(-kArcLen * 16));
        const double t = std::clamp(std::log(pen.width / kMinW) / std::log(kMaxW / kMinW), 0.0, 1.0);
        p.setPen(QPen(c.accent, 7, Qt::SolidLine, Qt::RoundCap));
        p.drawArc(arc, int(kArc0 * 16), int(-kArcLen * t * 16));
        const QPointF k = polar(m, RW, kArc0 - kArcLen * t);
        theme::shadow(p, QRectF(k.x() - 11, k.y() - 11, 22, 22), 11, 1);
        disc(k, 10, c.panel, QPen(c.accent, m_press.zone == WidthRing ? 5 : 3));
    }

    // Mitte: zeigt das aktuelle Werkzeug
    if (m_open && m_press.zone == WidthRing) {
        disc(m, R0 - 6, c.soft);
        p.setFont(theme::font(17, 700));
        p.setPen(c.accent);
        p.drawText(QRectF(m.x() - 30, m.y() - 12, 60, 24), Qt::AlignCenter, QLocale().toString(pen.width, 'f', 1));
    } else if (tool == Tool::Pen) {
        chip(m_t->penIndex(), m, R0 - 6);
    } else {
        static const QHash<int, QString> icons = {{int(Tool::Eraser), "eraser"}, {int(Tool::Select), "select"}, {int(Tool::Hand), "hand"},
                                                  {int(Tool::Shape), "shapes"},  {int(Tool::Text), "text"},     {int(Tool::TextMark), "mark"},
                                                  {int(Tool::Snip), "snip"}};
        disc(m, R0 - 6, c.soft);
        theme::icon(p, icons.value(int(tool)), m, 28, c.accent);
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
        keepInside();
        return;
    }
    const Hit now = hitTest(e->position());
    if (now.zone != h.zone || now.index != h.index)
        return;
    // Doppelt getippt? Am Rand rückt der Kreis beim Aufklappen nach innen, dann läge hier schon ein anderes Feld
    if (m_opened.isValid() && m_opened.elapsed() < 400 && QLineF(mapToParent(e->position()), property("home").toPointF()).length() < 16)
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
    QVector<MenuItem> l;
    for (const ActionInfo &a : available()) {
        MenuItem m{a.icon, lang::t(a.label), [this, slot, id = a.id] {
                       m_slots[slot] = id;
                       QSettings().setValue("wheel/slots", m_slots);
                       update();
                   }};
        m.checked = m_slots[slot] == a.id;
        l << m;
    }
    Menu::openAt(this, uiRoot(this)->mapFromGlobal(g), l, tr("Was soll hier liegen?"), 4);
}
