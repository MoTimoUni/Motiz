#pragma once
// Papiervorlagen (liniert, kariert, ...). Wie bei Items entsteht eine Liste von Zeichenbefehlen,
// die Bildschirm und PDF gleichermaßen verwenden.

#include "Item.h"

struct Template {
    enum Kind : quint8 { Blank, Lined, LinedMargin, Grid, Dots, Isometric, Millimeter, Music, Cornell, Count };
    Kind kind = Blank;
    double spacing = 0;                    // Punkte; 0 = Standard der Vorlage
    QColor line = QColor(0xB9, 0xC6, 0xD6);
    QColor paper = Qt::white;

    bool operator==(const Template &) const = default;
    double effectiveSpacing() const;

    // Ops für rect; das Raster richtet sich an origin aus.
    DrawOps ops(const QRectF &rect) const;

    QByteArray toJson() const;
    static Template fromJson(const QByteArray &j);
    static QString name(Kind k);
    static double defaultSpacing(Kind k);
};

struct PaperSize {
    const char *name;
    double wMm, hMm;
};
const QVector<PaperSize> &paperSizes();

constexpr double kMm = 72.0 / 25.4;
