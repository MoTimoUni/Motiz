#include "Frame.h"

#include "Theme.h"

#include <QMouseEvent>
#include <QPainter>
#include <QPointingDevice>
#include <QScreen>
#include <QSettings>
#include <QWindow>

using theme::colors;

bool frame::own() { return QSettings().value("window/own", true).toBool(); }
void frame::setOwn(bool on) { QSettings().setValue("window/own", on); }

// Windows hört beim Verschieben und Vergrößern nur auf die Maus. Mit Finger und Stift bewegt die App das Fenster dann selbst.
static bool systemDrags(const QMouseEvent *e)
{
#ifdef Q_OS_WIN
    return e->pointingDevice() && e->pointingDevice()->type() == QInputDevice::DeviceType::Mouse;
#else
    Q_UNUSED(e)
    return true;
#endif
}

void HeaderBar::paintEvent(QPaintEvent *)
{
    QPainter p(this);
    p.fillRect(rect(), colors().bar);
    p.fillRect(0, height() - 1, width(), 1, colors().border);
}

void HeaderBar::mousePressEvent(QMouseEvent *e)
{
    m_down = e->button() == Qt::LeftButton;
    m_drag = false;
    m_at = e->globalPosition();
}

void HeaderBar::mouseMoveEvent(QMouseEvent *e)
{
    if (m_drag)
        return dragTo(e->globalPosition());
    if (!m_down || !frame::own() || window()->isFullScreen() || QLineF(m_at, e->globalPosition()).length() < 12)
        return;
    m_down = false;
    QWidget *top = window();
    if (QWindow *w = top->windowHandle(); !w || (systemDrags(e) && w->startSystemMove()))
        return;
    m_grab = m_at - top->pos();
    if (top->isMaximized()) { // löst sich vom Rand, der Finger bleibt an derselben Stelle der Kopfzeile
        const double x = m_grab.x() / top->width();
        top->showNormal();
        m_grab.setX(x * top->width());
    }
    m_drag = true;
    dragTo(e->globalPosition());
}

void HeaderBar::dragTo(const QPointF &global)
{
    QPoint p = (global - m_grab).toPoint();
    // Die Kopfzeile muss greifbar bleiben
    const QScreen *s = QGuiApplication::screenAt(global.toPoint());
    const QRect a = (s ? s : window()->screen())->availableGeometry();
    p.setY(std::clamp(p.y(), a.top(), std::max(a.top(), a.bottom() - height())));
    window()->move(p);
}

void HeaderBar::mouseDoubleClickEvent(QMouseEvent *e)
{
    m_down = m_drag = false;
    if (e->button() == Qt::LeftButton && frame::own())
        emit doubleTapped();
}

namespace {
constexpr int kEdge = 9, kCorner = 34;

class Edge : public QWidget {
public:
    Edge(Qt::Edges e, QWidget *root) : QWidget(root), m_e(e)
    {
        setObjectName("frame-edge");
        setAttribute(Qt::WA_NoMousePropagation);
        setCursor(corner() ? Qt::SizeFDiagCursor : e & (Qt::LeftEdge | Qt::RightEdge) ? Qt::SizeHorCursor : Qt::SizeVerCursor);
    }
    bool corner() const { return (m_e & (Qt::LeftEdge | Qt::RightEdge)) && (m_e & Qt::BottomEdge); }
    void place(const QSize &s)
    {
        const int w = corner() ? kCorner : m_e & (Qt::LeftEdge | Qt::RightEdge) ? kEdge : s.width() - kCorner;
        const int h = corner() ? kCorner : m_e & Qt::BottomEdge ? kEdge : s.height() - (m_e & Qt::RightEdge ? kCorner : 0);
        setGeometry(m_e & Qt::RightEdge ? s.width() - w : 0, m_e & Qt::BottomEdge ? s.height() - h : 0, w, h);
    }
protected:
    void mousePressEvent(QMouseEvent *e) override
    {
        m_drag = false;
        if (QWindow *w = window()->windowHandle(); !w || (systemDrags(e) && w->startSystemResize(m_e)))
            return;
        m_drag = true;
        m_at = e->globalPosition();
        m_from = window()->geometry();
    }
    void mouseMoveEvent(QMouseEvent *e) override
    {
        if (!m_drag)
            return;
        const QPoint d = (e->globalPosition() - m_at).toPoint();
        const QSize min = window()->minimumSizeHint().expandedTo(window()->minimumSize());
        QRect g = m_from;
        if (m_e & Qt::LeftEdge) g.setLeft(std::min(g.left() + d.x(), g.right() + 1 - min.width()));
        if (m_e & Qt::RightEdge) g.setWidth(std::max(g.width() + d.x(), min.width()));
        if (m_e & Qt::BottomEdge) g.setHeight(std::max(g.height() + d.y(), min.height()));
        window()->setGeometry(g);
    }
    void mouseReleaseEvent(QMouseEvent *) override { m_drag = false; }
    void paintEvent(QPaintEvent *) override
    {
        QPainter p(this);
        const QColor c = theme::mix(colors().border, colors().dim, 0.4);
        if (m_e & Qt::LeftEdge) p.fillRect(0, 0, 1, height(), c);
        if (m_e & Qt::RightEdge) p.fillRect(width() - 1, 0, 1, height(), c);
        if (m_e & Qt::BottomEdge) p.fillRect(0, height() - 1, width(), 1, c);
        if (!corner())
            return;
        // Griff unten rechts
        p.setRenderHint(QPainter::Antialiasing);
        p.setPen(QPen(c, 2.2, Qt::SolidLine, Qt::RoundCap));
        for (const int d : {9, 16}) {
            const double y = height() - 5;
            p.drawLine(QPointF(width() - 5 - d, y), QPointF(width() - 5, y - d));
        }
    }
private:
    Qt::Edges m_e;
    QPointF m_at;
    QRect m_from;
    bool m_drag = false;
};
} // namespace

FrameEdges::FrameEdges(QWidget *root) : QObject(root), m_root(root)
{
    // In den anderen Ecken sitzen Knöpfe, dort genügt der schmale Rand
    for (const Qt::Edges e : {Qt::Edges(Qt::LeftEdge), Qt::Edges(Qt::RightEdge), Qt::Edges(Qt::BottomEdge), Qt::BottomEdge | Qt::RightEdge})
        m_e << new Edge(e, root);
}

void FrameEdges::refresh()
{
    const QWidget *w = m_root->window();
    const bool on = frame::own() && !(w->windowState() & (Qt::WindowMaximized | Qt::WindowFullScreen));
    for (QWidget *e : std::as_const(m_e)) {
        static_cast<Edge *>(e)->place(m_root->size());
        e->setVisible(on);
        if (on)
            e->raise();
    }
}
