#pragma once
// Nur in der Webversion: alles, was der Browser anders macht als ein Betriebssystem. Läuft im Hauptthread.
//
// Dateien liegen in einem kleinen Dateisystem, das der Browser zwischen zwei Besuchen behält (IndexedDB).
// Eine vom Gerät geöffnete PDF kommt als Kopie dort hinein. Erlaubt es der Browser (Chrome, Edge), schreibt
// Motiz jede Änderung auch in die Datei auf dem Gerät zurück.

#include <QByteArray>
#include <QColor>
#include <QString>
#include <functional>

namespace web {
enum Kind { Pdf, Image };
void pick(Kind k, const std::function<void(const QString &path)> &done); // Dateiauswahl des Browsers, ohne Auswahl kein Aufruf
QString adopt(const QString &path);                                      // Datei in den Notizordner holen
// Datei auf dem Gerät, die mitgeschrieben wird; sonst leer. waiting: nach dem Neuladen muss der Browser erst wieder fragen
QString linkedName(const QString &path, bool waiting = false);
void relink(const QString &path);                                        // danach kommt linksReady
void moved(const QString &from, const QString &to);                         // umbenannt: die Verbindung zum Gerät bleibt
void stored(const QString &path);                                        // gespeichert: auch auf dem Gerät
// Etwas auf dem Gerät speichern. Kann der Browser fragen, wohin (Chrome, Edge), kommt erst sein Fenster dafür, danach ready
// mit einer Nummer für den Ort. Sonst gleich mit 0: Dann landet es bei den Downloads. Abgebrochen: kein Aufruf.
bool canAskWhere();
void askWhere(const QString &name, const char *mime, bool folder, const std::function<void(int place, const QString &name)> &ready);
void put(int place, const QString &name, const QByteArray &bytes, const char *mime, const std::function<void(bool ok)> &done);
void follow(int place, const QString &path);                             // ab jetzt jede Änderung an path auch dorthin schreiben
void show(const QByteArray &pdf);                                        // in einem neuen Tab, dort kann man drucken
bool confirm(const QString &text);
// Pipette des Browsers, auch außerhalb seines Fensters. false: hat er nicht. Ungültige Farbe: abgebrochen
bool pickColor(const std::function<void(const QColor &c, bool failed)> &done);
void ownKeyboard(bool on);                                               // dann bleibt die Tastatur des Geräts unten
bool isFullscreen();
void setFullscreen(bool on);
struct Page {
    std::function<void()> hidden;            // Tab verdeckt oder gleich zu
    std::function<bool()> unsaved;           // fragt der Browser beim Schließen nach?
    std::function<void()> fullscreenChanged; // auch mit Esc
    std::function<void(const QString &name, bool changed)> writeFailed; // changed: von einem anderen Programm geändert
    std::function<void()> storeFailed;       // der Browser nimmt nichts mehr an, meist fehlt der Platz
    std::function<void()> linksReady;
};
void watch(const Page &p);
}
