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

// Gedruckter Text an festen Stellen, zum Beispiel ein Skript oder Folien. outline: Rohtext weiterer Objekte ab Nummer 5,
// 5 ist /Outlines; Seite i hat die Nummer 100 + 2 * i
struct Print {
    double x, y, size; // y: Grundlinie, von oben
    QString text;
    bool bold = false;
};
inline QByteArray printedPdf(const QVector<QVector<Print>> &pages, QSizeF size = {595, 842}, const QVector<QByteArray> &outline = {})
{
    QByteArray out = "%PDF-1.5\n", kids;
    QMap<int, qsizetype> off;
    const auto obj = [&](int n, const QByteArray &b) {
        off[n] = out.size();
        out += QByteArray::number(n) + " 0 obj\n" + b + "\nendobj\n";
    };
    for (int i = 0; i < pages.size(); ++i)
        kids += QByteArray::number(100 + 2 * i) + " 0 R ";
    obj(1, QByteArray("<</Type/Catalog/Pages 2 0 R") + (outline.isEmpty() ? "" : "/Outlines 5 0 R") + ">>");
    obj(2, "<</Type/Pages/Count " + QByteArray::number(pages.size()) + "/Kids[" + kids + "]/Resources<</Font<</F1 3 0 R/F2 4 0 R>>>>>>");
    obj(3, "<</Type/Font/Subtype/Type1/BaseFont/Helvetica/Encoding/WinAnsiEncoding>>");
    obj(4, "<</Type/Font/Subtype/Type1/BaseFont/Helvetica-Bold/Encoding/WinAnsiEncoding>>");
    for (int i = 0; i < outline.size(); ++i)
        obj(5 + i, outline[i]);
    for (int i = 0; i < pages.size(); ++i) {
        QByteArray c = "0.9 g 10 10 20 20 re f 0 g\n";
        for (const Print &p : pages[i])
            c += "BT /F" + QByteArray(p.bold ? "2 " : "1 ") + QByteArray::number(p.size) + " Tf " + QByteArray::number(p.x) + ' ' +
                 QByteArray::number(size.height() - p.y) + " Td (" + p.text.toLatin1().replace('\\', "\\\\").replace('(', "\\(").replace(')', "\\)") + ") Tj ET\n";
        obj(100 + 2 * i, "<</Type/Page/Parent 2 0 R/MediaBox[0 0 " + QByteArray::number(size.width()) + ' ' + QByteArray::number(size.height()) + "]/Contents " +
                             QByteArray::number(101 + 2 * i) + " 0 R>>");
        obj(101 + 2 * i, "<</Length " + QByteArray::number(c.size()) + ">>stream\n" + c + "\nendstream");
    }
    const qsizetype x = out.size();
    const int n = off.lastKey() + 1;
    out += "xref\n0 " + QByteArray::number(n) + "\n0000000000 65535 f \n";
    for (int i = 1; i < n; ++i)
        out += QByteArray::number(off.value(i)).rightJustified(10, '0') + (off.contains(i) ? " 00000 n \n" : " 65535 f \n");
    out += "trailer<</Size " + QByteArray::number(n) + "/Root 1 0 R>>\nstartxref\n" + QByteArray::number(x) + "\n%%EOF\n";
    return out;
}
// Skript mit zwei Kapiteln, Unterkapiteln und Fließtext
inline QVector<QVector<Print>> script()
{
    const QString body = QStringLiteral("Die Zelle ist die kleinste Einheit des Lebens und besitzt eine Hülle aus Lipiden.");
    QVector<QVector<Print>> p(5);
    const auto fill = [&](int page, double from, double to) {
        for (double y = from; y < to; y += 14)
            p[page] << Print{70, y, 11, body};
    };
    p[0] << Print{70, 200, 25, "Zellbiologie für Anfänger", true} << Print{70, 240, 12, "Wintersemester, Fassung vom Oktober"};
    fill(0, 400, 600);
    p[1] << Print{70, 100, 20, "1", true} << Print{100, 100, 20, "Die Zelle", true};
    fill(1, 130, 300);
    p[1] << Print{70, 330, 14, "1.1 Aufbau der Zellmembran und ihre Aufgaben im", true} << Print{70, 347, 14, "Stoffwechsel", true};
    fill(1, 370, 700);
    p[2] << Print{70, 100, 14, "1.2 Mitochondrien", true};
    fill(2, 130, 700);
    p[3] << Print{70, 100, 20, "2 Genetik", true};
    fill(3, 130, 400);
    p[3] << Print{70, 430, 14, "2.1 Vererbung", true} << Print{70, 450, 11, "Satz 2.1. Allele werden unabhängig verteilt.", true};
    fill(3, 470, 700);
    p[4] << Print{70, 100, 20, "Literatur", true};
    fill(4, 130, 300);
    for (int i = 0; i < 5; ++i)
        p[i] << Print{70, 40, 9, "Zellbiologie, Seite " + QString::number(i + 1)} << Print{300, 810, 9, QString::number(i + 1)};
    return p;
}
