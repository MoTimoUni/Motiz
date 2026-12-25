#pragma once
// Alle Objekte, die man auf eine Seite legen kann.
// Items sind nach finalize() unveränderlich und werden per shared_ptr geteilt. Dadurch
// kosten Undo-Schnappschüsse fast nichts, und Hintergrund-Threads dürfen sie ohne Sperre lesen.
// Koordinaten: PDF-Punkte, Ursprung oben links auf der ursprünglichen Seite, y nach unten.

#include <QByteArray>
#include <QCborMap>
#include <QColor>
#include <QImage>
#include <QPainterPath>
#include <QRectF>
#include <QString>
#include <QStringList>
#include <QTransform>
#include <QVector>
#include <memory>

class QPainter;
class PdfSource;

struct StrokePoint {
    float x = 0, y = 0, p = 0.5f;
    QPointF pos() const { return {x, y}; }
    bool operator==(const StrokePoint &) const = default;
};

enum class ItemType : quint8 { Stroke, Shape, Table, Text, Image, PdfClip, TextMark };
enum class PenKind : quint8 { Ballpoint, Fountain, Calligraphy, Brush, Pencil, Highlighter, Count };
enum class LineDash : quint8 { Solid, Dashed, Dotted, DashDot, Count };
enum class TextAlign : quint8 { Auto, Left, Center, Right }; // Auto: in Formen mittig, sonst links
enum class MarkKind : quint8 { Highlight, Underline, StrikeOut, Squiggly };
enum class ShapeKind : quint8 {
    Line, Arrow, DoubleArrow, Rect, RoundRect, Ellipse, Triangle, RightTriangle, Diamond,
    Parallelogram, Trapezoid, Pentagon, Hexagon, Octagon, Star, Cross, BlockArrow, Bubble,
    Cloud, Cylinder, Brace, Axes, Count
};

QString penKindName(PenKind k);
QString shapeKindName(ShapeKind k);
QString lineDashName(LineDash d);
inline bool isLineShape(ShapeKind k) { return k <= ShapeKind::DoubleArrow; }

// Ein einzelner Zeichenbefehl.
struct DrawOp {
    enum Kind : quint8 { Fill, Stroke, Image } kind = Fill;
    QPainterPath path;
    QColor color = Qt::black;
    double width = 1;
    Qt::PenCapStyle cap = Qt::RoundCap;
    QVector<double> dash;      // absolute Längen in Punkten
    bool grain = false;        // Bleistift-Körnung
    QImage image;              // Kind::Image
    QTransform imageXf;        // Einheitsquadrat -> Seite; bei Körnung deren Lage und Größe
    QRectF src{0, 0, 1, 1};    // gezeigter Teil des Bildes, Anteile
};
using DrawOps = QVector<DrawOp>;

struct Item;
using ItemPtr = std::shared_ptr<const Item>;
using ItemList = QVector<ItemPtr>;

struct Item {
    ItemType type = ItemType::Stroke;
    quint64 id = 0;

    // Gemeinsamer Stil
    QColor color = Qt::black;
    QColor fill = QColor(0, 0, 0, 0);
    double width = 1.5;
    double opacity = 1;
    LineDash dash = LineDash::Solid;

    // Strich (bei Linien-Formen: genau zwei Punkte)
    PenKind pen = PenKind::Ballpoint;
    QVector<StrokePoint> pts;
    double nibAngle = 40;      // Grad, Kalligrafie

    // Kasten-Objekte: ungedrehtes Rechteck + Drehung um die Mitte
    ShapeKind shape = ShapeKind::Rect;
    QRectF rect;
    double angle = 0;

    // Tabelle
    QVector<double> cols, rows; // Anteile, Summe jeweils 1
    QStringList cells;          // zeilenweise
    bool headerRow = true;

    // Text (auch in geschlossenen Formen, dort mittig)
    QString text;
    QString family = QStringLiteral("Sans");
    double fontSize = 14;
    bool bold = false, italic = false;
    TextAlign align = TextAlign::Auto;
    bool textTop = false;       // in Formen oben statt in der Mitte
    QColor textColor;           // ungültig: wie color

    // Bild
    QByteArray imageData;       // Original (JPEG/PNG)
    QImage image;
    QRectF crop{0, 0, 1, 1};    // sichtbarer Teil, Anteile. Das Bild selbst bleibt ganz.

    // Ausschnitt oder Seite aus einer PDF, bleibt vektorscharf
    std::shared_ptr<PdfSource> clipSrc;
    int clipPage = 0;
    QRectF clipRect;

    // Textmarkierung auf PDF-Text
    MarkKind mark = MarkKind::Highlight;
    QVector<QRectF> quads;

    // Abgeleitet, von finalize() gesetzt
    DrawOps ops;
    QRectF bounds;
    bool fixed = false;         // Infinity: ragt so weit über die Ansicht hinaus, dass man es hier nicht anfassen kann

    bool isBox() const {
        return type == ItemType::Table || type == ItemType::Text || type == ItemType::Image ||
               type == ItemType::PdfClip || (type == ItemType::Shape && !isLineShape(shape));
    }
    bool multiply() const {
        return (type == ItemType::Stroke && pen == PenKind::Highlighter) ||
               (type == ItemType::TextMark && mark == MarkKind::Highlight);
    }
    QColor ink() const { return textColor.isValid() ? textColor : color; } // Farbe des Texts
    TextAlign aligned() const { return align != TextAlign::Auto ? align : type == ItemType::Shape ? TextAlign::Center : TextAlign::Left; }
    QTransform boxTransform() const;      // lokales Rechteck -> Seite (Drehung)
    QPolygonF outlinePolygon() const;     // gedrehtes Rechteck bzw. Bounds

    bool hit(const QPointF &p, double radius) const;
    double insideFraction(const QPainterPath &lasso) const;

    QCborMap toCbor() const;              // ohne Bild- und PDF-Daten
    static bool fromCbor(const QCborMap &m, Item &out);
};

quint64 newItemId();
ItemPtr finalize(Item item);
ItemPtr transformed(const Item &item, const QTransform &t);

// Größenänderung eines einzelnen Kasten-Objekts in seinen eigenen Achsen.
ItemPtr withRect(const Item &item, const QRectF &rect);

void paintOps(QPainter &p, const DrawOps &ops, double opacity, bool multiply);
void paintItem(QPainter &p, const Item &item);

// --- Striche ------------------------------------------------------------
// Halbe Strichbreite für einen Stift bei gegebenem Druck.
double strokeRadius(PenKind pen, double width, double pressure);
// Reduziert Rohpunkte auf Stützpunkte, deren Kurve höchstens tol Punkte abweicht.
// Nimmt Zittern und Pixeltreppen aus einem Strich. sigma: Reichweite in Seitenpunkten, 0 = aus.
// Enden und Ecken bleiben genau stehen, kleine Bögen schrumpfen nicht.
QVector<StrokePoint> smoothStroke(const QVector<StrokePoint> &raw, double sigma);
QVector<StrokePoint> fitStroke(const QVector<StrokePoint> &raw, double tol = 0.08);
// Tastet die geglättete Kurve dicht ab.
QVector<StrokePoint> sampleStroke(const QVector<StrokePoint> &keys, double step);
// Entfernt alles im Umkreis; gibt die übrigen Teilstriche zurück. changed=false, wenn nichts getroffen.
QVector<ItemPtr> eraseFromStroke(const Item &stroke, const QPointF &a, const QPointF &b, double radius, bool &changed);
// Dasselbe für jede Vergrößerung: Was stehen bleibt, behält seine Punkte und damit genau seinen Verlauf.
// Die Teile sind noch nicht fertiggestellt (finalize).
QVector<Item> cutStroke(const Item &stroke, const QPointF &a, const QPointF &b, double radius, bool &changed);
// Bereich einer Kalligrafie-Feder zwischen zwei Punkten.
QPolygonF nibHull(const QPointF &a, double wa, const QPointF &b, double wb, double angleDeg);

// Erkennt eine freihändig gezeichnete Form; nullptr, wenn nichts passt.
ItemPtr recognizeShape(const Item &stroke);

// Tabellen-Hilfen
int tableCellAt(const Item &table, const QPointF &p);
QRectF tableCellRect(const Item &table, int cell); // lokale (ungedrehte) Koordinaten
bool holdsText(const Item &it);              // geschlossene Form, in die man schreiben kann
QRectF shapeTextRect(const Item &shape);     // Platz für den Text, lokale (ungedrehte) Koordinaten
double shapeFontSize(const Item &shape);     // Schriftgröße, mit der der Text hineinpasst, höchstens fontSize
constexpr double kLeastShapeFont = 6;        // kleiner schrumpft Text beim Schreiben nicht, dann wächst die Form
ItemPtr withShapeText(Item shape, const QString &text);
// Gewünschte Schriftgröße: Was nicht mehr hineinpasst, macht den Kasten größer, höchstens maxWidth breit (0 = beliebig)
ItemPtr withTextSize(Item it, double size, double maxWidth = 0);
double nextTextSize(double now, int dir);    // nächste übliche Größe, dir > 0 größer
ItemPtr withRowsFitted(Item table);          // Zeilen so hoch, dass ihr Text hineinpasst
double textHeight(const QString &text, const QString &family, double size, bool bold, bool italic, double width);

const QImage &grainTile(); // Alpha8-Kachel für den Bleistift, wiederholbar
constexpr double kGrainScale = 0.35; // Punkte pro Pixel der Kachel
