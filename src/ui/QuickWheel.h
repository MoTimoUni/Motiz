#pragma once
// Verschiebbarer Schnellkreis: Mitte antippen klappt ihn auf und zu, ziehen verschiebt ihn.
// Innen Aktionen (frei belegbar), außen die Lieblingsstifte, ganz außen die Strichstärke.

#include "core/ToolState.h"

#include <QTimer>
#include <QWidget>

class QuickWheel : public QWidget {
    Q_OBJECT
public:
    QuickWheel(ToolState *tools, QWidget *parent);

    struct ActionInfo {
        QString id, icon, label;
    };
    static const QVector<ActionInfo> &available();

    bool expanded() const { return m_open; }
    void setExpanded(bool on);
    void setUndoState(bool canUndo, bool canRedo);
    void keepInside();          // nach Größenänderung des Fensters

    // Für Tests: Mittelpunkte der Felder in Widget-Koordinaten
    QPointF actionPos(int slot) const;
    QPointF penPos(int pen) const;
    QPointF centerPos() const { return rect().center(); }

signals:
    void triggered(const QString &id);
    void editPen(int index, const QPoint &globalPos);

protected:
    void paintEvent(QPaintEvent *) override;
    void mousePressEvent(QMouseEvent *e) override;
    void mouseMoveEvent(QMouseEvent *e) override;
    void mouseReleaseEvent(QMouseEvent *e) override;
    void contextMenuEvent(QContextMenuEvent *e) override;

private:
    enum Zone { Outside, Center, ActionRing, PenRing, WidthRing };
    struct Hit {
        Zone zone = Outside;
        int index = -1;
    };
    Hit hitTest(const QPointF &p) const;
    void setWidthFromPos(const QPointF &p);
    void longPress();
    void chooseAction(int slot, const QPoint &global);
    void applySize(const QPointF &centerInParent);
    QPointF centerInParent() const { return QPointF(pos()) + QPointF(width() / 2.0, height() / 2.0); }
    int penCount() const { return std::min<int>(m_t->pens().size(), 10); }

    ToolState *m_t;
    bool m_open = false, m_undo = false, m_redo = false;
    QStringList m_slots;
    Hit m_press;
    QPointF m_pressPos, m_grab;
    bool m_moved = false, m_long = false;
    QTimer m_hold;
};
