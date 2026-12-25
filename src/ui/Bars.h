#pragma once
// Die Leisten rund ums Papier: schwebende Werkzeugleiste (an jeden Rand ziehbar), Stiftehalter, Tabs.

#include "Widgets.h"
#include "core/ToolState.h"

// Zeichnet einen Stift mit der Spitze nach oben; top = Spitze, bottom = unteres Ende
void paintPen(QPainter &p, const PenPreset &q, double cx, double top, double bottom);

// Stiftehalter: antippen wählt, erneut antippen stellt ein, halten und ziehen sortiert, wischen blättert
class PenTray : public QWidget {
    Q_OBJECT
public:
    static constexpr int kCell = 46;
    PenTray(ToolState *t, QWidget *parent);
    void setTurn(int degrees);            // 0 stehend, 90/-90 liegend an senkrechten Leisten
    bool vertical() const { return m_turn != 0; }
    int contentLength() const { return (int(m_t->pens().size()) + 1) * kCell; }
    QRect penRect(int i) const;           // i == Anzahl: Plus
    void showCurrent();
signals:
    void edit(int pen);
protected:
    void paintEvent(QPaintEvent *) override;
    void mousePressEvent(QMouseEvent *e) override;
    void mouseMoveEvent(QMouseEvent *e) override;
    void mouseReleaseEvent(QMouseEvent *e) override;
    void contextMenuEvent(QContextMenuEvent *e) override;
    void resizeEvent(QResizeEvent *) override;
private:
    double along(const QPointF &p) const { return vertical() ? p.y() : p.x(); }
    int length() const { return vertical() ? height() : width(); }
    void scrollTo(double o);
    int at(double pos) const;
    ToolState *m_t;
    int m_turn = 0, m_press = -1, m_drag = -1;
    double m_off = 0, m_start = 0, m_startOff = 0, m_now = 0;
    bool m_moved = false;
    QTimer m_hold;
};

class Dock : public Surface {
    Q_OBJECT
public:
    enum Edge { Top, Bottom, Left, Right };
    static constexpr int kThick = 72, kGap = 10;
    Dock(ToolState *t, QWidget *stage);
    IconButton *add(IconButton *b);
    void addLine();
    void addTray();
    PenTray *tray() const { return m_tray; }
    Edge edge() const { return m_edge; }
    bool vertical() const { return m_edge >= Left; }
    void setEdge(Edge e);
    static bool captions();
    void setCaptions(bool on);
    void setShown(QWidget *w, bool on);   // einzelne Werkzeuge ausblenden
    void place();
    QMargins reserve() const;             // Platz, den das Papier am Rand frei lassen soll
signals:
    void moved();
    void menuRequested(QWidget *grip);
protected:
    void paintEvent(QPaintEvent *e) override;
private:
    friend class DockGrip;
    struct Part {
        QWidget *w;                       // nullptr: Trennlinie
        int pos = 0;
    };
    void dragTo(const QPoint &stagePos);
    void drop(const QPoint &stagePos);
    ToolState *m_t;
    QWidget *m_grip;
    PenTray *m_tray = nullptr;
    QVector<Part> m_parts;
    Edge m_edge = Top;
    bool m_dragging = false;
};

class TabStrip : public QWidget {
    Q_OBJECT
public:
    explicit TabStrip(QWidget *parent = nullptr);
    void setTabs(const QStringList &titles, int current);
    QRect tabRect(int i) const;
    QRect closeRect(int i) const;
    int current() const { return m_cur; }
    QSize sizeHint() const override;
    QSize minimumSizeHint() const override { return {60, 56}; }
signals:
    void activated(int i);
    void closeRequested(int i);
    void menuRequested(int i, const QRect &rect); // aktiven Tab antippen oder einen anderen halten
protected:
    void paintEvent(QPaintEvent *) override;
    void mousePressEvent(QMouseEvent *e) override;
    void mouseMoveEvent(QMouseEvent *e) override;
    void mouseReleaseEvent(QMouseEvent *e) override;
    void mouseDoubleClickEvent(QMouseEvent *e) override;
    void contextMenuEvent(QContextMenuEvent *e) override;
    void resizeEvent(QResizeEvent *) override { reveal(); }
private:
    int natural(int i) const;
    double shrink() const;
    int total() const;
    void reveal();
    int tabAt(const QPoint &p) const;
    QStringList m_titles;
    int m_cur = -1, m_press = -1;
    bool m_onClose = false, m_moved = false, m_long = false;
    double m_off = 0, m_start = 0, m_startOff = 0;
    QTimer m_hold;
};
