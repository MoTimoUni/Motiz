#pragma once
// Das Verzeichnis (/Outlines) einer PDF, wie es andere Programme als „Lesezeichen“ anzeigen.

#include "Fz.h"

#include <QVector>

struct OutlineNode {
    QString title;
    int level = 0;
    pdf_obj *page = nullptr;  // geliehen; null = Überschrift ohne Ziel
    double y = 0;             // Oberkante in PDF-Koordinaten
    bool wholePage = true;    // Ziel ist die Seite, nicht die Stelle y
};

// Entfernt den Eintrag mit unseren Lesezeichen wieder
void dropMarks(fz_context *ctx, pdf_document *doc);
// Lesezeichen als eigener, aufgeklappter Eintrag ganz oben
void writeMarks(fz_context *ctx, pdf_document *doc, const QString &title, const QVector<OutlineNode> &marks);
// Einträge hinten anhängen
void appendOutline(fz_context *ctx, pdf_document *doc, const QVector<OutlineNode> &nodes);
