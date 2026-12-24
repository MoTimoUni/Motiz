#pragma once
// Eigener Fensterrahmen: Kopfzeile zum Ziehen, große Fensterknöpfe und fingerbreite Kanten.
// Die Knöpfe des Systems sind für die Maus gemacht und mit dem Finger kaum zu treffen.

#include "Widgets.h"

namespace frame {
bool own();                  // false: Rahmen des Systems (Einstellung, wirkt sofort)
void setOwn(bool on);
}

// Kopfzeile: ziehen verschiebt das Fenster, doppelt antippen macht es groß oder klein
class HeaderBar : public QWidget {
    Q_OBJECT
public:
    explicit HeaderBar(QWidget *parent = nullptr) : QWidget(parent) {}
signals:
    void doubleTapped();
protected:
    void paintEvent(QPaintEvent *) override;
    void mousePressEvent(QMouseEvent *e) override;
    void mouseMoveEvent(QMouseEvent *e) override;
    void mouseReleaseEvent(QMouseEvent *) override { m_down = false; }
    void mouseDoubleClickEvent(QMouseEvent *e) override;
private:
    QPointF m_at;
    bool m_down = false;
};

// Greifbare Fensterkanten, nur solange das Fenster nicht die ganze Fläche füllt
class FrameEdges : public QObject {
    Q_OBJECT
public:
    explicit FrameEdges(QWidget *root);
    void refresh();
private:
    QVector<QWidget *> m_e;
    QWidget *m_root;
};
