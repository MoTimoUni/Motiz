#pragma once
// Bringt Objekte der endlosen Fläche in die Koordinaten der Ansicht.

#include "World.h"
#include "model/DocState.h"

namespace inf {

constexpr double kHalf = 32768;     // halbe Kantenlänge der Seite, die um die Ansicht herum ausgerechnet wird
constexpr double kSpeck = 0.5;      // Punkte; darunter genügt ein Farbtupfer
constexpr double kDust = 0.012;     // und darunter ist auch der nicht mehr zu sehen
constexpr double kSketch = 7;       // bis hierhin genügt von einem Strich der grobe Verlauf
constexpr double kCut = 8192;       // ab hier wird nur noch der Teil gezeichnet, der in die Seite ragt
constexpr double kFixed = 4e6;      // ab hier lässt sich ein Objekt nicht mehr anfassen, dafür erst herauszoomen

struct Shown {
    ItemList items;
    QVector<Endless::Speck> specks; // before zählt innerhalb dieses Päckchens
};

// Sieht man das Objekt in einer Seite von -half bis +half? Ergebnis leer: nein, oder nur als Tupfer (dann steht er in speck)
ItemPtr show(const Thing &t, const Sight &s, double half, Endless::Speck *speck);
// auch sehr kleine Objekte als richtiges Objekt, damit man sie auswählen und verschieben kann
ItemPtr asItem(const Thing &t, const Sight &s);
// known: schon ausgerechnete Objekte; sie erscheinen auf jeden Fall als Objekt, auch winzige
// hold: diese ebenso, soweit sie in der Seite liegen
Shown show(const Chunk &c, const Frame &window, double half, const QHash<quint64, ItemPtr> &known = {}, const QSet<quint64> &hold = {});
Shown show(const World &w, const Frame &window, double half);
void paint(QPainter &p, const Shown &s);

// Alles auf einem Blatt: für die PDF-Seite, die andere Programme und die Startseite zeigen. Mitte des Blatts = Ursprung
struct Overview {
    QSizeF size;
    Frame frame;
    Shown shown;
    bool heavy = false;             // so viel, dass ein Bild besser ist als einzelne Linien
};
Overview overview(const World &w);
PagePtr overviewPage(const World &w); // dasselbe als gewöhnliche Seite, zum Drucken und als Bild

} // namespace inf
