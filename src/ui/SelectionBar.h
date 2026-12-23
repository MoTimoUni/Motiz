#pragma once
// Kleine Leiste an der Auswahl: Farbe, Stärke, Duplizieren, Tabellenbefehle, Löschen ...

#include "Canvas.h"
#include "Panels.h"

class SelectionBar : public Surface {
    Q_OBJECT
public:
    SelectionBar(Canvas *canvas, QWidget *stage, QWidget *window);
    void refresh();

private:
    IconButton *add(const QString &icon, const QString &name, const std::function<void()> &f);
    void place();
    Canvas *m_c;
    PopupPanel *m_style;
    ColorGrid *m_color, *m_fill;
    ValueSlider *m_width, *m_opacity, *m_font;
    QWidget *m_fillBox;
    IconButton *m_edit, *m_styleBtn, *m_table;
};
