#pragma once
// Rendert Seiten als Kacheln in Hintergrund-Threads und hält sie im Speicher.
// Jede Kachel besteht aus "base" (PDF + Vorlage) und "comp" (base + Notizen). Ändert sich eine
// Notiz, wird nur der betroffene Ausschnitt von comp sofort neu zusammengesetzt.

#include "model/DocState.h"

#include <QHash>
#include <QMutex>
#include <QObject>
#include <QSet>
#include <QThreadPool>
#include <QTimer>
#include <memory>

struct TileKey {
    quint64 page = 0;
    int zoom = 0; // Maßstab * 4096
    int x = 0, y = 0;
    bool operator==(const TileKey &) const = default;
};
size_t qHash(const TileKey &k, size_t seed = 0);

class TileRenderer : public QObject {
    Q_OBJECT
public:
    static constexpr int kSize = 512;
    explicit TileRenderer(QObject *parent = nullptr);
    ~TileRenderer() override;

    static int zoomKey(double scale) { return qRound(scale * 4096); }

    // Fertige Kachel oder nullptr
    const QImage *tile(const TileKey &k);
    // Legt fest, welche Kacheln gerade gebraucht werden; alles andere wird nicht mehr gerendert.
    struct Want {
        TileKey key;
        PagePtr page;
        double scale;
        int priority;
        double paper = 1;           // Vergröberung des Papiermusters auf der endlosen Fläche
    };
    void want(const QVector<Want> &list);

    // Notizen einer Seite geändert (page ist der neue Stand)
    void updateItems(const PagePtr &page, const QRectF &dirty, double scale);
    void invalidatePage(quint64 id);
    void drop(quint64 id, const QRectF &dirty); // Kacheln in diesem Bereich verwerfen, in jeder Zoomstufe
    bool has(const TileKey &k) const { return m_tiles.contains(k); }
    // Nach Seitenoperationen: nur wirklich veränderte Seiten verwerfen, damit nichts flackert
    void syncPages(const QVector<PagePtr> &pages, double scale);
    void clear();

    // Kleine Seitenansicht; leer, solange sie noch nicht fertig ist (wird dann angefordert)
    QImage preview(const PagePtr &page);
    bool busy() const { return !m_pending.isEmpty(); }

    // Setzt Notizen auf ein vorhandenes Bild. allowRender: PDF-Ausschnitte dürfen scharf nachgerendert werden
    static void paintItems(QPainter &p, const PageState &page, const QRectF &area, double scale, bool allowRender);
    static QImage renderPage(const PageState &page, double scale);

signals:
    void ready();
    void previewReady(quint64 page);

private:
    struct Tile {
        QImage base, comp;
        quint64 used = 0;
    };
    struct Preview {
        QImage img;
        PagePtr of;
        quint64 used = 0;
        bool pending = false;
    };
    static QImage renderBase(const PageState &p, double scale, const QRect &dev, double paper = 1);
    static QImage compose(const PageState &p, const QImage &base, double scale, const QRect &dev, bool allowRender);
    void finished(const TileKey &k, const PagePtr &page, double scale, int epoch, const QImage &base, const QImage &comp);
    void trim();

    QThreadPool m_pool;
    QHash<TileKey, Tile> m_tiles;
    QSet<TileKey> m_pending;
    QHash<quint64, PagePtr> m_current;
    QHash<quint64, int> m_epoch;
    QHash<quint64, Preview> m_previews;
    quint64 m_clock = 0;

    struct Shared {
        QMutex mutex;
        QSet<TileKey> wanted;
        bool stop = false;
    };
    std::shared_ptr<Shared> m_shared = std::make_shared<Shared>();
};
