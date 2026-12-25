#pragma once
// Inhaltsverzeichnis eines Dokuments, das mit einer gedruckten PDF anfängt. Bringt sie selbst eines mit, gilt das,
// sonst entsteht es aus den Überschriften. Reine Notizen und eingescannte Bilder haben keines.

#include "PdfSource.h"

struct TocEntry {
    QString title;
    int level = 0;
    int page = 0;  // Seite im Dokument
    double y = 0;
};

namespace toc {
bool startsWithPdf(const DocState &st);
bool hasOutline(const DocState &st);                             // die PDF bringt ihr Verzeichnis mit
// Mitgebrachte Verzeichnisse, auch die eingefügter PDFs. added: nur diese, für den PdfWriter
QVector<TocEntry> outline(const DocState &st, bool added = false);
// Aus den Überschriften; liest alle PDF-Seiten und gehört in einen Hintergrund-Thread
QVector<TocEntry> headings(const DocState &st, const std::function<bool()> &stop = {});
QVector<TocEntry> findHeadings(const QVector<std::shared_ptr<const LinePage>> &pages);
}

QString markName(const PageState &p, int index); // Name eines Lesezeichens
