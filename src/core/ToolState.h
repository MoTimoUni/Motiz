#pragma once
// Aktuelles Werkzeug und alle Stifteinstellungen. Wird in den Einstellungen gemerkt.

#include "model/Item.h"
#include "model/Template.h"

#include <QObject>

enum class Tool : quint8 { Pen, Eraser, Select, Hand, Shape, Text, TextMark, Snip, Count };

struct PenPreset {
    PenKind kind = PenKind::Ballpoint;
    QColor color = Qt::black;
    double width = 1.4;
    double opacity = 1;
    LineDash dash = LineDash::Solid;
    double nibAngle = 40;
    bool operator==(const PenPreset &) const = default;
};

struct NewPageSettings {
    int paper = 0;              // Index in paperSizes(), -1 = eigene Größe, -2 = wie aktuelle Seite
    QSizeF customMm{210, 297};
    bool landscape = false;
    Template tpl;
    QSizeF sizePt() const;      // für paper >= -1
};

class ToolState : public QObject {
    Q_OBJECT
public:
    explicit ToolState(QObject *parent = nullptr);

    Tool tool() const { return m_tool; }
    void setTool(Tool t);
    Tool previousTool() const { return m_previous; }

    // Stifte
    const QVector<PenPreset> &pens() const { return m_pens; }
    int penIndex() const { return m_pen; }
    const PenPreset &pen() const { return m_pens[m_pen]; }
    void selectPen(int i);           // wählt auch das Stift-Werkzeug
    void updatePen(int i, const PenPreset &p);
    void addPen(const PenPreset &p);
    void removePen(int i);
    void movePen(int from, int to);

    // Radierer
    bool eraseWhole = false;         // ganze Striche statt genau
    double eraserSize = 18;          // Durchmesser in Bildschirm-Punkten

    // Auswahl
    bool selectRect = false;         // Rechteck statt Lasso

    // Formen
    ShapeKind shape = ShapeKind::Rect;
    QColor shapeColor = QColor(0x1F, 0x3A, 0x5F);
    QColor shapeFill = QColor(0, 0, 0, 0);
    double shapeWidth = 1.5;
    LineDash shapeDash = LineDash::Solid;

    // Text
    QColor textColor = Qt::black;
    double textSize = 14;
    QString textFamily = QStringLiteral("Sans");
    bool textBold = false, textItalic = false;

    // Textmarkierung
    MarkKind markKind = MarkKind::Highlight;
    QColor markColor = QColor(0xFF, 0xE0, 0x3B);
    bool markCopyOnly = false;

    // Verhalten
    double smoothing = 0.4;          // 0..0.9
    double pressureGamma = 1.0;      // <1 leichter, >1 fester aufdrücken
    bool fingerDraws = false;
    bool twoFingerPan = false;       // ein einzelner Finger (oder Handballen) bewegt das Papier nicht
    bool holdToShape = true;
    bool snap = true;                // Kästen rasten beim Schieben an Kanten und Mitten ein
    Tool barrelTool = Tool::Eraser;  // Werkzeug, solange die Stifttaste gedrückt ist
    NewPageSettings newPage;

    void changed() { emit stateChanged(); save(); }  // nach direktem Setzen der Felder
    double mapPressure(double p) const;

signals:
    void stateChanged();
    void toolChanged();

private:
    void load();
    void save();
    Tool m_tool = Tool::Pen, m_previous = Tool::Pen;
    QVector<PenPreset> m_pens;
    int m_pen = 0;
};
