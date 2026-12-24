#pragma once
// Oberfläche auf Deutsch oder Englisch. Der Programmtext ist deutsch, die englischen Texte stehen in English.inc.

#include <QString>

class QTime;

namespace lang {
QString chosen();                       // Einstellung: leer (wie das System), "de" oder "en"
void choose(const QString &language);   // gilt nach dem nächsten Start
void start();                           // Sprache laden, vor dem ersten Fenster
void use(bool english);                 // sofort umstellen (start und Tests)
bool english();
// Für Texte außerhalb von Fenstern, sonst tr()
QString t(const char *german, const char *context = "nb");
QString time(const QTime &t);
}
