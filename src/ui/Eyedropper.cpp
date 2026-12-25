#include "Eyedropper.h"

#include "Theme.h"
#include "Widgets.h"
#ifdef Q_OS_WASM
#include "web/Web.h"
#endif
#ifdef NB_PORTAL
#include <QDBusArgument>
#include <QDBusConnection>
#include <QDBusMessage>
#include <QDBusPendingCallWatcher>
#include <QDBusPendingReply>
#include <QRandomGenerator>
#endif

#include <QApplication>
#include <QHBoxLayout>
#include <QKeyEvent>
#include <QLabel>
#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>
#include <QPointer>
#include <QScreen>
#include <QTimer>

using theme::colors;

constexpr double kRadius = 64;  // Lupe
constexpr int kCells = 11;      // so viele Bildpunkte zeigt sie nebeneinander
constexpr double kLift = 40;    // Abstand zwischen Finger und Lupe

ColorLoupe::ColorLoupe(QWidget *parent, const QImage &picture, bool withHint)
    : QWidget(parent, parent ? Qt::Widget : Qt::Window | Qt::FramelessWindowHint | Qt::WindowStaysOnTopHint | Qt::Tool), m_picture(picture)
{
    m_picture.setDevicePixelRatio(1);
    setObjectName("eyedropper");
    setAttribute(Qt::WA_NoMousePropagation);
    setAttribute(Qt::WA_OpaquePaintEvent);
    setProperty("noflick", true);
    setMouseTracking(true);
    setCursor(Qt::CrossCursor);
    setFocusPolicy(Qt::StrongFocus);
    if (!withHint)
        return;
    auto *bar = new Surface(this, 24, 2);
    auto *l = new QHBoxLayout(bar);
    l->setContentsMargins(20, 6, 6, 6);
    l->setSpacing(14);
    l->addWidget(new QLabel(tr("Farbe antippen. Zum genauen Zielen halten und ziehen.")));
    auto *no = new TextButton(tr("Abbrechen"), TextButton::Tonal);
    no->setObjectName("eyedropper-cancel");
    no->setHeightPx(40);
    connect(no, &QAbstractButton::clicked, this, [this] { finish({}); });
    l->addWidget(no);
    m_bar = bar;
}

QColor ColorLoupe::colorAt(const QPointF &p) const
{
    if (m_picture.isNull() || width() < 1 || height() < 1)
        return {};
    const int x = std::clamp(int(p.x() * m_picture.width() / width()), 0, m_picture.width() - 1);
    const int y = std::clamp(int(p.y() * m_picture.height() / height()), 0, m_picture.height() - 1);
    return QColor(m_picture.pixel(x, y));
}

void ColorLoupe::finish(const QColor &c)
{
    if (std::exchange(m_done, true))
        return;
    emit picked(c);
}

// Über dem Finger, am oberen Rand darunter
QRectF ColorLoupe::loupe() const
{
    QPointF c = m_pos - QPointF(0, kRadius + kLift);
    if (c.y() < kRadius + 6)
        c.setY(m_pos.y() + kRadius + kLift);
    c.setX(std::clamp(c.x(), kRadius + 6, std::max(kRadius + 6, width() - kRadius - 6)));
    return {c.x() - kRadius, c.y() - kRadius, 2 * kRadius, 2 * kRadius};
}

void ColorLoupe::moveTo(const QPointF &p, bool show)
{
    const auto dirty = [this] { update(loupe().united(QRectF(m_pos, m_pos)).adjusted(-10, -10, 10, 10).toAlignedRect()); };
    if (m_show)
        dirty();
    m_pos = p;
    m_show = show;
    if (m_show)
        dirty();
}

bool ColorLoupe::event(QEvent *e)
{
    if (e->type() == QEvent::ShortcutOverride)
        e->accept(); // Kürzel des Hauptfensters ruhen solange
    return QWidget::event(e);
}

void ColorLoupe::resizeEvent(QResizeEvent *)
{
    if (!m_bar)
        return;
    m_bar->findChild<QLabel *>()->setVisible(width() > 560);
    m_bar->adjustSize();
    m_bar->move((width() - m_bar->width()) / 2, 18);
}

void ColorLoupe::mousePressEvent(QMouseEvent *e)
{
    m_down = true;
    if (m_bar)
        m_bar->hide(); // auch die Farbe darunter darf es sein
    moveTo(e->position(), true);
}

void ColorLoupe::mouseMoveEvent(QMouseEvent *e) { moveTo(e->position(), true); }

void ColorLoupe::mouseReleaseEvent(QMouseEvent *e)
{
    if (!std::exchange(m_down, false))
        return;
    if (rect().contains(e->position().toPoint()))
        return finish(colorAt(e->position()));
    if (m_bar) // außerhalb losgelassen
        m_bar->show();
    moveTo(e->position(), false);
}

void ColorLoupe::leaveEvent(QEvent *)
{
    if (!m_down)
        moveTo(m_pos, false);
}

void ColorLoupe::keyPressEvent(QKeyEvent *e)
{
    if (e->key() == Qt::Key_Escape)
        finish({});
    e->accept();
}

void ColorLoupe::closeEvent(QCloseEvent *e)
{
    e->accept();
    finish({});
}

void ColorLoupe::paintEvent(QPaintEvent *)
{
    QPainter p(this);
    p.drawImage(QRectF(rect()), m_picture, QRectF(m_picture.rect()));
    if (!m_show)
        return;
    const QRectF r = loupe();
    const QColor c = colorAt(m_pos);
    const double cell = 2 * kRadius / kCells;
    const QPoint at(int(m_pos.x() * m_picture.width() / std::max(1, width())), int(m_pos.y() * m_picture.height() / std::max(1, height())));
    p.setRenderHint(QPainter::Antialiasing);
    theme::shadow(p, r, kRadius, 2);
    QPainterPath round;
    round.addEllipse(r);
    p.save();
    p.setClipPath(round);
    p.fillRect(r, colors().canvas);
    p.setRenderHint(QPainter::Antialiasing, false);
    p.drawImage(r, m_picture, QRectF(at.x() - kCells / 2, at.y() - kCells / 2, kCells, kCells));
    p.restore();
    // Breiter Ring in der getroffenen Farbe, hell und dunkel eingefasst, damit er sich überall abhebt
    p.setBrush(Qt::NoBrush);
    p.setPen(QPen(Qt::white, 14));
    p.drawEllipse(r.adjusted(2, 2, -2, -2));
    p.setPen(QPen(c, 9));
    p.drawEllipse(r.adjusted(2, 2, -2, -2));
    p.setPen(QPen(QColor(20, 24, 48, 90), 1));
    p.drawEllipse(r.adjusted(-5, -5, 5, 5));
    const QRectF mid(r.center().x() - cell / 2, r.center().y() - cell / 2, cell, cell);
    p.setPen(QPen(Qt::white, 3.5));
    p.drawRect(mid);
    p.setPen(QPen(QColor(20, 24, 48), 1.5));
    p.drawRect(mid);
}

// ---------------------------------------------------------------- Woher die Farbe kommt

namespace {
using Done = std::function<void(const QColor &)>;

// Nur das eigene Fenster
void pickInside(QWidget *w, const Done &done)
{
    QWidget *root = uiRoot(w);
    auto *l = new ColorLoupe(root, root->grab().toImage(), true);
    QObject::connect(l, &ColorLoupe::picked, l, [l, done](const QColor &c) {
        l->hide();
        l->deleteLater();
        done(c);
    });
    l->setGeometry(root->rect());
    l->show();
    l->raise();
    l->setFocus();
}

#ifndef Q_OS_WASM
// Aufnahme aller Bildschirme, jede in einem eigenen Fenster darüber
void pickScreens(QWidget *w, const Done &done)
{
    QVector<QPair<QScreen *, QImage>> shots;
    for (QScreen *s : QGuiApplication::screens())
        if (const QImage i = s->grabWindow(0).toImage(); !i.isNull() && i.width() > 1)
            shots << qMakePair(s, i);
    if (shots.isEmpty())
        return pickInside(w, done);
    auto *all = new QObject(qApp); // lebt, solange gewählt wird
    auto open = std::make_shared<QVector<QPointer<ColorLoupe>>>();
    const auto finish = [all, open, done, w = QPointer<QWidget>(w)](const QColor &c) {
        if (open->isEmpty())
            return;
        const auto list = std::exchange(*open, {});
        for (const auto &l : list)
            if (l) {
                l->hide();
                l->deleteLater();
            }
        all->deleteLater();
        if (w)
            w->window()->activateWindow();
        done(c);
    };
    for (const auto &[s, i] : std::as_const(shots)) {
        auto *l = new ColorLoupe(nullptr, i, s == w->window()->screen());
        *open << l;
        QObject::connect(l, &ColorLoupe::picked, all, finish);
        l->setGeometry(s->geometry());
        l->show();
        if (s == w->window()->screen()) {
            l->raise();
            l->activateWindow();
            l->setFocus();
        }
    }
    // Wechselt man zu einem anderen Programm, läge die Aufnahme sonst weiter davor
    QObject::connect(qApp, &QGuiApplication::applicationStateChanged, all, [finish](Qt::ApplicationState s) {
        if (s != Qt::ApplicationActive)
            finish({});
    });
}
#endif
} // namespace

#ifdef NB_PORTAL
// Wayland gibt Programmen kein Bild vom Bildschirm, aber das System wählt die Farbe selbst aus
class PortalPick : public QObject {
    Q_OBJECT
public:
    PortalPick(QWidget *w, const Done &done) : QObject(qApp), m_w(w), m_done(done)
    {
        QDBusConnection bus = QDBusConnection::sessionBus();
        const QString token = QStringLiteral("motiz%1").arg(QRandomGenerator::global()->generate());
        const QString me = bus.baseService().mid(1).replace('.', '_');
        // Zuhören, bevor gefragt wird: Die Antwort kann schneller da sein als der Rückgabewert
        bus.connect({}, "/org/freedesktop/portal/desktop/request/" + me + "/" + token, "org.freedesktop.portal.Request", "Response", this, SLOT(response(uint, QVariantMap)));
        QDBusMessage m = QDBusMessage::createMethodCall("org.freedesktop.portal.Desktop", "/org/freedesktop/portal/desktop", "org.freedesktop.portal.Screenshot", "PickColor");
        m << QString() << QVariantMap{{"handle_token", token}};
        auto *wait = new QDBusPendingCallWatcher(bus.asyncCall(m), this);
        connect(wait, &QDBusPendingCallWatcher::finished, this, [this](QDBusPendingCallWatcher *c) {
            if (c->isError())
                finish({}, true); // kein solcher Dienst: dann nur im eigenen Fenster
        });
    }
private slots:
    void response(uint code, const QVariantMap &r)
    {
        double red = -1, green = 0, blue = 0;
        if (const QVariant v = r.value("color"); code == 0 && v.canConvert<QDBusArgument>()) {
            const auto a = v.value<QDBusArgument>();
            a.beginStructure();
            a >> red >> green >> blue;
            a.endStructure();
        }
        // 1: abgebrochen, 2: ging nicht
        finish(red < 0 ? QColor() : QColor::fromRgbF(float(std::clamp(red, 0.0, 1.0)), float(std::clamp(green, 0.0, 1.0)), float(std::clamp(blue, 0.0, 1.0))), code > 1);
    }
private:
    void finish(const QColor &c, bool inside)
    {
        if (std::exchange(m_over, true))
            return;
        deleteLater();
        if (inside && m_w)
            pickInside(m_w, m_done);
        else
            m_done(c);
    }
    QPointer<QWidget> m_w;
    Done m_done;
    bool m_over = false;
};
#endif

eyedropper::Source eyedropper::source = eyedropper::Auto;

void eyedropper::pick(QWidget *w, const Done &done)
{
#ifdef Q_OS_WASM
    // Sofort: Der Browser erlaubt es nur direkt nach dem Antippen
    if (!web::pickColor([w = QPointer<QWidget>(w), done](const QColor &c, bool failed) {
            if (failed && w)
                pickInside(w, done);
            else
                done(c);
        }))
        pickInside(w, done);
#else
    // Erst muss vom Bildschirm verschwunden sein, was der Aufrufer gerade versteckt hat
    QTimer::singleShot(160, w, [w, done] {
        if (source == Inside)
            return pickInside(w, done);
#ifdef NB_PORTAL
        if (QGuiApplication::platformName().startsWith("wayland") || source == Portal) {
            new PortalPick(w, done);
            return;
        }
#endif
        pickScreens(w, done);
    });
#endif
}

#ifdef NB_PORTAL
#include "Eyedropper.moc"
#endif
