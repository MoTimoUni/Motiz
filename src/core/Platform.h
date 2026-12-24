#pragma once
// Alles, was sich zwischen Linux und Windows unterscheidet und keine Oberfläche braucht.

#include <QString>

namespace sys {
QString home();                                            // Persönlicher Ordner; NB_HOME ersetzt ihn (für Tests)
bool replaceFile(const QString &from, const QString &to);  // Umbenennen, das ein vorhandenes Ziel in einem Schritt ersetzt
bool under(const QString &path, const QString &dir);       // Liegt path in dir (oder tiefer)?
QString safeName(const QString &typed);                    // Eingetippter Name -> erlaubter Dateiname
QString rclone();                                          // Mitgeliefertes rclone, sonst das installierte
QString rcloneMissing();                                   // Hinweis, wenn es fehlt
void loadFonts();                                          // Mitgelieferte Schriften (Ordner fonts neben dem Programm)
}
