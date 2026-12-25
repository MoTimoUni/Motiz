#pragma once
// Pipette: nimmt eine Farbe vom Bildschirm. Auch von außerhalb, wo das System es erlaubt: unter Windows und X11 aus einer
// Aufnahme des Bildschirms, unter Wayland über die Farbauswahl des Systems, in Chrome und Edge über die des Browsers.
// Sonst (Firefox, Safari) nur aus dem Fenster von Motiz.

#include <QColor>
#include <QImage>
#include <QWidget>
#include <functional>

namespace eyedropper {
// Ruft done genau einmal auf. Ungültige Farbe: abgebrochen
void pick(QWidget *w, const std::function<void(const QColor &)> &done);
enum Source { Auto, Inside, Portal };
extern Source source; // für Tests
}

// Bild zum Antippen mit einer Lupe über dem Finger. Ohne Elternteil ein eigenes Fenster über den ganzen Bildschirm
class ColorLoupe : public QWidget {
    Q_OBJECT
public:
    ColorLoupe(QWidget *parent, const QImage &picture, bool withHint);
    QColor colorAt(const QPointF &p) const;

signals:
    void picked(const QColor &c); // ungültig: abgebrochen

protected:
    bool event(QEvent *e) override;
    void paintEvent(QPaintEvent *) override;
    void resizeEvent(QResizeEvent *) override;
    void mousePressEvent(QMouseEvent *e) override;
    void mouseMoveEvent(QMouseEvent *e) override;
    void mouseReleaseEvent(QMouseEvent *e) override;
    void leaveEvent(QEvent *) override;
    void keyPressEvent(QKeyEvent *e) override;
    void closeEvent(QCloseEvent *e) override;

private:
    void moveTo(const QPointF &p, bool show);
    void finish(const QColor &c);
    QRectF loupe() const;
    QImage m_picture;
    QWidget *m_bar = nullptr;
    QPointF m_pos;
    bool m_show = false, m_down = false, m_done = false;
};
