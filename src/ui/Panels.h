#pragma once
// Einstellfelder der Werkzeuge.

#include "Sheets.h"
#include "core/ToolState.h"
#include "model/DocState.h"

class QGridLayout;

class PenPanel : public PopupPanel {
    Q_OBJECT
public:
    PenPanel(ToolState *t, QWidget *window);
    void edit(int index);
private:
    void apply(const std::function<void(PenPreset &)> &f);
    void refresh();
    ToolState *m_t;
    int m_i = 0;
    bool m_busy = false;
    TileGroup *m_kind, *m_dash;
    ColorGrid *m_color;
    ValueSlider *m_width, *m_opacity, *m_nib;
    QWidget *m_dashRow, *m_preview;
};

class EraserPanel : public PopupPanel {
    Q_OBJECT
public:
    EraserPanel(ToolState *t, QWidget *window);
};

class SelectPanel : public PopupPanel {
    Q_OBJECT
public:
    SelectPanel(ToolState *t, QWidget *window);
};

class ShapePanel : public PopupPanel {
    Q_OBJECT
public:
    ShapePanel(ToolState *t, QWidget *window);
};

class TextPanel : public PopupPanel {
    Q_OBJECT
public:
    TextPanel(ToolState *t, QWidget *window);
};

class MarkPanel : public PopupPanel {
    Q_OBJECT
public:
    MarkPanel(ToolState *t, QWidget *window);
};

class TablePanel : public PopupPanel {
    Q_OBJECT
public:
    explicit TablePanel(QWidget *window);
signals:
    void chosen(int rows, int cols);
};

// Kleines Blatt mit Lineatur
void paintPaper(QPainter &p, const QRectF &r, const Template &t, double spacing = 0);
QString templateShort(Template::Kind k);

QColor lineOn(const QColor &paper); // Linienfarbe, die sich auf diesem Papier zeigt

// Auswahl einer Papiervorlage samt Linienabstand und Papierfarbe
class TemplatePicker : public QWidget {
    Q_OBJECT
public:
    explicit TemplatePicker(QWidget *parent = nullptr);
    void setTemplate(const Template &t);
    void setEndless(bool on); // nur Muster, die in jeder Vergrößerung funktionieren
    const Template &value() const { return m_t; }
signals:
    void changed();
    void started();  // Linienabstand wird gezogen: ein Schritt für Rückgängig
    void finished();
private:
    void mixPaper();
    Template m_t;
    QColor m_own; // selbst gemischte Papierfarbe
    TileGroup *m_kind, *m_paper;
    QGridLayout *m_grid;
    QVector<QWidget *> m_tiles;
    ValueSlider *m_space;
};

class PagePanel : public PopupPanel {
    Q_OBJECT
public:
    enum Where { Before, After, End };
    PagePanel(ToolState *t, QWidget *window);
    // fresh: für eine neue Notiz statt für eine weitere Seite
    void prepare(bool fresh, const QSizeF &currentPt = {});
signals:
    void add(const PageState &page, int count, int where);
private:
    void sizeChanged();
    ToolState *m_t;
    QSizeF m_cur;
    TemplatePicker *m_tpl;
    TextButton *m_size;
    Segments *m_orient;
    QWidget *m_custom, *m_places;
    Stepper *m_count, *m_cw, *m_ch;
    TextButton *m_create;
};

// Papier vorhandener Seiten: Muster, Linienabstand und Farbe, wirkt sofort
class PaperPanel : public PopupPanel {
    Q_OBJECT
public:
    explicit PaperPanel(QWidget *window);
    void prepare(const Template &t, bool more, bool endless = false); // more: es gibt noch andere Seiten mit Papier
signals:
    void changed(const Template &t, bool everywhere);
    void started();
    void finished();
private:
    TemplatePicker *m_tpl;
    TextButton *m_all;
};

class ExtendPanel : public PopupPanel {
    Q_OBJECT
public:
    enum Scope { ThisPage, FromHere, AllPages };
    explicit ExtendPanel(QWidget *window);
    void setSize(double percent);
signals:
    // side: 0 rechts, 1 links, 2 unten, 3 oben; fraction relativ zur Seitengröße
    void apply(int side, double fraction, const Template &t, int scope);
    void stretch(int side, const Template &t, int scope); // Größe selbst ziehen
    void removeAll(int scope);
private:
    ValueSlider *m_size;
};
