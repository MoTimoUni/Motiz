#pragma once
// Alles, was auf einer endlosen Fläche liegt. Jedes Objekt behält die Größe, in der es gezeichnet wurde (ein Strich ist
// auf seinem Blatt immer etwa 1,4 Punkte breit), und ein Bezugssystem sagt, wo und wie groß dieses Blatt in der Welt liegt.
// Dadurch gibt es keine Grenze: weder für die Ausdehnung noch für die Genauigkeit.
// Unveränderlich wie DocState: Änderungen ergeben eine neue Welt, die alles Übrige mit der alten teilt.

#include "Big.h"
#include "model/Item.h"
#include "model/Template.h"

#include <QHash>
#include <QMutex>
#include <QSet>
#include <memory>

namespace inf {

// Welt = (x, y) + lokal * unit * 2^exp
struct Frame {
    Big x, y;
    double unit = 1; // in [1, 2)
    int exp = 0;
    bool operator==(const Frame &) const = default;

    Frame scaled(double by) const;                    // gleicher Ursprung, anderer Maßstab
    Frame at(const QPointF &local) const;             // Ursprung an diese Stelle
    void trim();                                      // unnötig feine Stellen weg, sonst wachsen die Zahlen mit jedem Schritt
};
using FramePtr = std::shared_ptr<const Frame>;

// Umrechnung von einem Bezugssystem in ein anderes: dort = at + lokal * k
struct Sight {
    double k = 1;
    QPointF at;
    QPointF zero, rest;                               // Ursprung des anderen Systems, lokal gemessen, auf rund 100 Bit genau
    QPointF map(const QPointF &p) const { return ((p - zero) - rest) * k; } // genau, auch bei sehr starker Vergrößerung
    QRectF map(const QRectF &r) const { return {map(r.topLeft()), r.size() * k}; }
    QTransform transform() const { return QTransform(k, 0, 0, k, at.x(), at.y()); }
};
Sight sight(const Frame &from, const Frame &to);

struct Thing {
    ItemPtr item;                                     // in den Koordinaten von frame
    FramePtr frame;
    quint64 id = 0;                                   // item->id
    QRgb tint = 0;                                    // mittlere Farbe und Deckung, für die Ansicht aus großer Ferne
    double size() const { return std::max(item->bounds.width(), item->bounds.height()); }
};
Thing thing(const ItemPtr &item, const FramePtr &frame); // rundet die Punkte so, wie sie gespeichert werden
QVector<StrokePoint> settled(QVector<StrokePoint> pts, int fine = 7); // auf Vielfache von 2^-fine

// Einige hundert Objekte, die beim Zeichnen aufeinander folgten. Ein neuer Strich ersetzt nur das letzte Päckchen.
struct Chunk {
    QVector<Thing> things;
    // Zusammengefasst, in den Koordinaten des ersten Objekts
    QRectF box;
    double ink = 0;                                   // gedeckte Fläche
    QRgb tint = 0;

    mutable QMutex lock;                              // für stored
    mutable QByteArray stored;                        // schon gepackt fürs Speichern
};
using ChunkPtr = std::shared_ptr<const Chunk>;

struct Place {                                         // gemerkte Stelle
    QString name;
    Frame at;
    bool operator==(const Place &) const = default;
};

struct World {
    QVector<ChunkPtr> chunks;                         // unten zuerst
    Template paper;
    QVector<Place> places;
    qint64 created = 0;                               // Sekunden seit 1970

    qsizetype count() const;
    bool isEmpty() const { return chunks.isEmpty(); }

    World appended(const QVector<Thing> &things) const;
    // replace: was an die Stelle eines Objekts tritt (nichts = gelöscht); before: neue Objekte direkt unter einem anderen
    World edited(const QHash<quint64, QVector<Thing>> &replace, const QHash<quint64, QVector<Thing>> &before = {},
                 QVector<ChunkPtr> *touched = nullptr) const;
    World raised(const QSet<quint64> &ids, bool front) const;
    QHash<quint64, Thing> find(const QSet<quint64> &ids) const;

    // Ausdehnung von allem, in einem passenden Bezugssystem. false: Es gibt nichts
    bool extent(Frame &frame, QRectF &box) const;
};
using WorldPtr = std::shared_ptr<const World>;

// ---- Speichern (File.cpp)
struct Stored {
    QByteArray head;                                  // Papier, Ansicht
    QVector<QByteArray> chunks;                       // pack(): schon mit zlib gepackt; unpack() erwartet sie ausgepackt
    QHash<QByteArray, QByteArray> blobs;              // Bilder, nach Inhalt benannt
};
Stored pack(const World &w, const Frame &view);
WorldPtr unpack(const Stored &s, Frame &view);        // nullptr: nicht lesbar

} // namespace inf
