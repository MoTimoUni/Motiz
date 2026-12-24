#pragma once
// Mehrere Folien auf ein Blatt setzen, mit Platz zum Mitschreiben daneben oder darunter.

#include "model/DocState.h"

// Lage der Folien auf dem Blatt, von oben nach unten: zwei groß mit Zeilen darunter, ab drei links mit Platz rechts
QVector<QRectF> handoutSpots(const QSizeF &sheet, const QVector<QSizeF> &slides, int perSheet);

// Neue PDF, deren Seiten je perSheet Folien zeigen. paper gibt Größe und Papier vor (immer hochkant).
// nullptr bei Fehler
std::shared_ptr<PdfSource> makeHandout(const std::shared_ptr<PdfSource> &src, const QVector<int> &pages, int perSheet,
                                       const PageState &paper, QString *error = nullptr);
