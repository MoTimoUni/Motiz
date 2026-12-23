#pragma once
// Aufklappbare Bedienfelder unter den Werkzeugknöpfen. Alle liegen als Kind im Hauptfenster
// (keine eigenen Fenster), damit sie unter Wayland und X11 gleich funktionieren.

#include "core/ToolState.h"
#include "model/DocState.h"

#include <QFrame>
#include <QPointer>
#include <functional>

class QVBoxLayout;
class QButtonGroup;
class QLabel;

class PopupPanel : public QFrame {
    Q_OBJECT
public:
    explicit PopupPanel(QWidget *window);
    // Unter (oder über) dem Anker öffnen
    void popup(QWidget *anchor);
    void popupAt(const QPoint &windowPos);
    static void closeCurrent();
    static PopupPanel *current();

protected:
    bool eventFilter(QObject *o, QEvent *e) override;
    void hideEvent(QHideEvent *e) override;
    QVBoxLayout *m_box;

private:
    void open(QPoint p);
    QPointer<QWidget> m_anchor;
};

// Farbfeld mit Palette, zuletzt benutzten Farben und freier Wahl
class ColorGrid : public QWidget {
    Q_OBJECT
public:
    explicit ColorGrid(bool allowNone = false, QWidget *parent = nullptr);
    void setColor(const QColor &c);
    QSize sizeHint() const override;
signals:
    void picked(const QColor &c); // Alpha 0 = keine
protected:
    void paintEvent(QPaintEvent *) override;
    void mousePressEvent(QMouseEvent *e) override;
private:
    QVector<QColor> all() const;
    QRect cell(int i) const;
    bool m_none;
    QColor m_cur;
};

// Beschrifteter Schieberegler mit Zahlenanzeige; exp: feine Abstufung bei kleinen Werten
class ValueSlider : public QWidget {
    Q_OBJECT
public:
    ValueSlider(const QString &label, double min, double max, const QString &suffix, int decimals, bool exp, QWidget *parent = nullptr);
    void setValue(double v);
    double value() const { return m_v; }
signals:
    void changed(double v);
    void started();  // Regler angefasst bzw. losgelassen: dazwischen ein Undo-Schritt
    void finished();
private:
    double m_min, m_max, m_v = 0;
    QString m_suffix;
    int m_dec;
    bool m_exp;
    class QSlider *m_slider;
    QLabel *m_num;
};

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
    QButtonGroup *m_kind, *m_dash;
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

// Auswahl einer Papiervorlage samt Linienabstand und Farben
class TemplatePicker : public QWidget {
    Q_OBJECT
public:
    explicit TemplatePicker(QWidget *parent = nullptr);
    void setTemplate(const Template &t);
    const Template &value() const { return m_t; }
signals:
    void changed();
private:
    Template m_t;
    QButtonGroup *m_kind;
    ValueSlider *m_space;
    class QComboBox *m_paper;
};

class PagePanel : public PopupPanel {
    Q_OBJECT
public:
    enum Where { Before, After, End };
    PagePanel(ToolState *t, QWidget *window);
    void setCurrentSize(const QSizeF &pt) { m_cur = pt; }
signals:
    void add(const PageState &page, int count, int where);
private:
    ToolState *m_t;
    QSizeF m_cur;
};

class ExtendPanel : public PopupPanel {
    Q_OBJECT
public:
    enum Scope { ThisPage, FromHere, AllPages };
    explicit ExtendPanel(QWidget *window);
signals:
    // side: 0 rechts, 1 links, 2 unten, 3 oben; fraction relativ zur Seitengröße
    void apply(int side, double fraction, const Template &t, int scope);
    void removeAll(int scope);
};
