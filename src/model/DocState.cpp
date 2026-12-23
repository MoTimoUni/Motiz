#include "DocState.h"

#include <atomic>

quint64 newPageId()
{
    static std::atomic<quint64> n{1};
    return n++;
}

QVector<QRectF> extensionRects(const PageState &p)
{
    QVector<QRectF> out;
    const QRectF full = p.rect(), base = p.baseRect();
    const Extension &e = p.ext;
    // Seitliche Flächen gehen über die volle Höhe, oben/unten nur über die Seitenbreite
    if (e.l > 0)
        out << QRectF(full.left(), full.top(), e.l, full.height());
    if (e.r > 0)
        out << QRectF(base.right(), full.top(), e.r, full.height());
    if (e.t > 0)
        out << QRectF(base.left(), full.top(), base.width(), e.t);
    if (e.b > 0)
        out << QRectF(base.left(), base.bottom(), base.width(), e.b);
    return out;
}

DrawOps backgroundOps(const PageState &p)
{
    DrawOps ops;
    if (p.blank)
        ops += p.tpl.ops(p.baseRect());
    for (const QRectF &r : extensionRects(p))
        ops += p.ext.tpl.ops(r);
    if (p.ext.any() && !p.blank) {
        // feine Trennlinie zwischen Skript und Notizfläche
        DrawOp o;
        o.kind = DrawOp::Stroke;
        o.width = 0.6;
        o.color = QColor(0xC4, 0xCA, 0xD2);
        o.cap = Qt::FlatCap;
        const QRectF b = p.baseRect();
        auto line = [&](QPointF a, QPointF c) {
            o.path.moveTo(a);
            o.path.lineTo(c);
        };
        if (p.ext.l > 0) line(b.topLeft(), b.bottomLeft());
        if (p.ext.r > 0) line(b.topRight(), b.bottomRight());
        if (p.ext.t > 0) line(b.topLeft(), b.topRight());
        if (p.ext.b > 0) line(b.bottomLeft(), b.bottomRight());
        ops << o;
    }
    return ops;
}
