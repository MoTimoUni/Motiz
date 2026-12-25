#include "Widgets.h"

#include "Keyboard.h"
#include "Sheets.h"
#include "Theme.h"

#include <QAbstractItemView>
#include <QApplication>
#include <QContextMenuEvent>
#include <QDesktopServices>
#include <QLabel>
#include <QLineEdit>
#include <QMainWindow>
#include <QMetaMethod>
#include <QMouseEvent>
#include <QPainter>
#include <QScrollArea>
#include <QScrollBar>
#include <QSettings>
#include <QVariantAnimation>
#include <cmath>

using theme::colors;

QWidget *uiRoot(QWidget *w)
{
    auto *m = qobject_cast<QMainWindow *>(w->window());
    return m && m->centralWidget() ? m->centralWidget() : w->window();
}

QLabel *heading(const QString &t)
{
    auto *l = new QLabel(t);
    l->setObjectName("heading");
    return l;
}

QLabel *dimLabel(const QString &t)
{
    auto *l = new QLabel(t);
    l->setObjectName("dim");
    l->setWordWrap(true);
    return l;
}

// ================================================================ Schatten und Flächen

Shadow::Shadow(QWidget *target, double radius, int level) : QWidget(target->parentWidget()), m_t(target), m_r(radius), m_level(level)
{
    setObjectName("shadow");
    setAttribute(Qt::WA_TransparentForMouseEvents);
    setAttribute(Qt::WA_NoSystemBackground);
    setFocusPolicy(Qt::NoFocus);
    target->installEventFilter(this);
    target->setProperty("shadow", QVariant::fromValue<QObject *>(this));
    connect(target, &QObject::destroyed, this, &QObject::deleteLater);
    hide();
}

Shadow *Shadow::of(QWidget *t) { return static_cast<Shadow *>(t->property("shadow").value<QObject *>()); }

void Shadow::setShape(double radius, int level)
{
    m_r = radius;
    m_level = level;
    follow();
    update();
}

void Shadow::follow()
{
    const int m = theme::shadowMargin(m_level);
    setGeometry(m_t->geometry().adjusted(-m, -m, m, m));
}

bool Shadow::eventFilter(QObject *o, QEvent *e)
{
    if (o != m_t)
        return false;
    switch (e->type()) {
    case QEvent::Move:
    case QEvent::Resize: follow(); break;
    case QEvent::Show:
        follow();
        stackUnder(m_t);
        show();
        break;
    case QEvent::Hide:
        if (m_t->isHidden())
            hide();
        break;
    case QEvent::ZOrderChange: stackUnder(m_t); break;
    default: break;
    }
    return false;
}

void Shadow::paintEvent(QPaintEvent *)
{
    QPainter p(this);
    p.setOpacity(m_s);
    const int m = theme::shadowMargin(m_level);
    theme::shadow(p, QRectF(rect()).adjusted(m, m, -m, -m), m_r, m_level);
}

Surface::Surface(QWidget *parent, double radius, int level) : QWidget(parent), m_radius(radius)
{
    setAttribute(Qt::WA_NoMousePropagation);
    setCursor(Qt::ArrowCursor);
    if (parent && level > 0)
        new Shadow(this, radius, level);
}

void Surface::paintEvent(QPaintEvent *)
{
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing);
    QColor bg = colors().panel;
    bg.setAlphaF(float(m_alpha));
    p.setBrush(bg);
    p.setPen(QPen(theme::dark() ? colors().border : QColor(20, 24, 48, 22), 1));
    p.drawRoundedRect(QRectF(rect()).adjusted(0.5, 0.5, -0.5, -0.5), m_radius, m_radius);
}

// ================================================================ Wischen

class FlickHub : public QObject {
public:
    static FlickHub *get()
    {
        static QPointer<FlickHub> h;
        if (!h) {
            h = new FlickHub(qApp);
            qApp->installEventFilter(h);
        }
        return h;
    }
    QVector<Flick *> list;

private:
    explicit FlickHub(QObject *p) : QObject(p)
    {
        m_fling.setInterval(8);
        connect(&m_fling, &QTimer::timeout, this, [this] {
            if (!m_f)
                return m_fling.stop();
            const double dt = std::min<qint64>(m_clock.restart(), 40) / 1000.0;
            const bool moved = scroll(m_vel * dt);
            m_vel *= std::exp(-3.4 * dt);
            if (!moved || std::hypot(m_vel.x(), m_vel.y()) < 20)
                m_fling.stop();
        });
        m_hold.setSingleShot(true);
        m_hold.setInterval(480);
        connect(&m_hold, &QTimer::timeout, this, [this] {
            if (!m_f || m_moved || !m_f->held || !m_own)
                return;
            m_moved = true; // kein Antippen mehr
            m_vel = {};
            m_f->held(m_f->area()->viewport()->mapFromGlobal(m_start.toPoint()));
        });
    }
    Flick *find(QWidget *w) const
    {
        if (qobject_cast<QLineEdit *>(w))
            return nullptr;
        for (QWidget *p = w; p; p = p->parentWidget()) {
            if (p->property("noflick").toBool())
                return nullptr;
            for (Flick *f : list)
                if (f->area()->viewport() == p)
                    return f;
        }
        return nullptr;
    }
    bool scroll(const QPointF &d)
    {
        QScrollBar *h = m_f->area()->horizontalScrollBar(), *v = m_f->area()->verticalScrollBar();
        const QPointF before = m_pos;
        m_pos = {std::clamp<double>(m_pos.x() + d.x(), h->minimum(), h->maximum()), std::clamp<double>(m_pos.y() + d.y(), v->minimum(), v->maximum())};
        h->setValue(qRound(m_pos.x()));
        v->setValue(qRound(m_pos.y()));
        return m_pos != before;
    }
    bool canScroll() const
    {
        const QScrollBar *h = m_f->area()->horizontalScrollBar(), *v = m_f->area()->verticalScrollBar();
        return h->maximum() > h->minimum() || v->maximum() > v->minimum();
    }
    void sendTo(QWidget *w, QEvent::Type t, const QPointF &local)
    {
        QMouseEvent e(t, local, w->mapToGlobal(local), Qt::LeftButton, t == QEvent::MouseButtonPress ? Qt::LeftButton : Qt::NoButton, Qt::NoModifier);
        m_synthetic = true;
        QCoreApplication::sendEvent(w, &e);
        m_synthetic = false;
    }
    bool eventFilter(QObject *o, QEvent *e) override
    {
        const QEvent::Type t = e->type();
        if (t != QEvent::MouseButtonPress && t != QEvent::MouseMove && t != QEvent::MouseButtonRelease && t != QEvent::MouseButtonDblClick)
            return false;
        if (m_synthetic || !o->isWidgetType())
            return false;
        auto *me = static_cast<QMouseEvent *>(e);
        auto *w = static_cast<QWidget *>(o);
        if (t == QEvent::MouseButtonPress || t == QEvent::MouseButtonDblClick) {
            if (me->button() != Qt::LeftButton)
                return false;
            Flick *f = find(w);
            // Rollende Listen hält das Berühren nur an. Verliert der Bildschirm den Finger beim Wischen kurz,
            // ist die nächste Berührung noch dasselbe Wischen und wählt nichts aus.
            const bool stopped = (m_fling.isActive() && f == m_f) || (f && f == m_lastF && me->timestamp() - m_end < 200);
            m_fling.stop();
            m_f = f;
            if (!f)
                return false;
            m_target = w;
            m_own = w == f->area()->viewport();
            m_start = m_last = me->globalPosition();
            m_time = me->timestamp();
            m_vel = {};
            m_pos = QPointF(f->area()->horizontalScrollBar()->value(), f->area()->verticalScrollBar()->value());
            m_moved = stopped; // Tippen hält nur an
            m_hold.start();
            // Listen bekommen das Antippen erst beim Loslassen, damit Wischen nichts auswählt
            return m_own || stopped;
        }
        if (!m_f || !(me->buttons() & Qt::LeftButton || t == QEvent::MouseButtonRelease))
            return false;
        if (t == QEvent::MouseMove) {
            const QPointF g = me->globalPosition();
            if (!m_moved && QLineF(g, m_start).length() > 9 && canScroll()) {
                m_moved = true;
                m_hold.stop();
                if (m_target && !m_own)
                    sendTo(m_target, QEvent::MouseButtonRelease, {-9999, -9999}); // Knopf loslassen, ohne ihn auszulösen
            }
            if (!m_moved)
                return m_own;
            const QPointF d = m_last - g;
            const double dt = std::max<double>(8, double(me->timestamp() - m_time)) / 1000;
            m_vel = m_vel * 0.55 + d / dt * 0.45;
            m_time = me->timestamp();
            m_last = g;
            scroll(d);
            return true;
        }
        if (me->button() != Qt::LeftButton)
            return false;
        m_hold.stop();
        if (m_moved) {
            if (QLineF(me->globalPosition(), m_start).length() > 9) { // nicht nach langem Drücken
                m_end = me->timestamp();
                m_lastF = m_f;
            }
            const double v = std::hypot(m_vel.x(), m_vel.y());
            m_vel *= std::min(1.0, 5000 / std::max(1.0, v));
            if (me->timestamp() - m_time < 70 && std::hypot(m_vel.x(), m_vel.y()) > 120) {
                m_clock.start();
                m_fling.start();
            } else {
                m_f = nullptr;
            }
            return true;
        }
        Flick *f = m_f;
        m_f = nullptr;
        if (!m_own)
            return false;
        QWidget *v = f->area()->viewport();
        const QPointF p = v->mapFromGlobal(m_start);
        QPointer<QWidget> alive(v);
        sendTo(v, QEvent::MouseButtonPress, p);
        if (alive)
            sendTo(v, QEvent::MouseButtonRelease, p);
        return true;
    }
    QPointer<Flick> m_f, m_lastF;
    QPointer<QWidget> m_target;
    QPointF m_start, m_last, m_vel, m_pos;
    quint64 m_time = 0, m_end = 0;
    bool m_own = false, m_moved = false, m_synthetic = false;
    QTimer m_fling, m_hold;
    QElapsedTimer m_clock;
};

Flick::Flick(QAbstractScrollArea *a) : QObject(a), m_a(a) {}

Flick *Flick::on(QAbstractScrollArea *a)
{
    auto *f = new Flick(a);
    FlickHub *hub = FlickHub::get();
    hub->list << f;
    QObject::connect(f, &QObject::destroyed, hub, [hub, f] { hub->list.removeAll(f); });
    if (auto *v = qobject_cast<QAbstractItemView *>(a)) {
        v->setVerticalScrollMode(QAbstractItemView::ScrollPerPixel);
        v->setFocusPolicy(Qt::NoFocus);
    }
    return f;
}

// ================================================================ Namensschild

namespace {
class Bubble : public QWidget {
public:
    static void show(QWidget *at, const QString &text)
    {
        static QPointer<Bubble> b;
        QWidget *root = uiRoot(at);
        if (!b || b->parentWidget() != root) {
            delete b;
            b = new Bubble(root);
        }
        b->m_text = text;
        const QSize s(QFontMetrics(theme::font(14, 600)).horizontalAdvance(text) + 30, 38);
        b->resize(s);
        const QRect r(at->mapTo(root, QPoint(0, 0)), at->size());
        const int above = r.top() - s.height() - 10;
        b->move(std::clamp(r.center().x() - s.width() / 2, 8, std::max(8, root->width() - s.width() - 8)), above > 4 ? above : r.bottom() + 10);
        b->QWidget::show();
        b->raise();
        b->m_t.start(1500, b);
    }
private:
    explicit Bubble(QWidget *p) : QWidget(p) { setAttribute(Qt::WA_TransparentForMouseEvents); }
    void timerEvent(QTimerEvent *) override
    {
        m_t.stop();
        hide();
    }
    void paintEvent(QPaintEvent *) override
    {
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing);
        p.setPen(Qt::NoPen);
        p.setBrush(colors().text);
        p.drawRoundedRect(rect(), 12, 12);
        p.setPen(colors().panel);
        p.setFont(theme::font(14, 600));
        p.drawText(rect(), Qt::AlignCenter, m_text);
    }
    QString m_text;
    QBasicTimer m_t;
};
} // namespace

// ================================================================ Knöpfe

TouchButton::TouchButton(QWidget *parent) : QAbstractButton(parent)
{
    setFocusPolicy(Qt::NoFocus);
    m_hold.setSingleShot(true);
    m_hold.setInterval(480);
    connect(&m_hold, &QTimer::timeout, this, [this] {
        if (!isDown() || autoRepeat())
            return;
        if (isSignalConnected(QMetaMethod::fromSignal(&TouchButton::held))) {
            m_long = true;
            setDown(false);
            emit held();
        } else if (!m_bare && !accessibleName().isEmpty()) {
            m_long = true;
            setDown(false);
            Bubble::show(this, accessibleName());
        }
    });
}

void TouchButton::setOn(bool on)
{
    if (m_on == on)
        return;
    m_on = on;
    update();
}

void TouchButton::mousePressEvent(QMouseEvent *e)
{
    m_long = false;
    QAbstractButton::mousePressEvent(e);
    if (isDown())
        m_hold.start();
}

void TouchButton::mouseMoveEvent(QMouseEvent *e)
{
    if (m_long)
        return;
    QAbstractButton::mouseMoveEvent(e);
    if (!isDown())
        m_hold.stop();
}

void TouchButton::mouseReleaseEvent(QMouseEvent *e)
{
    m_hold.stop();
    if (m_long) {
        m_long = false;
        setDown(false);
        return;
    }
    QAbstractButton::mouseReleaseEvent(e);
}

void TouchButton::contextMenuEvent(QContextMenuEvent *e)
{
    if (e->reason() == QContextMenuEvent::Mouse && isSignalConnected(QMetaMethod::fromSignal(&TouchButton::held)))
        emit held();
    else
        e->ignore();
}

void TouchButton::hideEvent(QHideEvent *e)
{
    m_hold.stop();
    QAbstractButton::hideEvent(e);
}

IconButton::IconButton(const QString &icon, const QString &name, QWidget *parent) : TouchButton(parent), m_icon(icon)
{
    setObjectName("btn-" + icon);
    setName(name);
}

void IconButton::setIconName(const QString &n)
{
    if (m_icon == n && !m_dot.isValid())
        return;
    m_icon = n;
    m_dot = QColor(); // „= {}“ wählte hier Qt::color0, eine gültige Farbe
    update();
}

void IconButton::setName(const QString &n)
{
    setAccessibleName(n);
    setText(n);
    setToolTip(n);
    updateGeometry();
    update();
}

void IconButton::setCaption(bool on)
{
    m_caption = on;
    updateGeometry();
    update();
}

void IconButton::setSize(int px, int icon)
{
    m_px = px;
    m_ic = icon;
    updateGeometry();
}

void IconButton::setDot(const QColor &c)
{
    m_dot = c;
    update();
}

void IconButton::setGlyph(const QString &t)
{
    if (m_glyph == t)
        return;
    m_glyph = t;
    update();
}

QSize IconButton::sizeHint() const
{
    if (!m_caption)
        return {m_px, m_px};
    return {std::max(m_px + 8, QFontMetrics(theme::font(11, 550)).horizontalAdvance(text()) + 14), 56};
}

void IconButton::setBacked(bool on)
{
    m_backed = on;
    if (on && !Shadow::of(this))
        new Shadow(this, 16, 2);
}

void IconButton::paintEvent(QPaintEvent *)
{
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing);
    const theme::Colors &c = colors();
    const QRectF r = QRectF(rect()).adjusted(1, 1, -1, -1);
    if (!isEnabled())
        p.setOpacity(0.32);
    if (m_backed && !isDown() && !m_on) {
        p.setPen(Qt::NoPen);
        p.setBrush(c.panel);
        p.drawRoundedRect(rect(), 16, 16);
    }
    if (isDown() || m_on || m_accent) {
        p.setPen(Qt::NoPen);
        p.setBrush(m_accent ? (isDown() ? theme::mix(c.accent, c.text, 0.2) : c.accent) : isDown() ? c.pressed : c.soft);
        p.drawRoundedRect(r, 14, 14);
    }
    const QColor fg = m_alert ? c.danger : m_accent ? c.onAccent : m_on ? c.accent : c.text;
    const QPointF at(r.center().x(), m_caption ? r.top() + 20 : r.center().y());
    if (m_dot.isValid()) {
        p.setPen(QPen(theme::mix(m_dot, c.text, 0.25), 1));
        p.setBrush(m_dot);
        p.drawEllipse(at, m_ic * 0.44, m_ic * 0.44);
    } else if (!m_glyph.isEmpty()) {
        p.setFont(theme::font(18, 650));
        p.setPen(fg);
        p.drawText(QRectF(r.x(), at.y() - 14, r.width(), 28), Qt::AlignCenter, m_glyph);
    } else {
        theme::icon(p, m_icon, at, m_ic, fg);
    }
    if (m_caption) {
        p.setFont(theme::font(11, 550));
        p.setPen(m_on || m_accent ? fg : c.dim);
        p.drawText(QRectF(r.x(), r.top() + 35, r.width(), 16), Qt::AlignCenter, text());
    }
}

TextButton::TextButton(const QString &text, Kind k, const QString &icon, QWidget *parent) : TouchButton(parent), m_kind(k), m_icon(icon)
{
    setText(text);
    setBare();
    if (!icon.isEmpty())
        setObjectName("btn-" + icon);
}

QSize TextButton::sizeHint() const
{
    if (text().isEmpty())
        return {m_h, m_h};
    return {QFontMetrics(theme::font(15, 600)).horizontalAdvance(text()) + (m_icon.isEmpty() ? 0 : 29) + 36, m_h};
}
QSize TextButton::minimumSizeHint() const { return {std::min(sizeHint().width(), 64), m_h}; }

void TextButton::paintEvent(QPaintEvent *)
{
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing);
    const theme::Colors &c = colors();
    if (!isEnabled())
        p.setOpacity(0.4);
    const bool sel = m_on || isChecked();
    QColor bg = sel ? c.soft : m_kind == Primary ? c.accent : m_kind == Danger ? c.danger : m_kind == Tonal ? c.field
                 : m_kind == Warm ? theme::mix(c.panel, c.danger, 0.12) : QColor(0, 0, 0, 0);
    const QColor fg = sel ? c.accent : m_kind == Primary ? c.onAccent : m_kind == Danger ? c.panel : m_kind == Warm ? c.danger : c.text;
    if (isDown())
        bg = m_kind == Primary || m_kind == Danger || m_kind == Warm ? theme::mix(bg, c.text, 0.2) : c.pressed;
    p.setPen(Qt::NoPen);
    p.setBrush(bg);
    p.drawRoundedRect(QRectF(rect()), 15, 15);
    p.setFont(theme::font(15, 600));
    const int ic = m_icon.isEmpty() ? 0 : 29;
    const QString t = p.fontMetrics().elidedText(text(), Qt::ElideMiddle, width() - ic - 20);
    const int tw = p.fontMetrics().horizontalAdvance(t);
    const double x = m_left ? 14 : text().isEmpty() ? (width() - 20) / 2.0 : (width() - tw - ic) / 2.0;
    if (ic)
        theme::icon(p, m_icon, {x + 10, height() / 2.0}, 20, sel || m_kind == Tonal || m_kind == Plain ? c.accent : fg);
    p.setPen(fg);
    p.drawText(QRectF(x + ic, 0, tw + 4, height()), Qt::AlignLeft | Qt::AlignVCenter, t);
}

TextButton *coffeeButton()
{
    auto *b = new TextButton("Gift me a coffee", TextButton::Warm, "coffee");
    b->setToolTip(TextButton::tr("Freiwillig. Öffnet Ko-fi im Browser."));
    QObject::connect(b, &QAbstractButton::clicked, b, [] { QDesktopServices::openUrl(QUrl("https://ko-fi.com/motimo")); });
    return b;
}

Tile::Tile(const QString &text, const QSize &size, Art art, QWidget *parent) : TouchButton(parent), m_size(size), m_art(std::move(art))
{
    setText(text);
    setAccessibleName(text);
    setToolTip(text);
    setSizePolicy(QSizePolicy::Fixed, QSizePolicy::Fixed);
}

Tile::Tile(const QString &icon, const QString &text, const QSize &size, QWidget *parent)
    : Tile(text, size, [this, icon](QPainter &p, const QRectF &r, bool on) {
          theme::icon(p, icon, r.center(), 28, on || m_boxed ? colors().accent : colors().text);
      }, parent)
{
    setObjectName("tile-" + icon);
    setBare();
}

void Tile::paintEvent(QPaintEvent *)
{
    QPainter p(this);
    p.setRenderHints(QPainter::Antialiasing | QPainter::SmoothPixmapTransform);
    const theme::Colors &c = colors();
    if (!isEnabled())
        p.setOpacity(0.35);
    const QRectF r = QRectF(rect()).adjusted(1, 1, -1, -1);
    if (m_on || isDown() || m_boxed) {
        p.setPen(m_on ? QPen(c.accent, 1.8) : QPen(Qt::NoPen));
        p.setBrush(isDown() ? c.pressed : m_on ? c.soft : c.field);
        p.drawRoundedRect(r.adjusted(0.5, 0.5, -0.5, -0.5), 14, 14);
    }
    const bool label = m_text && !text().isEmpty();
    p.save();
    m_art(p, r.adjusted(6, 6, -6, label ? -24 : -6), m_on);
    p.restore();
    if (label) {
        p.setFont(theme::font(12, 550));
        p.setPen(m_on ? c.accent : c.text);
        p.drawText(QRectF(r.x() + 2, r.bottom() - 24, r.width() - 4, 18), Qt::AlignCenter, p.fontMetrics().elidedText(text(), Qt::ElideRight, int(r.width() - 4)));
    }
}

void TileGroup::add(TouchButton *b, int id)
{
    m_b << qMakePair(id, b);
    connect(b, &QAbstractButton::clicked, this, [this, id] {
        select(id);
        emit picked(id);
    });
}

void TileGroup::select(int id)
{
    m_cur = id;
    for (const auto &b : std::as_const(m_b))
        b.second->setOn(b.first == id);
}

// ================================================================ Segmente

Segments::Segments(const QStringList &names, int value, QWidget *parent) : QWidget(parent), m_names(names), m_v(value), m_pos(value)
{
    setProperty("noflick", true);
    setFixedHeight(46);
    setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
}

QSize Segments::sizeHint() const
{
    int w = 0;
    const QFontMetrics fm(theme::font(14, 600));
    for (const QString &n : m_names)
        w = std::max(w, fm.horizontalAdvance(n));
    return {int((w + (m_icons.isEmpty() ? 26 : 52)) * m_names.size()) + 8, 46};
}
QSize Segments::minimumSizeHint() const { return {int(m_names.size()) * 48 + 8, 46}; }

QRect Segments::segment(int i) const
{
    const double w = (width() - 8) / double(m_names.size());
    return QRectF(4 + i * w, 4, w, height() - 8).toRect();
}

void Segments::setValue(int i)
{
    if (i == m_v)
        return;
    m_v = i;
    if (!theme::animated() || !isVisible()) {
        m_pos = i;
        update();
        return;
    }
    auto *a = new QVariantAnimation(this);
    a->setDuration(130);
    a->setEasingCurve(QEasingCurve::OutCubic);
    a->setStartValue(m_pos);
    a->setEndValue(double(i));
    connect(a, &QVariantAnimation::valueChanged, this, [this](const QVariant &v) { m_pos = v.toDouble(); update(); });
    a->start(QAbstractAnimation::DeleteWhenStopped);
}

void Segments::paintEvent(QPaintEvent *)
{
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing);
    const theme::Colors &c = colors();
    p.setPen(Qt::NoPen);
    p.setBrush(c.field);
    p.drawRoundedRect(QRectF(rect()), 14, 14);
    const double w = (width() - 8) / double(m_names.size());
    if (m_v >= 0) {
        const QRectF thumb(4 + m_pos * w, 4, w, height() - 8);
        theme::shadow(p, thumb, 11, 1);
        p.setBrush(theme::dark() ? c.pressed : c.panel);
        p.drawRoundedRect(thumb, 11, 11);
    }
    for (int i = 0; i < m_names.size(); ++i) {
        const QRectF r(4 + i * w, 4, w, height() - 8);
        const QColor col = i == m_v ? c.accent : c.text;
        p.setFont(theme::font(14, i == m_v ? 650 : 550));
        const int tw = p.fontMetrics().horizontalAdvance(m_names[i]);
        const bool ic = i < m_icons.size(), both = tw + (ic ? 26 : 0) + 8 <= w;
        if (ic)
            theme::icon(p, m_icons[i], {both ? r.center().x() - tw / 2.0 - 3 : r.center().x(), r.center().y()}, 19, col);
        if (!ic || both) {
            p.setPen(col);
            p.drawText(r.adjusted(ic ? 26 : 2, 0, -2, 0), Qt::AlignCenter, p.fontMetrics().elidedText(m_names[i], Qt::ElideRight, int(w - 4)));
        }
    }
}

void Segments::mousePressEvent(QMouseEvent *e)
{
    const int i = std::clamp<int>(int((e->position().x() - 4) / ((width() - 8) / double(m_names.size()))), 0, m_names.size() - 1);
    if (i == m_v)
        return;
    setValue(i);
    emit changed(i);
}

// ================================================================ Schalter

SwitchRow::SwitchRow(const QString &text, const QString &sub, bool on, QWidget *parent) : TouchButton(parent), m_sub(sub)
{
    setText(text);
    setBare();
    setCheckable(true);
    setChecked(on);
    QSizePolicy sp(QSizePolicy::Expanding, QSizePolicy::Preferred);
    sp.setHeightForWidth(true);
    setSizePolicy(sp);
}

int SwitchRow::heightForWidth(int w) const
{
    int h = 24;
    if (!m_sub.isEmpty())
        h += QFontMetrics(theme::font(13, 450)).boundingRect(QRect(0, 0, w - 74, 500), Qt::TextWordWrap, m_sub).height() + 2;
    return std::max(48, h + 16);
}
QSize SwitchRow::sizeHint() const { return {320, heightForWidth(std::max(320, width()))}; }

void SwitchRow::paintEvent(QPaintEvent *)
{
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing);
    const theme::Colors &c = colors();
    const int w = width() - 74;
    p.setFont(theme::font(15, 550));
    p.setPen(c.text);
    p.drawText(QRect(0, m_sub.isEmpty() ? 0 : 8, w, m_sub.isEmpty() ? height() : 22), Qt::AlignLeft | Qt::AlignVCenter, p.fontMetrics().elidedText(text(), Qt::ElideRight, w));
    if (!m_sub.isEmpty()) {
        p.setFont(theme::font(13, 450));
        p.setPen(c.dim);
        p.drawText(QRect(0, 32, w, height() - 34), Qt::TextWordWrap, m_sub);
    }
    const QRectF s(width() - 56, height() / 2.0 - 16, 54, 32);
    p.setPen(Qt::NoPen);
    p.setBrush(isChecked() ? c.accent : c.pressed);
    p.drawRoundedRect(s, 16, 16);
    const QRectF k(isChecked() ? s.right() - 28 : s.left() + 4, s.top() + 4, 24, 24);
    theme::shadow(p, k, 12, 1);
    p.setBrush(isChecked() ? c.onAccent : theme::dark() ? c.dim : c.panel);
    p.drawEllipse(k);
}

// ================================================================ Schieberegler

namespace {
// Feld zum Eintippen über einer angezeigten Zahl. Enter, Tippen daneben oder Schließen übernimmt, Escape verwirft
class NumberEdit : public QLineEdit {
public:
    NumberEdit(QWidget *host, const QRect &r, const QString &text, const std::function<void(double)> &f)
        : QLineEdit(text, host), m_f(f), m_before(QApplication::focusWidget())
    {
        setObjectName("number");
        setProperty("noflick", true);
        setInputMethodHints(Qt::ImhFormattedNumbersOnly);
        static const QRegularExpression number("[0-9]{0,5}([.,][0-9]{0,2})?");
        setValidator(new QRegularExpressionValidator(number, this));
        setAlignment(Qt::AlignCenter);
        setContextMenuPolicy(Qt::NoContextMenu);
        setStyleSheet(QStringLiteral("QLineEdit{min-height:0;padding:0;border:2px solid %1;border-radius:10px;background:%2;font-size:15px;font-weight:650;}")
                          .arg(colors().accent.name(), colors().panel.name()));
        setGeometry(r);
        show();
        selectAll();
        setFocus(Qt::OtherFocusReason);
        qApp->installEventFilter(this);
    }

protected:
    void keyPressEvent(QKeyEvent *e) override
    {
        const int k = e->key();
        if (k != Qt::Key_Return && k != Qt::Key_Enter && k != Qt::Key_Escape)
            return QLineEdit::keyPressEvent(e);
        e->accept();
        if (k != Qt::Key_Escape)
            take();
        close();
    }
    bool event(QEvent *e) override
    {
        // Sonst gehört Esc dem Fenster und schlösse mehr als dieses Feld
        if (e->type() == QEvent::ShortcutOverride)
            if (const int k = static_cast<QKeyEvent *>(e)->key(); k == Qt::Key_Return || k == Qt::Key_Enter || k == Qt::Key_Escape) {
                e->accept();
                return true;
            }
        return QLineEdit::event(e);
    }
    void focusOutEvent(QFocusEvent *e) override
    {
        QLineEdit::focusOutEvent(e);
        if (e->reason() == Qt::ActiveWindowFocusReason || e->reason() == Qt::PopupFocusReason)
            return;
        take();
        close();
    }
    bool eventFilter(QObject *o, QEvent *e) override
    {
        const QEvent::Type t = e->type();
        if (t == QEvent::MouseButtonPress || t == QEvent::MouseButtonDblClick || t == QEvent::TouchBegin || t == QEvent::TabletPress) {
            if (!o->isWidgetType() || o == this)
                return false;
            for (auto *w = static_cast<QWidget *>(o); w; w = w->parentWidget())
                if (w == Keyboard::widget())
                    return false;
            // Sofort übernehmen, damit der getroffene Knopf schon mit der neuen Zahl arbeitet. Das Feld selbst
            // geht erst nach dem Loslassen: Klappt die Tastatur weg, rückt sonst alles unter dem Finger fort
            take();
            m_leaving = true;
        } else if (m_leaving && (t == QEvent::MouseButtonRelease || t == QEvent::TouchEnd || t == QEvent::TabletRelease)) {
            m_leaving = false;
            QTimer::singleShot(60, this, [this] { close(); });
        }
        return false;
    }

private:
    void take()
    {
        if (std::exchange(m_taken, true))
            return;
        bool ok;
        if (const double v = text().replace(',', '.').toDouble(&ok); ok)
            m_f(v);
    }
    void close()
    {
        if (std::exchange(m_closed, true))
            return;
        m_taken = true;
        qApp->removeEventFilter(this);
        if (hasFocus()) {
            if (m_before && m_before->isVisible())
                m_before->setFocus();
            else
                clearFocus();
        }
        hide();
        deleteLater();
    }
    std::function<void(double)> m_f;
    QPointer<QWidget> m_before;
    bool m_taken = false, m_closed = false, m_leaving = false;
};
} // namespace

ValueSlider::ValueSlider(const QString &label, double min, double max, const QString &suffix, int dec, bool exp, QWidget *parent)
    : QWidget(parent), m_label(label), m_suffix(suffix), m_min(min), m_max(max), m_lo(min), m_hi(max), m_dec(dec), m_exp(exp)
{
    setProperty("noflick", true);
    setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
    m_v = min;
}

double ValueSlider::frac() const
{
    if (m_max <= m_min)
        return 0;
    return std::clamp(m_exp ? std::log(m_v / m_min) / std::log(m_max / m_min) : (m_v - m_min) / (m_max - m_min), 0.0, 1.0);
}

void ValueSlider::setValue(double v)
{
    m_v = std::clamp(v, m_lo, m_hi);
    update();
}

void ValueSlider::setRange(double min, double max)
{
    m_min = m_lo = min;
    m_max = m_hi = max;
    setValue(m_v);
}

QRectF ValueSlider::groove() const { return {14, 45, width() - 28.0, 0}; }
QPointF ValueSlider::knob() const { return {groove().left() + groove().width() * frac(), groove().top()}; }

QRect ValueSlider::valueRect() const
{
    const int w = QFontMetrics(theme::font(13, 600)).horizontalAdvance(QLocale().toString(m_v, 'f', m_dec) + m_suffix) + 20;
    return {width() - w, 0, w, 26};
}

void ValueSlider::setFrac(double t)
{
    t = std::clamp(t, 0.0, 1.0);
    const double r = std::pow(10, m_dec);
    double v = m_exp ? m_min * std::pow(m_max / m_min, t) : m_min + (m_max - m_min) * t;
    v = std::clamp(std::round(v * r) / r, m_min, m_max);
    if (std::abs(v - m_v) < 1e-9)
        return;
    m_v = v;
    update();
    emit changed(v);
}

void ValueSlider::paintEvent(QPaintEvent *)
{
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing);
    const theme::Colors &c = colors();
    if (!isEnabled())
        p.setOpacity(0.35);
    p.setFont(theme::font(13, 600));
    p.setPen(c.dim);
    const QRect v = valueRect();
    p.drawText(QRect(0, 0, width(), 26), Qt::AlignLeft | Qt::AlignVCenter, m_label);
    p.setPen(Qt::NoPen);
    p.setBrush(c.field);
    p.drawRoundedRect(v, 9, 9);
    p.setPen(c.text);
    p.drawText(v, Qt::AlignCenter, QLocale().toString(m_v, 'f', m_dec) + m_suffix);
    const QRectF g = groove();
    const QPointF k = knob();
    p.setPen(Qt::NoPen);
    if (m_track == Wedge) {
        QPainterPath w;
        w.moveTo(g.left(), g.top() - 1.5);
        w.lineTo(g.right(), g.top() - 7);
        w.arcTo(QRectF(g.right() - 7, g.top() - 7, 14, 14), 90, -180);
        w.lineTo(g.left(), g.top() + 1.5);
        w.arcTo(QRectF(g.left() - 1.5, g.top() - 1.5, 3, 3), 270, -180);
        p.setBrush(c.pressed);
        p.drawPath(w);
        p.setClipRect(QRectF(0, 26, k.x(), height()));
        p.setBrush(c.accent);
        p.drawPath(w);
        p.setClipping(false);
    } else if (m_track == Fade) {
        const QRectF r = g.adjusted(-7, -7, 7, 7);
        p.setBrush(c.field);
        p.drawRoundedRect(r, 7, 7);
        QLinearGradient f(r.topLeft(), r.topRight());
        QColor a = m_col.isValid() ? m_col : c.accent;
        a.setAlphaF(0.04f);
        f.setColorAt(0, a);
        a.setAlphaF(1);
        f.setColorAt(1, a);
        p.setBrush(f);
        p.setPen(QPen(c.border, 1));
        p.drawRoundedRect(r, 7, 7);
        p.setPen(Qt::NoPen);
    } else {
        const QRectF r = g.adjusted(-4, -4, 4, 4);
        p.setBrush(c.pressed);
        p.drawRoundedRect(r, 4, 4);
        p.setBrush(c.accent);
        p.drawRoundedRect(QRectF(r.topLeft(), QPointF(k.x(), r.bottom())), 4, 4);
    }
    const double kr = m_down ? 14 : 13;
    theme::shadow(p, QRectF(k.x() - kr, k.y() - kr, 2 * kr, 2 * kr), kr, 1);
    p.setPen(QPen(c.accent, m_down ? 4 : 2.4));
    p.setBrush(c.panel);
    p.drawEllipse(k, kr - 1.5, kr - 1.5);
}

void ValueSlider::mousePressEvent(QMouseEvent *e)
{
    if (e->button() != Qt::LeftButton)
        return;
    m_onValue = valueRect().adjusted(-12, -6, 6, 3).contains(e->position().toPoint());
    if (m_onValue || e->position().y() < 26)
        return;
    m_down = true;
    emit started();
    setFrac((e->position().x() - groove().left()) / groove().width());
    update();
}

void ValueSlider::mouseMoveEvent(QMouseEvent *e)
{
    if (m_down)
        setFrac((e->position().x() - groove().left()) / groove().width());
}

void ValueSlider::mouseReleaseEvent(QMouseEvent *e)
{
    if (std::exchange(m_onValue, false) && valueRect().adjusted(-12, -6, 6, 3).contains(e->position().toPoint())) {
        QRect r(0, 0, std::max(76, valueRect().width()), 30);
        r.moveRight(width() - 1);
        new NumberEdit(this, r, QLocale().toString(m_v, 'f', m_dec), [this](double v) {
            const double k = std::pow(10, m_dec);
            v = std::clamp(std::round(v * k) / k, m_lo, m_hi);
            if (std::abs(v - m_v) < 1e-9)
                return;
            emit started();
            m_v = v;
            update();
            emit changed(v);
            emit finished();
        });
        return;
    }
    if (!m_down)
        return;
    m_down = false;
    update();
    emit finished();
}

// ================================================================ Zahl

Stepper::Stepper(const QString &label, int min, int max, int value, const QString &suffix, int step, QWidget *parent)
    : QWidget(parent), m_label(label), m_suffix(suffix), m_min(min), m_max(max), m_v(value), m_step(step), m_minus(new IconButton("minus", {}, this)), m_plus(new IconButton("plus", {}, this))
{
    setFixedHeight(48);
    setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
    for (auto *b : {m_minus, m_plus}) {
        b->setAutoRepeat(true);
        b->setAutoRepeatDelay(350);
        b->setAutoRepeatInterval(60);
        connect(b, &QAbstractButton::clicked, this, [this, up = b == m_plus] { this->step(m_v + (up ? m_step : -m_step)); });
    }
}

void Stepper::step(int v)
{
    const int old = m_v;
    setValue(v);
    if (m_v != old)
        emit changed(m_v);
}

int Stepper::labelWidth() const { return m_label.isEmpty() ? 0 : QFontMetrics(theme::font(13, 550)).horizontalAdvance(m_label) + 10; }

QRect Stepper::valueRect() const
{
    const int free = width() - 2 * 48 - 6, la = labelWidth();
    if (!la)
        return {51, 6, free, 36};
    const int w = std::min(free - la, std::max(64, QFontMetrics(theme::font(16, 650)).horizontalAdvance(QString::number(m_v) + m_suffix) + 28));
    return {51 + (free - la - w) / 2 + la, 6, w, 36};
}

void Stepper::mousePressEvent(QMouseEvent *e) { m_onValue = e->button() == Qt::LeftButton && valueRect().adjusted(-labelWidth(), -6, 0, 6).contains(e->position().toPoint()); }

void Stepper::mouseReleaseEvent(QMouseEvent *e)
{
    if (std::exchange(m_onValue, false) && valueRect().adjusted(-labelWidth(), -6, 0, 6).contains(e->position().toPoint()))
        new NumberEdit(this, valueRect(), QString::number(m_v), [this](double v) { step(qRound(v)); });
}

void Stepper::setValue(int v)
{
    m_v = std::clamp(v, m_min, m_max);
    m_minus->setEnabled(m_v > m_min);
    m_plus->setEnabled(m_v < m_max);
    update();
}

void Stepper::resizeEvent(QResizeEvent *)
{
    m_minus->setGeometry(0, 0, 48, 48);
    m_plus->setGeometry(width() - 48, 0, 48, 48);
}

void Stepper::paintEvent(QPaintEvent *)
{
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing);
    p.setPen(Qt::NoPen);
    p.setBrush(colors().field);
    p.drawRoundedRect(QRectF(rect()), 14, 14);
    const QRect r = valueRect();
    p.setBrush(colors().panel);
    p.drawRoundedRect(r, 10, 10);
    p.setFont(theme::font(13, 550));
    p.setPen(colors().dim);
    p.drawText(QRect(r.x() - labelWidth(), 0, labelWidth(), 48), Qt::AlignLeft | Qt::AlignVCenter, m_label);
    p.setFont(theme::font(16, 650));
    p.setPen(colors().text);
    p.drawText(r, Qt::AlignCenter, QString::number(m_v) + m_suffix);
}

// ================================================================ Farben

constexpr int kCell = 44, kCols = 8;

ColorGrid::ColorGrid(bool allowNone, QWidget *parent) : QWidget(parent), m_none(allowNone) { setFixedSize(sizeHint()); }

static QVector<QColor> recentColors()
{
    QVector<QColor> r;
    for (const QString &s : QSettings().value("recentColors").toStringList())
        if (QColor c(s); c.isValid())
            r << c;
    return r;
}

QVector<QColor> ColorGrid::all() const
{
    static const QVector<QColor> base = {
        "#141418", "#5B6470", "#D0222B", "#F0672A", "#F5A300", "#1B874B", "#2468E0", "#7B3FC4",
        "#FFFFFF", "#A9B1BC", "#E0529C", "#8A5430", "#FFE23D", "#7DE88A", "#5CC8F2", "#123C9C",
    };
    // Dritte Reihe: aktuelle und zuletzt gemischte Farben, aufgefüllt mit Pastelltönen
    static const QVector<QColor> soft = {"#F6A6A6", "#FFCB99", "#FFF1A1", "#B9E8C0", "#B5E1F5", "#DEC7F5", "#D9CBB8"};
    QVector<QColor> third;
    const auto add = [&](const QColor &c) {
        if (!base.contains(c) && !third.contains(c))
            third << c;
    };
    if (m_cur.isValid() && m_cur.alpha() > 0)
        add(QColor(m_cur.rgb()));
    for (const QColor &c : recentColors() + soft)
        add(c);
    return base + third.mid(0, kCols - 1 - m_none);
}

QSize ColorGrid::sizeHint() const { return {kCols * kCell, 3 * kCell}; }
QRect ColorGrid::cell(int i) const { return {(i % kCols) * kCell, (i / kCols) * kCell, kCell, kCell}; }

void ColorGrid::setColor(const QColor &c)
{
    m_cur = c;
    update();
}

void ColorGrid::paintEvent(QPaintEvent *)
{
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing);
    const auto v = all();
    const auto dot = [&](int i, const QBrush &b, const QPen &pen, bool sel) {
        const QPointF c = QRectF(cell(i)).center();
        const double r = m_press == i ? 13 : 15;
        if (sel) {
            p.setPen(QPen(colors().accent, 2.6));
            p.setBrush(Qt::NoBrush);
            p.drawEllipse(c, 19.5, 19.5);
        }
        p.setPen(pen);
        p.setBrush(b);
        p.drawEllipse(c, r, r);
    };
    for (int i = 0; i < v.size(); ++i)
        dot(i, v[i], QPen(theme::dark() ? QColor(255, 255, 255, 50) : QColor(0, 0, 0, v[i].lightness() > 225 ? 60 : 22), 1),
            m_cur.alpha() > 0 && v[i].rgb() == m_cur.rgb());
    const int plus = 3 * kCols - 1;
    QConicalGradient g(QRectF(cell(plus)).center(), 90);
    for (int i = 0; i <= 6; ++i)
        g.setColorAt(i / 6.0, QColor::fromHsv(i * 60 % 360, 170, 245));
    dot(plus, g, Qt::NoPen, false);
    p.setPen(Qt::NoPen);
    p.setBrush(colors().panel);
    p.drawEllipse(QRectF(cell(plus)).center(), 10, 10);
    theme::icon(p, "plus", QRectF(cell(plus)).center(), 14, colors().text);
    if (m_none) {
        const int n = plus - 1;
        dot(n, colors().panel, QPen(colors().dim, 1.4), m_cur.alpha() == 0);
        const QPointF c = QRectF(cell(n)).center();
        p.setPen(QPen(colors().danger, 2.4, Qt::SolidLine, Qt::RoundCap));
        p.drawLine(c + QPointF(8, -8), c + QPointF(-8, 8));
    }
}

void ColorGrid::mousePressEvent(QMouseEvent *e)
{
    m_press = std::clamp(e->pos().y() / kCell, 0, 2) * kCols + std::clamp(e->pos().x() / kCell, 0, kCols - 1);
    update();
}

void ColorGrid::mouseReleaseEvent(QMouseEvent *e)
{
    const int i = m_press;
    m_press = -1;
    update();
    if (i < 0 || !cell(i).adjusted(-12, -12, 12, 12).contains(e->pos()))
        return;
    const auto v = all();
    if (i == 3 * kCols - 1) {
        pickColor(this, m_cur.alpha() ? m_cur : QColor("#2468E0"), [self = QPointer<ColorGrid>(this)](const QColor &c) {
            QStringList r = QSettings().value("recentColors").toStringList();
            r.removeAll(c.name());
            r.prepend(c.name());
            QSettings().setValue("recentColors", QStringList(r.mid(0, 7)));
            if (self) {
                self->setColor(c);
                emit self->picked(c);
            }
        });
        return;
    }
    QColor c;
    if (m_none && i == 3 * kCols - 2)
        c = QColor(0, 0, 0, 0);
    else if (i < v.size())
        c = v[i];
    else
        return;
    setColor(c);
    emit picked(c);
}
