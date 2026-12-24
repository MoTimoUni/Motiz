#include "Frame.h"

#include "Theme.h"

#include <QMouseEvent>
#include <QPainter>
#include <QSettings>
#include <QWindow>

using theme::colors;

bool frame::own() { return QSettings().value("window/own", true).toBool(); }
void frame::setOwn(bool on) { QSettings().setValue("window/own", on); }

void HeaderBar::paintEvent(QPaintEvent *)
{
    QPainter p(this);
    p.fillRect(rect(), colors().bar);
    p.fillRect(0, height() - 1, width(), 1, colors().border);
}

void HeaderBar::mousePressEvent(QMouseEvent *e)
{
    m_down = e->button() == Qt::LeftButton;
    m_at = e->globalPosition();
}

void HeaderBar::mouseMoveEvent(QMouseEvent *e)
{
    if (!m_down || !frame::own() || window()->isFullScreen() || QLineF(m_at, e->globalPosition()).length() < 12)
        return;
    m_down = false;
    if (QWindow *w = window()->windowHandle())
        w->startSystemMove();
}

void HeaderBar::mouseDoubleClickEvent(QMouseEvent *e)
{
    m_down = false;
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
    void mousePressEvent(QMouseEvent *) override
    {
        if (QWindow *w = window()->windowHandle())
            w->startSystemResize(m_e);
    }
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
