#pragma once
// Farben, Schrift, Schatten und Symbole. Alles wird beim Zeichnen gelesen, damit Umschalten sofort wirkt.

#include "model/Item.h"

#include <QFont>
#include <QPixmap>
#include <QString>

class QPainter;
class QWidget;

namespace theme {

struct Colors {
    QColor bar;      // Kopfzeile, Seitenleiste
    QColor canvas;   // Hintergrund hinter dem Papier
    QColor panel;    // schwebende Flächen
    QColor field;    // Eingabefelder, Mulden
    QColor border, text, dim, pressed;
    QColor accent, soft, onAccent, danger;
};

bool dark();
void setDark(bool on);
const Colors &colors();
struct Accent {
    const char *name; // deutsch, anzeigen über lang::t
    QColor light, dark;
};
const QVector<Accent> &accents();
int accent();
void setAccent(int i);
void load();                         // gemerkte Einstellungen anwenden

QFont font(int px, int weight = 500);
QColor mix(const QColor &a, const QColor &b, double t);

QPixmap pixmap(const QString &name, int size, const QColor &color, double dpr);
void icon(QPainter &p, const QString &name, const QPointF &center, int size, const QColor &color);
bool hasIcon(const QString &name);
void shape(QPainter &p, ShapeKind k, const QRectF &r, const QColor &color);

// Weicher Schatten unter einem abgerundeten Rechteck; Stufe 1 (flach) bis 3 (hoch)
void shadow(QPainter &p, const QRectF &box, double radius, int level);
int shadowMargin(int level);

// Kurze Bewegung beim Öffnen; in Tests und auf Wunsch aus
bool animated();
void appear(QWidget *w, const QPoint &from);

} // namespace theme
