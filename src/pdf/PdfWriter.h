#pragma once
// Schreibt einen Dokumentzustand als PDF. Läuft in Hintergrund-Threads.

#include "model/DocState.h"

#include <QSet>

struct WriteOptions {
    bool flattenAll = false;       // alles fest in den Seiteninhalt übernehmen (auch fremde Annotationen)
    QSet<quint64> flattenPages;    // nur eigene Objekte dieser Seiten (PageState::id) festschreiben
};

// Leeres Ergebnis bei Fehler
QByteArray writePdf(const DocState &state, const WriteOptions &opt = {}, QString *error = nullptr);
