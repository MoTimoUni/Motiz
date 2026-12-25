#pragma once
// Notizplatz mit der Hand aufziehen: ein Griff an der Seitenkante, das Papier wächst beim Ziehen mit.
#include "model/Template.h"

#include <QTimer>
#include <QWidget>

class Canvas;
class QLabel;
class Surface;

class Stretcher : public QWidget {
    Q_OBJECT
public:
    explicit Stretcher(Canvas *canvas);
    void start(int side, const Template &t);   // 0 rechts, 1 links, 2 unten, 3 oben
    void finish();
    bool active() const { return !isHidden(); }
    QPointF grip() const;                      // Mitte des Griffs in Widget-Koordinaten
    double fraction() const;                   // Notizplatz im Verhältnis zur Seite
    static constexpr double kMost = 4;         // mehr als das Vierfache der Seite nicht

signals:
    void stretched(int side, double fraction, const Template &t); // losgelassen

protected:
    bool event(QEvent *e) override;
    bool eventFilter(QObject *o, QEvent *e) override;
    void paintEvent(QPaintEvent *) override;
    void mousePressEvent(QMouseEvent *e) override;
    void mouseMoveEvent(QMouseEvent *e) override;
    void mouseReleaseEvent(QMouseEvent *e) override;
    void keyPressEvent(QKeyEvent *e) override;

private:
    bool sideways() const { return m_side < 2; }
    int page() const;
    double base() const;                       // Länge der Seite ohne Notizplatz, in Punkten
    double stored() const;                     // Notizplatz, der schon im Dokument steht
    double edge() const;                       // Lage der gezogenen Kante im Widget
    QRectF free() const;                       // Widget ohne die Streifen unter den Leisten
    QRectF gripRect() const;
    QRectF spaceRect(double from, double to) const; // Notizplatz zwischen zwei Längen, Seitenkoordinaten
    bool grabs(const QPointF &p) const;
    void arrange(bool smooth);                 // Seite so stellen, dass zum Ziehen Platz ist
    void follow();                             // Kante unter den Finger
    void pull();                               // am Fensterrand weiterziehen
    void placeBar();

    Canvas *m_canvas;
    Surface *m_bar;
    QLabel *m_hint;
    int m_side = 0;
    Template m_tpl;
    quint64 m_page = 0;
    double m_space = 0;                        // Punkte
    bool m_down = false, m_pulling = false, m_moved = false, m_changed = false;
    QPointF m_pos, m_start;
    double m_grab = 0;                         // Abstand des Fingers von der Kante
    QTimer m_pull;
};
