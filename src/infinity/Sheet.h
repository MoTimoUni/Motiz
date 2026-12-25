#pragma once
// Verbindet die endlose Fläche mit der gewöhnlichen Zeichenfläche: Die Umgebung der Ansicht erscheint als große Seite,
// auf der alle Werkzeuge wie gewohnt arbeiten, und was sich dort ändert, wandert zurück in die Welt.

#include "Show.h"

#include <functional>

namespace inf {

// Was nicht mehr gebraucht wird, räumt ein anderer Faden weg: Zehntausende Objekte freizugeben dauert spürbar
void discard(std::shared_ptr<const void> old);

class Sheet {
public:
    explicit Sheet(const Frame &at) { moveTo(at); }
    ~Sheet() { forget(); }

    const FramePtr &frame() const { return m_frame; }
    void moveTo(const Frame &f);                      // andere Umgebung; die Seite bekommt eine neue Nummer
    PagePtr page(const World &w);
    // Eine Umgebung schon im Hintergrund ausrechnen, moveTo() dorthin geht dann schnell. ready kommt aus einem anderen Faden
    void prepare(const World &w, const Frame &f, const QSet<quint64> &hold, std::function<void()> ready);
    void forget();                                    // nichts Vorbereitetes mehr aufheben
    void hold(const QSet<quint64> &ids) { m_hold = ids; } // diese Objekte erscheinen auf jeden Fall einzeln, auch winzige
    // Rückgängig: from durch to ersetzen. Liefert, welcher Teil der Seite sich ändert; was gleich bleibt, behält sein Objekt
    QRectF turned(const World &from, const World &to);

    // Die Seite zeigte before und zeigt jetzt after
    World edited(const World &w, const ItemList &before, const ItemList &after);

    // Verschobene, gedrehte, skalierte Fassungen. Winzige Einzelheiten bleiben dabei erhalten,
    // weil nur ihr Bezugssystem wandert. Gelten, sobald edited() sie in after findet.
    ItemList moved(const World &w, const ItemList &l, const QTransform &t);
    // Radieren entlang a-b; changed: getroffen
    ItemList erased(const World &w, const ItemPtr &shown, const QPointF &a, const QPointF &b, double radius, bool &changed);
    // Tupfer in diesem Bereich als richtige Objekte zeigen. false: Da sind keine
    bool reveal(const World &w, const QPainterPath &area);

    // Zwischenablage: samt aller Einzelheiten, auch für andere Dokumente
    struct Copy {
        QVector<Thing> things;
        FramePtr from;
    };
    Copy copy(const World &w, const ItemList &l) const;
    ItemList pasted(const Copy &c, const QPointF &by); // so groß auf dem Bildschirm wie beim Kopieren

private:
    struct Made {
        Thing thing;
        ItemPtr shown;                                // hält die Adresse gültig
        quint64 from = 0;                             // tritt an die Stelle dieses Objekts
    };
    ItemPtr add(const Thing &t, quint64 from);
    Thing carried(const Thing &was, const Item &before, const ItemPtr &after) const;
    const Shown &shown(const ChunkPtr &c);

    struct Work;
    void take(Work &w);                               // Ergebnisse übernehmen, notfalls darauf warten

    FramePtr m_frame;
    QVector<std::shared_ptr<Work>> m_ahead;           // vorbereitet
    quint64 m_id = 0;
    QHash<ChunkPtr, Shown> m_known;
    QHash<quint64, ItemPtr> m_reuse;                  // schon ausgerechnete Objekte aus gerade ersetzten Päckchen
    QHash<const Item *, Made> m_made;
    QSet<quint64> m_hold;
};

// Bezugssystem, in dem box (in den Koordinaten von f) mittig in eine Fläche dieser Größe passt
Frame framing(const Frame &f, const QRectF &box, const QSizeF &room);

} // namespace inf
