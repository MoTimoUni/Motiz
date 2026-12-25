#include "Keyboard.h"

#include "Canvas.h"
#include "Theme.h"
#include "core/Language.h"
#ifdef Q_OS_WASM
#include "web/Web.h"
#endif

#include <QApplication>
#include <QDateTime>
#include <QInputMethod>
#include <QLineEdit>
#include <QMouseEvent>
#include <QPainter>
#include <QSettings>
#include <QTextEdit>
#include <QTouchEvent>

static QPointer<Keyboard> g_kb;

Keyboard *Keyboard::widget() { return g_kb; }
int Keyboard::height() { return g_kb && !g_kb->isHidden() ? g_kb->QWidget::height() : 0; }
bool Keyboard::enabled() { return QSettings().value("keyboard", true).toBool(); }
void Keyboard::setEnabled(bool on)
{
    QSettings().setValue("keyboard", on);
#ifdef Q_OS_WASM
    web::ownKeyboard(on);
#endif
    if (!on && g_kb)
        g_kb->dismiss();
}

Keyboard::Keyboard(QWidget *root) : QWidget(root)
{
    g_kb = this;
#ifdef Q_OS_WASM
    web::ownKeyboard(enabled());
#endif
    setAttribute(Qt::WA_AcceptTouchEvents); // mehrere Finger gleichzeitig
    setAttribute(Qt::WA_NoMousePropagation);
    setFocusPolicy(Qt::NoFocus);
    setProperty("keepsPopups", true);
    hide();
    root->installEventFilter(this);
    qApp->installEventFilter(this);
    connect(qApp, &QApplication::focusChanged, this, [this](QWidget *, QWidget *now) { focusMoved(now); });
}

Keyboard::~Keyboard() { qApp->removeEventFilter(this); }

bool Keyboard::wantsText(QWidget *w)
{
    if (auto *l = qobject_cast<QLineEdit *>(w))
        return !l->isReadOnly() && l->isEnabled();
    if (auto *t = qobject_cast<QTextEdit *>(w))
        return !t->isReadOnly();
    return false;
}

void Keyboard::focusMoved(QWidget *w)
{
    if (!w && QApplication::activeWindow() == window())
        return dismiss(); // Feld ist weg
    if (!w || w->window() != window())
        return; // Fenster gewechselt
    if (!wantsText(w))
        dismiss();
    else if (m_touch && enabled() && !QGuiApplication::inputMethod()->isVisible())
        popup();
}

bool Keyboard::eventFilter(QObject *o, QEvent *e)
{
    switch (e->type()) {
    case QEvent::Resize:
        if (o == parentWidget() && !isHidden()) {
            place();
            emit heightChanged(height());
        }
        break;
    case QEvent::TabletPress:
    case QEvent::TouchBegin: m_touch = true; break;
    case QEvent::MouseButtonPress:
        if (auto *d = static_cast<QMouseEvent *>(e)->pointingDevice(); d && o->isWidgetType())
            m_touch = d->type() == QInputDevice::DeviceType::TouchScreen || d->type() == QInputDevice::DeviceType::Stylus;
        break;
    case QEvent::MouseButtonRelease:
        // Nach dem Wegklappen holt erneutes Antippen des Felds die Tastatur zurück
        if (m_touch && isHidden() && o->isWidgetType()) {
            QWidget *f = QApplication::focusWidget();
            if (f && (o == f || f->isAncestorOf(static_cast<QWidget *>(o))))
                focusMoved(f);
        }
        break;
    case QEvent::KeyPress:
        if (e->spontaneous()) { // echte Tastatur
            m_touch = false;
            dismiss();
        }
        break;
    default: break;
    }
    return false;
}

void Keyboard::popup()
{
    m_page = 0;
    m_shift = 0;
    const bool was = !isHidden();
    show();
    place();
    raise();
    if (!was)
        emit heightChanged(height());
}

void Keyboard::dismiss()
{
    if (isHidden())
        return;
    m_repeat.stop();
    m_down.clear();
    hide();
    emit heightChanged(0);
}

void Keyboard::place()
{
    const QSize r = parentWidget()->size();
    const int h = std::clamp(int(r.height() * 0.42), 200, 306);
    setGeometry(0, r.height() - h, r.width(), h);
    build();
    update();
}

// ---------------------------------------------------------------- Belegung

void Keyboard::build()
{
    const bool en = lang::english();
    const QStringList pages[3] = {
        en ? QStringList{"1234567890", "qwertyuiop-=", "asdfghjkl;'", "zxcvbnm,./"} : QStringList{"1234567890", "qwertzuiopüß", "asdfghjklöä", "yxcvbnm,.-"},
        {"1234567890", "!\"§$%&/()=?'", "@€*+#~<>|\\^", "[]{}:;_„“–…°"},
        {"1234567890", "+−×÷=≠≈≤≥±∞√", "αβγδελμπσφω", "ΔΣΩ∂∫→⇒↔²³·‰"},
    };
    const QString upper = en ? "!@#$%^&*()QWERTYUIOP_+ASDFGHJKL:\"ZXCVBNM<>?" : "!\"§$%&/()=QWERTZUIOPÜ?ASDFGHJKLÖÄYXCVBNM;:_";
    const QString lower = pages[0].join(QString());
    m_keys.clear();
    const double w = std::min(width() - 16.0, 1180.0), x0 = (width() - w) / 2, u = w / 12, g = 5;
    const double rh = (QWidget::height() - 18) / 5.0;
    double x = x0, y = 10;
    const auto key = [&](double units, Code c, const QString &t) {
        m_keys << Key{QRectF(x + g / 2, y + g / 2, u * units - g, rh - g), c, t};
        x += u * units;
    };
    for (int row = 0; row < 4; ++row) {
        x = x0;
        const QString s = pages[m_page][row];
        if (row == 3 && m_page == 0)
            key(1, Shift, {});
        for (QChar ch : s) {
            if (m_page == 0 && m_shift)
                ch = upper[lower.indexOf(ch)];
            key(1, Char, ch);
        }
        if (row == 0)
            key(2, Back, {});
        else if (row == 2)
            key(1, Enter, {});
        else if (row == 3 && m_page == 0)
            key(1, Shift, {});
        y += rh;
    }
    x = x0;
    key(1.4, Symbols, m_page == 1 ? "abc" : "#+=");
    key(1.4, Math, m_page == 2 ? "abc" : "αβ√");
    key(1, Left, {});
    key(1, Right, {});
    key(5.4, Space, {});
    key(1.8, Hide, {});
}

QPointF Keyboard::keyCenter(const QString &t) const
{
    static const QHash<QString, Code> named = {{"back", Back}, {"enter", Enter}, {"shift", Shift}, {"space", Space}, {"hide", Hide}, {"math", Math}, {"sym", Symbols}};
    for (const Key &k : m_keys)
        if (named.contains(t) ? k.code == named[t] : k.code == Char && k.text == t)
            return k.r.center();
    return {-1, -1};
}

int Keyboard::keyAt(const QPointF &p) const
{
    // auch die Fugen gehören zur nächsten Taste
    int best = -1;
    double bd = 26;
    for (int i = 0; i < m_keys.size(); ++i) {
        const QRectF &r = m_keys[i].r;
        const double dx = std::max({r.left() - p.x(), 0.0, p.x() - r.right()}), dy = std::max({r.top() - p.y(), 0.0, p.y() - r.bottom()});
        if (const double d = std::hypot(dx, dy); d < bd) {
            bd = d;
            best = i;
        }
    }
    return best;
}

// ---------------------------------------------------------------- Eingabe

void Keyboard::send(int key, const QString &text)
{
    QWidget *w = QApplication::focusWidget();
    if (!w || !wantsText(w))
        return;
    QPointer<QWidget> alive(w);
    QKeyEvent down(QEvent::KeyPress, key, Qt::NoModifier, text);
    QCoreApplication::sendEvent(w, &down);
    if (!alive)
        return;
    QKeyEvent up(QEvent::KeyRelease, key, Qt::NoModifier, text);
    QCoreApplication::sendEvent(w, &up);
}

void Keyboard::fire(const Key &k)
{
    const int page = m_page, shift = m_shift;
    switch (k.code) {
    case Char:
        send(Qt::Key_unknown, k.text);
        if (m_shift == 1)
            m_shift = 0;
        break;
    case Space: send(Qt::Key_Space, " "); break;
    case Back: send(Qt::Key_Backspace, {}); break;
    case Enter: send(Qt::Key_Return, "\r"); break;
    case Left: send(Qt::Key_Left, {}); break;
    case Right: send(Qt::Key_Right, {}); break;
    case Shift: {
        // zweimal schnell = feststellen
        const qint64 now = QDateTime::currentMSecsSinceEpoch();
        m_shift = m_shift == 1 && now - m_shiftTime < 400 ? 2 : m_shift ? 0 : 1;
        m_shiftTime = now;
        break;
    }
    case Symbols: m_page = m_page == 1 ? 0 : 1; break;
    case Math: m_page = m_page == 2 ? 0 : 2; break;
    case Hide: dismiss(); return;
    }
    if (page != m_page || shift != m_shift)
        build();
    update();
}

void Keyboard::press(int id, const QPointF &p)
{
    const int k = keyAt(p);
    if (k < 0)
        return;
    m_down.insert(id, k);
    const Key key = m_keys[k];
    if (key.code == Back || key.code == Left || key.code == Right) {
        m_repeatKey = k;
        m_repeat.start(420, this);
    }
    fire(key);
    update();
}

void Keyboard::release(int id)
{
    if (m_down.take(id) == m_repeatKey)
        m_repeat.stop();
    update();
}

void Keyboard::timerEvent(QTimerEvent *e)
{
    if (e->timerId() != m_repeat.timerId() || m_repeatKey >= m_keys.size())
        return QWidget::timerEvent(e);
    m_repeat.start(45, this);
    fire(m_keys[m_repeatKey]);
}

bool Keyboard::event(QEvent *e)
{
    if (e->type() == QEvent::TouchBegin || e->type() == QEvent::TouchUpdate || e->type() == QEvent::TouchEnd) {
        for (const QEventPoint &pt : static_cast<QTouchEvent *>(e)->points()) {
            if (pt.state() == QEventPoint::Pressed && !Canvas::penActive())
                press(pt.id(), pt.position());
            else if (pt.state() == QEventPoint::Released)
                release(pt.id());
        }
        e->accept();
        return true;
    }
    if (e->type() == QEvent::TouchCancel) {
        m_down.clear();
        m_repeat.stop();
        update();
        return true;
    }
    return QWidget::event(e);
}

void Keyboard::mousePressEvent(QMouseEvent *e) { press(-1, e->position()); }
void Keyboard::mouseReleaseEvent(QMouseEvent *) { release(-1); }

// ---------------------------------------------------------------- Aussehen

void Keyboard::paintEvent(QPaintEvent *)
{
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing);
    const theme::Colors &c = theme::colors();
    p.fillRect(rect(), theme::mix(c.canvas, c.text, theme::dark() ? 0.05 : 0.04));
    p.fillRect(0, 0, width(), 1, c.border);
    const QList<int> down = m_down.values();
    for (int i = 0; i < m_keys.size(); ++i) {
        const Key &k = m_keys[i];
        const bool special = k.code != Char && k.code != Space;
        const bool lit = k.code == Shift && m_shift;
        QColor bg = special ? theme::mix(c.canvas, c.text, theme::dark() ? 0.14 : 0.12) : theme::dark() ? c.field : c.panel;
        if (down.contains(i) || lit)
            bg = c.accent;
        if (!special) {
            p.setPen(Qt::NoPen);
            p.setBrush(QColor(0, 0, 0, theme::dark() ? 90 : 38));
            p.drawRoundedRect(k.r.translated(0, 1.4), 9, 9);
        }
        p.setPen(Qt::NoPen);
        p.setBrush(bg);
        p.drawRoundedRect(k.r, 9, 9);
        const QColor fg = bg == c.accent ? c.onAccent : c.text;
        static const QHash<int, QString> icons = {{Back, "backspace"}, {Enter, "enter"}, {Shift, "shift"}, {Left, "arrowleft"}, {Right, "arrowright"}, {Hide, "keyboardoff"}};
        if (const QString ic = icons.value(k.code); !ic.isEmpty()) {
            theme::icon(p, ic, k.r.center(), 24, fg);
            if (k.code == Shift && m_shift == 2)
                p.fillRect(QRectF(k.r.center().x() - 8, k.r.bottom() - 7, 16, 2.4), fg);
        } else {
            p.setPen(fg);
            p.setFont(theme::font(k.code == Char ? 21 : 16, 500));
            p.drawText(k.r, Qt::AlignCenter, k.code == Space ? tr("Leertaste") : k.text);
        }
    }
}
