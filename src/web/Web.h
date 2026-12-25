#pragma once
// Nur in der Webversion: alles, was der Browser anders macht als ein Betriebssystem. Läuft im Hauptthread.
//
// Dateien liegen in einem kleinen Dateisystem, das der Browser zwischen zwei Besuchen behält (IndexedDB).
// Eine vom Gerät geöffnete PDF kommt als Kopie dort hinein. Erlaubt es der Browser (Chrome, Edge), schreibt
// Motiz jede Änderung auch in die Datei auf dem Gerät zurück.

#include <QByteArray>
#include <QString>
#include <functional>

namespace web {
enum Kind { Pdf, Image };
void pick(Kind k, const std::function<void(const QString &path)> &done); // Dateiauswahl des Browsers, ohne Auswahl kein Aufruf
QString adopt(const QString &path);                                      // Datei in den Notizordner holen
QString linkedName(const QString &path);                                 // Datei auf dem Gerät, die mitgeschrieben wird; sonst leer
void moved(const QString &from, const QString &to);                         // umbenannt: die Verbindung zum Gerät bleibt
void stored(const QString &path);                                        // gespeichert: auch auf dem Gerät
void download(const QString &name, const QByteArray &bytes, const char *mime);
void show(const QByteArray &pdf);                                        // in einem neuen Tab, dort kann man drucken
bool confirm(const QString &text);
bool isFullscreen();
void setFullscreen(bool on);
struct Page {
    std::function<void()> hidden;            // Tab verdeckt oder gleich zu
    std::function<bool()> unsaved;           // fragt der Browser beim Schließen nach?
    std::function<void()> fullscreenChanged; // auch mit Esc
    std::function<void(const QString &)> writeFailed;
};
void watch(const Page &p);
}
