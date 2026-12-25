// Speicherform der endlosen Fläche. Ein Päckchen wird nur einmal gepackt, solange es sich nicht ändert:
// Nach einem Strich ist beim Speichern nur das letzte neu.
#include "World.h"

#include <QBuffer>
#include <QCborArray>
#include <QCborMap>
#include <QCborValue>
#include <QCryptographicHash>
#include <algorithm>
#include <cmath>

namespace inf {

namespace {
// Punkte ohne Verlust. fine: Vielfache von 2^-fine
void put(QByteArray &b, qint64 v)
{
    quint64 z = (quint64(v) << 1) ^ quint64(v >> 63);
    for (; z >= 0x80; z >>= 7)
        b.append(char(z | 0x80));
    b.append(char(z));
}

qint64 get(const QByteArray &b, int &i)
{
    quint64 z = 0;
    for (int sh = 0; i < b.size() && sh < 64; sh += 7) {
        const uchar c = uchar(b[i++]);
        z |= quint64(c & 0x7f) << sh;
        if (!(c & 0x80))
            break;
    }
    return qint64(z >> 1) ^ -qint64(z & 1);
}

int fineness(const QVector<StrokePoint> &pts)
{
    for (int f = 7; f < 22; f += 3) {
        const double q = std::ldexp(1.0, f);
        if (std::all_of(pts.begin(), pts.end(), [q](const StrokePoint &p) { return std::rint(p.x * q) == p.x * q && std::rint(p.y * q) == p.y * q; }))
            return f;
    }
    return 22;
}

QByteArray packPoints(const QVector<StrokePoint> &pts, int fine)
{
    const double q = std::ldexp(1.0, fine);
    QByteArray b;
    b.reserve(pts.size() * 5);
    qint64 x = 0, y = 0, p = 0;
    for (const StrokePoint &s : pts) {
        const qint64 nx = qRound64(s.x * q), ny = qRound64(s.y * q), np = qRound64(s.p * 255.0);
        put(b, nx - x);
        put(b, ny - y);
        put(b, np - p);
        x = nx;
        y = ny;
        p = np;
    }
    return b;
}

QVector<StrokePoint> unpackPoints(const QByteArray &b, int fine)
{
    const double q = std::ldexp(1.0, fine);
    QVector<StrokePoint> out;
    qint64 x = 0, y = 0, p = 0;
    for (int i = 0; i < b.size();) {
        x += get(b, i);
        y += get(b, i);
        p += get(b, i);
        out << StrokePoint{float(x / q), float(y / q), float(p / 255.0)};
    }
    return out;
}

QCborArray toCbor(const Frame &f) { return {f.x.bytes(), f.y.bytes(), f.unit, f.exp}; }
Frame frameOf(const QCborArray &a)
{
    Frame f;
    f.x = Big::fromBytes(a.at(0).toByteArray());
    f.y = Big::fromBytes(a.at(1).toByteArray());
    f.unit = std::clamp(a.at(2).toDouble(1), 1.0, 2.0);
    f.exp = int(a.at(3).toInteger());
    return f;
}

QByteArray blobOf(const Item &it)
{
    if (!it.imageData.isEmpty() || it.image.isNull())
        return it.imageData;
    QByteArray d;
    QBuffer b(&d);
    b.open(QIODevice::WriteOnly);
    it.image.save(&b, "PNG");
    return d;
}

QByteArray nameOf(const QByteArray &blob) { return QCryptographicHash::hash(blob, QCryptographicHash::Sha1).left(16); }

// zlib-Strom, wie ihn PDF mit FlateDecode erwartet
QByteArray deflated(const QByteArray &b) { return qCompress(b, 6).mid(4); }

QByteArray packChunk(const Chunk &c)
{
    QCborArray frames, things;
    QHash<const Frame *, int> index;
    for (const Thing &t : c.things) {
        auto f = index.find(t.frame.get());
        if (f == index.end()) {
            f = index.insert(t.frame.get(), int(frames.size()));
            frames << toCbor(*t.frame);
        }
        QCborArray e{*f};
        if (t.item->pts.isEmpty()) {
            e << t.item->toCbor() << 0 << QByteArray();
        } else {
            Item s = *t.item;
            s.pts = {{}, {}}; // die richtigen Punkte stehen daneben, auf den Punkt genau
            const int fine = fineness(t.item->pts);
            e << s.toCbor() << fine << packPoints(t.item->pts, fine);
        }
        if (t.item->type == ItemType::Image)
            e << nameOf(blobOf(*t.item));
        things << e;
    }
    return deflated(QCborValue(QCborArray{frames, things}).toCbor());
}
} // namespace

Stored pack(const World &w, const Frame &view)
{
    Stored s;
    QCborArray places;
    for (const Place &p : w.places)
        places << QCborArray{p.name, toCbor(p.at)};
    s.head = QCborValue(QCborMap{{QStringLiteral("v"), 1}, {QStringLiteral("paper"), w.paper.toJson()}, {QStringLiteral("view"), toCbor(view)},
                                 {QStringLiteral("created"), w.created}, {QStringLiteral("places"), places}}).toCbor();
    for (const ChunkPtr &c : w.chunks) {
        {
            QMutexLocker l(&c->lock);
            if (c->stored.isEmpty())
                c->stored = packChunk(*c);
            s.chunks << c->stored;
        }
        for (const Thing &t : c->things)
            if (t.item->type == ItemType::Image) {
                const QByteArray b = blobOf(*t.item);
                s.blobs.insert(nameOf(b), b);
            }
    }
    return s;
}

WorldPtr unpack(const Stored &s, Frame &view)
{
    const QCborMap head = QCborValue::fromCbor(s.head).toMap();
    if (head[QStringLiteral("v")].toInteger() != 1)
        return nullptr;
    auto w = std::make_shared<World>();
    w->paper = Template::fromJson(head[QStringLiteral("paper")].toByteArray());
    w->created = head[QStringLiteral("created")].toInteger();
    view = frameOf(head[QStringLiteral("view")].toArray());
    for (const auto &p : head[QStringLiteral("places")].toArray())
        w->places << Place{p.toArray().at(0).toString(), frameOf(p.toArray().at(1).toArray())};
    QHash<QByteArray, FramePtr> known; // gleiche Bezugssysteme wieder teilen
    QHash<QByteArray, QImage> images;
    QSet<quint64> ids;
    QVector<Thing> all;
    for (const QByteArray &c : s.chunks) {
        const QCborArray a = QCborValue::fromCbor(c).toArray(), things = a.at(1).toArray();
        QVector<FramePtr> frames;
        for (const auto &f : a.at(0).toArray()) {
            FramePtr &p = known[QCborValue(f).toCbor()];
            if (!p)
                p = std::make_shared<const Frame>(frameOf(f.toArray()));
            frames << p;
        }
        for (const auto &v : things) {
            const QCborArray e = v.toArray();
            const int f = int(e.at(0).toInteger(-1));
            Item it;
            if (f < 0 || f >= frames.size() || !Item::fromCbor(e.at(1).toMap(), it))
                continue;
            if (const QByteArray p = e.at(3).toByteArray(); !p.isEmpty())
                it.pts = unpackPoints(p, int(std::clamp<qint64>(e.at(2).toInteger(7), 0, 30)));
            if (it.type == ItemType::Image) {
                const QByteArray name = e.at(4).toByteArray();
                it.imageData = s.blobs.value(name);
                QImage &img = images[name];
                if (img.isNull())
                    img = QImage::fromData(it.imageData);
                if ((it.image = img).isNull())
                    continue;
            }
            if (!it.id || ids.contains(it.id))
                it.id = newItemId();
            ids << it.id;
            all << thing(finalize(std::move(it)), frames[f]);
        }
    }
    *w = w->appended(all);
    return w;
}

} // namespace inf
