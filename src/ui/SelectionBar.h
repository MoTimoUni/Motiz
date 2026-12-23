#pragma once
// Kleine Leiste an der Auswahl: Farbe, Stärke, Duplizieren, Tabellenbefehle, Löschen ...

#include "Canvas.h"
#include "Panels.h"

#include <QFrame>

class QToolButton;

class SelectionBar : public QFrame {
    Q_OBJECT
public:
    SelectionBar(Canvas *canvas, QWidget *stage, QWidget *window);
    void refresh();

private:
    QToolButton *add(const QString &icon, const QString &tip, const std::function<void()> &f);
    void place();
    Canvas *m_c;
    PopupPanel *m_style;
    ColorGrid *m_color, *m_fill;
    ValueSlider *m_width, *m_opacity, *m_font;
    QWidget *m_fillBox;
    QToolButton *m_edit, *m_styleBtn;
    QVector<QToolButton *> m_table;
};
