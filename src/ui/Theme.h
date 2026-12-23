#pragma once
// Farben, Stylesheet und Symbole (als SVG im Programm, passen sich dem Farbschema an).

#include "model/Item.h"

#include <QIcon>
#include <QString>

namespace theme {

struct Colors {
    QColor bar, barBorder, panel, text, dim, hover, pressed, checked, accent, field, canvas;
};

bool dark();
void setDark(bool on);       // setzt auch das Stylesheet der Anwendung
const Colors &colors();
QString styleSheet();

QIcon icon(const QString &name);
QIcon icon(const QString &name, const QColor &color);
QPixmap pixmap(const QString &name, int size, const QColor &color, double dpr);
QIcon shapeIcon(ShapeKind k);

} // namespace theme
