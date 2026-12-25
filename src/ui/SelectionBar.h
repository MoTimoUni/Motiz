#pragma once
// Kleine Leiste an der Auswahl: Farbe, Stärke, Schrift, Duplizieren, Tabellenbefehle, Löschen ...
// Beim Tippen zeigt sie nur, was zur Schrift gehört.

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
    QRect target() const;                            // Auswahl oder Textfeld, in Koordinaten der Ablage
    void openPanel(PopupPanel *p, QWidget *anchor);
    void buildFont(QWidget *window);
    void resizeText(const std::function<void()> &f); // die Leiste bleibt dabei unter dem Finger stehen
    Canvas *m_c;
    PopupPanel *m_style, *m_font;
    ColorGrid *m_color, *m_fill, *m_ink;
    ValueSlider *m_width, *m_opacity, *m_fillOpacity, *m_size;
    Segments *m_family, *m_align, *m_top;
    TextButton *m_boldRow, *m_italicRow;
    QWidget *m_fillBox;
    IconButton *m_edit, *m_styleBtn, *m_table, *m_crop, *m_cropAll, *m_cropDone, *m_wide;
    IconButton *m_smaller, *m_fontBtn, *m_bigger, *m_bold, *m_italic, *m_done, *m_double, *m_copy;
    bool m_still = false;
};
