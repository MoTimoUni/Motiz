#pragma once
// Alles, was sich zwischen Linux und Windows unterscheidet und keine Oberfläche braucht.

#include <QStandardPaths>
#include <QString>

namespace sys {
QString home();                                            // Persönlicher Ordner; NB_HOME ersetzt ihn (für Tests)
bool apart();                                              // NB_HOME gesetzt: außerhalb davon nichts finden, auch keine Laufwerke
QString folder(QStandardPaths::StandardLocation l);        // Dokumente, Downloads …; mit NB_HOME nur darin
bool replaceFile(const QString &from, const QString &to);  // Umbenennen, das ein vorhandenes Ziel in einem Schritt ersetzt
bool under(const QString &path, const QString &dir);       // Liegt path in dir (oder tiefer)?
QString safeName(const QString &typed);                    // Eingetippter Name -> erlaubter Dateiname
QString rclone();                                          // Mitgeliefertes rclone, sonst das installierte
QString rcloneMissing();                                   // Hinweis, wenn es fehlt
void loadFonts();                                          // Mitgelieferte Schriften (Ordner fonts neben dem Programm)
}
