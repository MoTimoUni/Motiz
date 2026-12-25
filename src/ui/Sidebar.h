#pragma once
// Seitenleiste mit Seiten, Lesezeichen und Inhaltsverzeichnis, Suche, dazu die große Seitenübersicht.

#include "Canvas.h"
#include "Widgets.h"

#include <atomic>

class QLineEdit;
class QListWidget;
class QLabel;
class QStackedWidget;
class Contents;

// Seitenbilder zum Wischen, Antippen, Auswählen und Umsortieren mit dem Finger.
// Halten hebt eine Seite an: ziehen verschiebt sie, loslassen ohne Ziehen wählt sie aus.
class PageGrid : public QWidget {
    Q_OBJECT
public:
    PageGrid(Canvas *c, bool wide, QWidget *parent = nullptr);
    void reset();                         // Dokument gewechselt
    void showPage(int i);
    QVector<int> selected() const;
    bool selecting() const { return m_select; }
    void setSelecting(bool on);
    void selectAll();
    QRect pageRect(int i) const;          // Feld samt Nummer, in Widget-Koordinaten
signals:
    void opened(int page);
    void selectionChanged();
protected:
    void paintEvent(QPaintEvent *) override;
    void resizeEvent(QResizeEvent *) override;
    void showEvent(QShowEvent *) override;
    void mousePressEvent(QMouseEvent *e) override;
    void mouseMoveEvent(QMouseEvent *e) override;
    void mouseReleaseEvent(QMouseEvent *e) override;
    void contextMenuEvent(QContextMenuEvent *e) override;
    void wheelEvent(QWheelEvent *e) override;
private:
    void layoutPages();
    void scrollTo(double y);
    int at(const QPointF &p) const;
    int gapAt(const QPointF &p) const;    // Einfügestelle beim Ziehen
    QSizeF thumbSize(int i) const;
    void paintThumb(QPainter &p, int i, const QRectF &r, bool lifted);
    Canvas *m_c;
    bool m_wide, m_select = false;
    QVector<QRectF> m_cells;
    double m_h = 0, m_off = 0, m_vel = 0;
    QSet<quint64> m_sel;
    int m_press = -1, m_gap = -1;
    bool m_moved = false, m_lift = false;
    QPointF m_start, m_pos;
    double m_startOff = 0;
    quint64 m_time = 0;
    QTimer m_hold, m_fling, m_edge;
    QElapsedTimer m_clock;
    mutable QHash<quint64, QPair<qint64, QPixmap>> m_scaled;
};

class Sidebar : public QWidget {
    Q_OBJECT
public:
    explicit Sidebar(Canvas *canvas, QWidget *parent = nullptr);
    void setDocument(Document *doc);
    void showSearch();
    // Sucht im Dokument und springt zum nth-ten Treffer auf dieser Seite
    void find(const QString &needle, int page, int nth);
    void showContents();
    void openTab(int tab);              // 0 Seiten, 1 Inhalt, 2 Suche
    void setEndless(bool on);           // ohne Seiten bleibt nur die Suche
    QVector<int> selectedPages() const;  // leer, wenn nichts markiert
    PageGrid *grid() const { return m_pages; }

signals:
    void addPage(QWidget *anchor);
    void pageMenu(QWidget *anchor);
    void removePages(const QVector<int> &pages);
    void overview();

protected:
    void paintEvent(QPaintEvent *) override;

private:
    void startSearch(const QString &s, int page = -1, int nth = 0);
    void goToHit(int i);
    void refreshTools();
    Canvas *m_c;
    Segments *m_tabs;
    QStackedWidget *m_stack;
    PageGrid *m_pages;
    Contents *m_contents;
    QLineEdit *m_edit;
    QListWidget *m_results;
    QLabel *m_info, *m_count;
    QWidget *m_selHead;
    QTimer m_delay;
    std::shared_ptr<std::atomic_int> m_gen = std::make_shared<std::atomic_int>(0);
    struct Hit {
        quint64 page;
        QVector<QRectF> rects;
        inf::FramePtr frame;            // auf der endlosen Fläche: rects gelten darin
    };
    QVector<Hit> m_hits;
    int m_before = -1;                  // Reiter vor setEndless()
};
