#pragma once
// Unveränderlicher Zustand eines Dokuments. Undo/Redo tauscht einfach den ganzen Zustand aus;
// unveränderte Seiten und Objekte werden dabei geteilt.

#include "Item.h"
#include "Template.h"

class PdfSource;

// Zusätzlicher Schreibplatz rund um die ursprüngliche Seite (in Punkten).
struct Extension {
    double l = 0, t = 0, r = 0, b = 0;
    Template tpl;
    bool any() const { return l > 0 || t > 0 || r > 0 || b > 0; }
    bool operator==(const Extension &) const = default;
};

// Zusätze einer Seite, die einen Ausschnitt der endlosen Fläche zeigt
struct Endless {
    struct Box {
        float l, t, r, b;
    };
    struct Speck {                     // Objekt, von dem nur noch ein Tupfer zu sehen ist
        float x, y, w, h;
        QRgb color;
        int before;                    // liegt unter items[before]
    };
    QVector<Box> boxes;                // Umrisse von items in derselben Reihenfolge, zum schnellen Aussortieren
    QVector<Speck> specks;
    QPointF knot;                      // ein Punkt des Rasters
    double step = 0;                   // Abstand auf der gröbsten Stufe, jede weitere halbiert ihn
};

struct PageState {
    quint64 id = 0;                    // eindeutig pro Seite innerhalb der Sitzung

    std::shared_ptr<PdfSource> src;    // Herkunft; null = neue Seite
    int srcPage = -1;
    int rot = 0;                       // zusätzliche Drehung (0/90/180/270)
    bool blank = false;                // Inhalt kommt aus tpl statt aus src
    Template tpl;

    QSizeF size;                       // Größe ohne Erweiterung
    Extension ext;
    ItemList items;

    std::shared_ptr<const Endless> endless; // nur auf der endlosen Fläche (src/infinity)

    bool marked = false;               // Lesezeichen
    QString mark;                      // sein Name; leer = „Seite 5“

    // Gesamte sichtbare Fläche; (0,0) ist die Ecke der ursprünglichen Seite
    QRectF rect() const { return {-ext.l, -ext.t, size.width() + ext.l + ext.r, size.height() + ext.t + ext.b}; }
    QRectF baseRect() const { return {QPointF(0, 0), size}; }
};
using PagePtr = std::shared_ptr<const PageState>;

namespace inf {
struct World;
struct Frame;
}

struct DocState {
    QVector<PagePtr> pages;
    std::shared_ptr<const inf::World> world; // endlose Fläche: dann gibt es genau eine Seite, sie zeigt die Umgebung der Ansicht
    std::shared_ptr<const inf::Frame> view;  // zuletzt betrachtete Stelle
    std::shared_ptr<PdfSource> primary; // die geöffnete Datei (Lesezeichen, Metadaten, Links)
};

quint64 newPageId();
// Zeichenbefehle für den Hintergrund (Vorlage und Erweiterungsfläche), ohne PDF-Inhalt.
DrawOps backgroundOps(const PageState &p);
// Rechtecke der Erweiterungsfläche, überlappungsfrei
QVector<QRectF> extensionRects(const PageState &p);
