#include "Handout.h"

#include "PdfSource.h"
#include "PdfWriter.h"

#include <algorithm>

QVector<QRectF> handoutSpots(const QSizeF &sheet, const QVector<QSizeF> &slides, int perSheet)
{
    const double margin = 36, gap = 24, w = sheet.width() - 2 * margin, cell = (sheet.height() - 2 * margin - gap * (perSheet - 1)) / perSheet;
    const QSizeF most = perSheet <= 2 ? QSizeF(w, cell * 0.72) : QSizeF(w * 0.54, cell);
    QVector<QRectF> r;
    for (int i = 0; i < slides.size() && i < perSheet; ++i)
        r << QRectF(QPointF(margin, margin + i * (cell + gap)), slides[i].scaled(most, Qt::KeepAspectRatio));
    return r;
}

std::shared_ptr<PdfSource> makeHandout(const std::shared_ptr<PdfSource> &src, const QVector<int> &pages, int perSheet, const PageState &paper,
                                       QString *error)
{
    DocState st;
    for (int from = 0; from < pages.size(); from += perSheet) {
        const QVector<int> some = pages.mid(from, perSheet);
        PageState p;
        p.id = newPageId();
        p.blank = true;
        p.tpl = paper.tpl;
        p.size = paper.size.width() > paper.size.height() ? paper.size.transposed() : paper.size;
        QVector<QSizeF> sizes;
        for (int i : some)
            sizes << src->info(i).size;
        const QVector<QRectF> spots = handoutSpots(p.size, sizes, perSheet);
        for (int k = 0; k < some.size(); ++k) {
            Item slide;
            slide.type = ItemType::PdfClip;
            slide.clipSrc = src;
            slide.clipPage = some[k];
            slide.clipRect = QRectF(QPointF(0, 0), sizes[k]);
            slide.rect = spots[k];
            Item frame; // weiße Folien heben sich sonst nicht vom Papier ab
            frame.type = ItemType::Shape;
            frame.shape = ShapeKind::Rect;
            frame.color = QColor(0x9A, 0xA3, 0xAF);
            frame.width = 0.6;
            frame.rect = spots[k];
            p.items << finalize(std::move(slide)) << finalize(std::move(frame));
        }
        st.pages << std::make_shared<const PageState>(std::move(p));
    }
    WriteOptions o;
    o.flattenAll = true;
    const QByteArray b = writePdf(st, o, error);
    return b.isEmpty() ? nullptr : PdfSource::open(b);
}
