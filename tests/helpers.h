#pragma once
#include "model/DocState.h"
#include "pdf/PdfSource.h"
#include "pdf/PdfWriter.h"

#include <QPainter>
#include <QtTest>
#include <cmath>

inline ItemPtr makeStroke(PenKind k, QPointF at, QColor c, double w, double opacity = 1, LineDash d = LineDash::Solid)
{
    Item it;
    it.type = ItemType::Stroke;
    it.pen = k;
    it.color = c;
    it.width = w;
    it.opacity = opacity;
    it.dash = d;
    QVector<StrokePoint> raw;
    for (int i = 0; i <= 160; ++i) {
        const double t = i / 160.0;
        raw << StrokePoint{float(at.x() + 200 * t), float(at.y() + 14 * std::sin(t * 18) * (1 - 0.3 * t)),
                           float(0.25 + 0.6 * std::abs(std::sin(t * 7)))};
    }
    it.pts = fitStroke(raw);
    return finalize(it);
}

inline ItemPtr makeShape(ShapeKind k, QRectF r, QColor c, QColor fill = QColor(0, 0, 0, 0), double angle = 0, double w = 1.5)
{
    Item it;
    it.type = ItemType::Shape;
    it.shape = k;
    it.color = c;
    it.fill = fill;
    it.width = w;
    it.rect = r;
    it.angle = angle;
    if (isLineShape(k))
        it.pts = {{float(r.left()), float(r.top()), 0.5f}, {float(r.right()), float(r.bottom()), 0.5f}};
    return finalize(it);
}

inline ItemPtr makeText(const QString &t, QRectF r, double size = 14)
{
    Item it;
    it.type = ItemType::Text;
    it.text = t;
    it.rect = r;
    it.fontSize = size;
    it.color = QColor(20, 40, 120);
    return finalize(it);
}

inline ItemPtr makeTable(QRectF r, int rows, int cols)
{
    Item it;
    it.type = ItemType::Table;
    it.rect = r;
    it.width = 0.8;
    it.fontSize = 10;
    for (int i = 0; i < rows; ++i)
        it.rows << 1.0 / rows;
    for (int i = 0; i < cols; ++i)
        it.cols << 1.0 / cols;
    for (int i = 0; i < rows * cols; ++i)
        it.cells << QStringLiteral("Zelle %1").arg(i + 1);
    return finalize(it);
}

inline PagePtr blankPage(Template::Kind k, QSizeF size = QSizeF(210 * kMm, 297 * kMm))
{
    PageState p;
    p.id = newPageId();
    p.blank = true;
    p.tpl.kind = k;
    p.size = size;
    return std::make_shared<const PageState>(p);
}

inline PagePtr withItems(const PagePtr &p, ItemList items)
{
    PageState s = *p;
    s.items = std::move(items);
    return std::make_shared<const PageState>(s);
}

// Seite so zeichnen, wie es die Oberfläche tut
inline QImage paintPage(const PageState &p, double scale)
{
    const QRectF r = p.rect();
    const QRect dev(qRound(r.x() * scale), qRound(r.y() * scale), qRound(r.width() * scale), qRound(r.height() * scale));
    QImage img = p.src && !p.blank ? p.src->render(p.srcPage, scale, dev, p.rot) : QImage(dev.size(), QImage::Format_RGB32);
    if (!p.src || p.blank)
        img.fill(Qt::white);
    QPainter q(&img);
    q.setRenderHint(QPainter::Antialiasing);
    q.translate(-dev.topLeft());
    q.scale(scale, scale);
    paintOps(q, backgroundOps(p), 1, false);
    for (const ItemPtr &it : p.items)
        paintItem(q, *it);
    return img;
}

// Mittlere Abweichung pro Kanal (0..255), nach leichtem Weichzeichnen (Kantenglättung ist egal)
inline double imageDiff(const QImage &a0, const QImage &b0, double *worst = nullptr)
{
    const QSize s(a0.width() / 4, a0.height() / 4);
    const QImage a = a0.scaled(s, Qt::IgnoreAspectRatio, Qt::SmoothTransformation).convertToFormat(QImage::Format_RGB32);
    const QImage b = b0.scaled(s, Qt::IgnoreAspectRatio, Qt::SmoothTransformation).convertToFormat(QImage::Format_RGB32);
    double sum = 0, mx = 0;
    for (int y = 0; y < s.height(); ++y)
        for (int x = 0; x < s.width(); ++x) {
            const QRgb p = a.pixel(x, y), q = b.pixel(x, y);
            const double d = (std::abs(qRed(p) - qRed(q)) + std::abs(qGreen(p) - qGreen(q)) + std::abs(qBlue(p) - qBlue(q))) / 3.0;
            sum += d;
            mx = std::max(mx, d);
        }
    if (worst)
        *worst = mx;
    return sum / (s.width() * s.height());
}

// Kleine Fremd-PDF mit Text und Rahmen, Drehung wählbar
inline QByteArray foreignPdf(int pages = 2, int rotate = 0, const QByteArray &extraPage = {}, const QByteArray &extraObjs = {},
                             int box0 = 0)
{
    QByteArray out = "%PDF-1.5\n";
    QVector<qsizetype> off;
    auto obj = [&](int n, const QByteArray &b) {
        while (off.size() <= n)
            off << 0;
        off[n] = out.size();
        out += QByteArray::number(n) + " 0 obj\n" + b + "\nendobj\n";
    };
    QByteArray kids;
    for (int i = 0; i < pages; ++i)
        kids += QByteArray::number(10 + 2 * i) + " 0 R ";
    obj(1, "<</Type/Catalog/Pages 2 0 R>>");
    obj(2, "<</Type/Pages/Count " + QByteArray::number(pages) + "/Kids[" + kids + "]/Resources<</Font<</F1 3 0 R>>>>>>");
    obj(3, "<</Type/Font/Subtype/Type1/BaseFont/Helvetica>>");
    for (int i = 0; i < pages; ++i) {
        const QByteArray b0 = QByteArray::number(box0);
        const QByteArray c = "0.2 0.4 0.8 rg " + QByteArray::number(box0 + 40) + " 700 200 60 re f 0 g BT /F1 24 Tf " +
                             QByteArray::number(box0 + 50) + " 600 Td (Vorlesung Seite " + QByteArray::number(i + 1) +
                             ") Tj 0 -40 Td (Mitochondrien sind wichtig) Tj ET 1 0 0 RG 3 w " + QByteArray::number(box0 + 1) +
                             " 1 510 718 re S";
        obj(10 + 2 * i, "<</Type/Page/Parent 2 0 R/MediaBox[" + b0 + " 0 " + QByteArray::number(box0 + 512) + " 720]/Rotate " + QByteArray::number(rotate) +
                            "/Contents " + QByteArray::number(11 + 2 * i) + " 0 R" + (i == 0 ? extraPage : QByteArray()) + ">>");
        obj(11 + 2 * i, "<</Length " + QByteArray::number(c.size()) + ">>stream\n" + c + "\nendstream");
    }
    if (!extraObjs.isEmpty())
        obj(9, extraObjs);
    const qsizetype x = out.size();
    out += "xref\n0 " + QByteArray::number(off.size()) + "\n0000000000 65535 f \n";
    for (int i = 1; i < off.size(); ++i)
        out += QByteArray::number(off[i]).rightJustified(10, '0') + (off[i] ? " 00000 n \n" : " 65535 f \n");
    out += "trailer<</Size " + QByteArray::number(off.size()) + "/Root 1 0 R>>\nstartxref\n" + QByteArray::number(x) + "\n%%EOF\n";
    return out;
}
