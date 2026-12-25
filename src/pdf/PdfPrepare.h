#pragma once
// Bringt ein frisch geöffnetes Dokument in die Form, mit der Motiz arbeitet:
//  - von uns verbreiterte Seiten werden auf die ursprüngliche Seite zurückgesetzt
//  - Annotationen, die wir bearbeiten können, werden zu Items und aus der Seite entfernt
//  - Lesezeichen stehen an ihrer Seite; der Eintrag im Verzeichnis, den andere Programme anzeigen, kommt weg
// Beim Schreiben wird dieselbe Datei noch einmal geöffnet und mit preparePdfLike genau so
// behandelt wie beim Lesen. Was der Leser nicht verstanden hat, bleibt dadurch unangetastet.

#include "Fz.h"
#include "PdfSource.h"

void preparePdf(fz_context *ctx, pdf_document *doc, QVector<PdfPageInfo> &out);
void preparePdfLike(fz_context *ctx, pdf_document *doc, const PdfSource &src);
