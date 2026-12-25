#pragma once
// Bausteine für die Bedienung mit Finger und Stift: große Flächen, langes Drücken statt Rechtsklick,
// Wischen statt Bildlaufleiste, sichtbare Beschriftung statt Hinweis beim Darüberfahren.

#include <QAbstractButton>
#include <QElapsedTimer>
#include <QPointer>
#include <QTimer>
#include <functional>

class QAbstractScrollArea;
class QLabel;
class QVBoxLayout;

// Ansicht, in der alle schwebenden Teile liegen (Mittelteil des Hauptfensters)
QWidget *uiRoot(QWidget *w);

// ---------------------------------------------------------------- Flächen

// Schatten als eigenes Element unter der Fläche: nimmt keine Eingaben an, das Papier bleibt bis zum Rand beschreibbar
class Shadow : public QWidget {
public:
    Shadow(QWidget *target, double radius, int level);
    static Shadow *of(QWidget *target);
    void setStrength(double s) { m_s = s; update(); }
    void setShape(double radius, int level);
protected:
    void paintEvent(QPaintEvent *) override;
    bool eventFilter(QObject *o, QEvent *e) override;
private:
    void follow();
    QWidget *m_t;
    double m_r, m_s = 1;
    int m_level;
};

class Surface : public QWidget {
    Q_OBJECT
public:
    explicit Surface(QWidget *parent, double radius = 20, int level = 2);
    void setAlpha(double a) { m_alpha = a; update(); }
protected:
    void paintEvent(QPaintEvent *) override;
    double m_radius, m_alpha = 1;
};

// ---------------------------------------------------------------- Wischen

// Macht eine Liste oder Fläche mit Finger und Stift wischbar. Antippen löst aus, Wischen rollt, Halten meldet held.
class Flick : public QObject {
public:
    static Flick *on(QAbstractScrollArea *area);
    std::function<void(const QPoint &viewportPos)> held;
    QAbstractScrollArea *area() const { return m_a; }
private:
    friend class FlickHub;
    explicit Flick(QAbstractScrollArea *a);
    QAbstractScrollArea *m_a;
};

// ---------------------------------------------------------------- Knöpfe

// Gemeinsames: langes Drücken. Ohne eigene Bedeutung zeigt es den Namen des Knopfs.
class TouchButton : public QAbstractButton {
    Q_OBJECT
public:
    explicit TouchButton(QWidget *parent = nullptr);
    void setOn(bool on);                  // Zustand nur vom Programm gesetzt
    bool on() const { return m_on; }
    void setBare() { m_bare = true; }     // ohne Namensschild
signals:
    void held();
protected:
    void mousePressEvent(QMouseEvent *e) override;
    void mouseMoveEvent(QMouseEvent *e) override;
    void mouseReleaseEvent(QMouseEvent *e) override;
    void contextMenuEvent(QContextMenuEvent *e) override;
    void hideEvent(QHideEvent *e) override;
    bool m_on = false, m_long = false, m_bare = false;
    QTimer m_hold;
};

class IconButton : public TouchButton {
    Q_OBJECT
public:
    explicit IconButton(const QString &icon, const QString &name = {}, QWidget *parent = nullptr);
    void setIconName(const QString &n);
    void setName(const QString &n);
    void setCaption(bool on);             // Name unter dem Symbol
    void setSize(int px, int icon = 24);
    void setDot(const QColor &c);         // Farbe statt Symbol
    void setGlyph(const QString &t);      // Text statt Symbol, etwa die Schriftgröße
    void setAccent(bool on) { m_accent = on; update(); }
    void setAlert(bool on) { m_alert = on; update(); }
    void setBacked(bool on);              // eigene Fläche mit Schatten, für allein stehende Knöpfe
    QSize sizeHint() const override;
    QSize minimumSizeHint() const override { return sizeHint(); }
protected:
    void paintEvent(QPaintEvent *) override;
private:
    QString m_icon, m_glyph;
    QColor m_dot;
    int m_px = 48, m_ic = 24;
    bool m_caption = false, m_accent = false, m_alert = false, m_backed = false;
};

class TextButton : public TouchButton {
    Q_OBJECT
public:
    enum Kind { Primary, Tonal, Plain, Danger, Warm };
    explicit TextButton(const QString &text, Kind k = Tonal, const QString &icon = {}, QWidget *parent = nullptr);
    void setIconName(const QString &n) { m_icon = n; updateGeometry(); update(); }
    void setKind(Kind k) { m_kind = k; update(); }
    void setLeft(bool on) { m_left = on; update(); }
    void setHeightPx(int h) { m_h = h; updateGeometry(); }
    QSize sizeHint() const override;
    QSize minimumSizeHint() const override;
protected:
    void paintEvent(QPaintEvent *) override;
private:
    Kind m_kind;
    QString m_icon;
    int m_h = 46;
    bool m_left = false;
};

// Freiwillige Spende: öffnet die Ko-fi-Seite im Browser. Schaltet nichts frei, sonst verlangt der Microsoft Store seinen
// eigenen Kauf (Store-Regel 10.8.2).
TextButton *coffeeButton();

// Kachel mit Bild und Beschriftung, z. B. Papierarten, Formen, Einfügen
class Tile : public TouchButton {
    Q_OBJECT
public:
    using Art = std::function<void(QPainter &, const QRectF &, bool on)>;
    Tile(const QString &text, const QSize &size, Art art, QWidget *parent = nullptr);
    Tile(const QString &icon, const QString &text, const QSize &size, QWidget *parent = nullptr);
    void setBoxed(bool on) { m_boxed = on; update(); }
    void setShowText(bool on) { m_text = on; update(); }
    QSize sizeHint() const override { return m_size; }
protected:
    void paintEvent(QPaintEvent *) override;
private:
    QSize m_size;
    Art m_art;
    bool m_boxed = false, m_text = true;
};

// Gruppe von Kacheln, von denen genau eine gewählt ist
class TileGroup : public QObject {
    Q_OBJECT
public:
    using QObject::QObject;
    void add(TouchButton *b, int id);
    void select(int id);
    int value() const { return m_cur; }
signals:
    void picked(int id);
private:
    QVector<QPair<int, TouchButton *>> m_b;
    int m_cur = -1;
};

// ---------------------------------------------------------------- Auswahl und Werte

class Segments : public QWidget {
    Q_OBJECT
public:
    explicit Segments(const QStringList &names, int value = 0, QWidget *parent = nullptr);
    void setIcons(const QStringList &icons) { m_icons = icons; updateGeometry(); }
    void setValue(int i);
    int value() const { return m_v; }
    const QStringList &names() const { return m_names; }
    QRect segment(int i) const;
    QSize sizeHint() const override;
    QSize minimumSizeHint() const override;
signals:
    void changed(int i);                  // nur bei Bedienung
protected:
    void paintEvent(QPaintEvent *) override;
    void mousePressEvent(QMouseEvent *e) override;
private:
    QStringList m_names, m_icons;
    int m_v;
    double m_pos;
};

class SwitchRow : public TouchButton {
    Q_OBJECT
public:
    SwitchRow(const QString &text, const QString &sub, bool on, QWidget *parent = nullptr);
    QSize sizeHint() const override;
    int heightForWidth(int w) const override;
protected:
    void paintEvent(QPaintEvent *) override;
private:
    QString m_sub;
};

// Beschrifteter Schieberegler. Antippen springt sofort, die ganze Zeile ist Griff.
class ValueSlider : public QWidget {
    Q_OBJECT
public:
    enum Track { Plain, Wedge, Fade };
    ValueSlider(const QString &label, double min, double max, const QString &suffix, int decimals, bool exp, QWidget *parent = nullptr);
    void setValue(double v);
    void setRange(double min, double max);
    void setLabel(const QString &t) { m_label = t; update(); }
    void setTyped(double min, double max) { m_lo = min; m_hi = max; } // eingetippt darf es mehr sein, als der Regler zeigt
    QRect valueRect() const;              // die Zahl, antippen zum Eintippen
    void setTrack(Track t, const QColor &c = {}) { m_track = t; m_col = c; update(); }
    double value() const { return m_v; }
    QSize sizeHint() const override { return {260, 66}; }
    QSize minimumSizeHint() const override { return {160, 66}; }
    QPointF knob() const;
signals:
    void changed(double v);
    void started();  // angefasst bzw. losgelassen: dazwischen ein Undo-Schritt
    void finished();
protected:
    void paintEvent(QPaintEvent *) override;
    void mousePressEvent(QMouseEvent *e) override;
    void mouseMoveEvent(QMouseEvent *e) override;
    void mouseReleaseEvent(QMouseEvent *e) override;
private:
    double frac() const;
    void setFrac(double t);
    QRectF groove() const;
    QString m_label, m_suffix;
    double m_min, m_max, m_lo, m_hi, m_v = 0;
    int m_dec;
    bool m_exp, m_down = false, m_onValue = false;
    Track m_track = Plain;
    QColor m_col;
};

// Zahl mit − und +, Halten zählt weiter. Antippen der Zahl: eintippen
class Stepper : public QWidget {
    Q_OBJECT
public:
    Stepper(const QString &label, int min, int max, int value, const QString &suffix = {}, int step = 1, QWidget *parent = nullptr);
    int value() const { return m_v; }
    void setValue(int v);
    QRect valueRect() const;
    QSize sizeHint() const override { return {200, 48}; }
signals:
    void changed(int v);
protected:
    void paintEvent(QPaintEvent *) override;
    void resizeEvent(QResizeEvent *) override;
    void mousePressEvent(QMouseEvent *e) override;
    void mouseReleaseEvent(QMouseEvent *e) override;
private:
    void step(int v);
    int labelWidth() const;
    QString m_label, m_suffix;
    int m_min, m_max, m_v, m_step;
    bool m_onValue = false;
    IconButton *m_minus, *m_plus;
};

// Farbfeld mit Palette, zuletzt gemischten Farben und freier Wahl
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
    void mouseReleaseEvent(QMouseEvent *e) override;
private:
    QVector<QColor> all() const;
    QRect cell(int i) const;
    bool m_none;
    int m_press = -1;
    QColor m_cur;
};

QLabel *heading(const QString &t);
QLabel *dimLabel(const QString &t);
