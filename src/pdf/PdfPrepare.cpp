#include "PdfPrepare.h"

#include "Outline.h"

#include <QSet>

using namespace fzx;

namespace {

QTransform pageTransform(fz_context *ctx, pdf_obj *page, QSizeF *size)
{
    fz_rect box;
    fz_matrix m;
    pdf_page_obj_transform(ctx, page, &box, &m);
    const fz_rect r = fz_transform_rect(box, m);
    if (size)
        *size = QSizeF(r.x1 - r.x0, r.y1 - r.y0);
    return fromFz(m) * QTransform::fromTranslate(-r.x0, -r.y0);
}

QColor readColor(fz_context *ctx, pdf_obj *arr, const QColor &fallback)
{
    const int n = pdf_array_len(ctx, arr);
    auto v = [&](int i) { return std::clamp(double(pdf_array_get_real(ctx, arr, i)), 0.0, 1.0); };
    if (n == 1)
        return QColor::fromRgbF(v(0), v(0), v(0));
    if (n == 3)
        return QColor::fromRgbF(v(0), v(1), v(2));
    if (n == 4)
        return QColor::fromCmykF(v(0), v(1), v(2), v(3)).toRgb();
    return fallback;
}

double borderWidth(fz_context *ctx, pdf_obj *annot)
{
    if (pdf_obj *bs = pdf_dict_get(ctx, annot, PDF_NAME(BS)))
        if (pdf_obj *w = pdf_dict_get(ctx, bs, PDF_NAME(W)))
            return pdf_to_real(ctx, w);
    if (pdf_obj *b = pdf_dict_get(ctx, annot, PDF_NAME(Border)))
        if (pdf_array_len(ctx, b) >= 3)
            return pdf_array_get_real(ctx, b, 2);
    return 1;
}

bool usesMultiply(fz_context *ctx, pdf_obj *annot)
{
    pdf_obj *n = pdf_dict_getl(ctx, annot, PDF_NAME(AP), PDF_NAME(N), nullptr);
    pdf_obj *gs = pdf_dict_getl(ctx, n, PDF_NAME(Resources), PDF_NAME(ExtGState), nullptr);
    for (int i = 0; i < pdf_dict_len(ctx, gs); ++i)
        if (pdf_name_eq(ctx, pdf_dict_get(ctx, pdf_dict_get_val(ctx, gs, i), PDF_NAME(BM)), PDF_NAME(Multiply)))
            return true;
    return false;
}

QImage pixmapToImage(fz_context *ctx, fz_image *img)
{
    fz_pixmap *pix = nullptr, *rgb = nullptr, *mask = nullptr;
    QImage out;
    fz_var(pix);
    fz_var(rgb);
    fz_var(mask);
    fz_try(ctx)
    {
        pix = fz_get_pixmap_from_image(ctx, img, nullptr, nullptr, nullptr, nullptr);
        rgb = fz_convert_pixmap(ctx, pix, fz_device_rgb(ctx), nullptr, nullptr, fz_default_color_params, 0);
        if (img->mask)
            mask = fz_get_pixmap_from_image(ctx, img->mask, nullptr, nullptr, nullptr, nullptr);
        const int w = rgb->w, h = rgb->h;
        out = QImage(w, h, mask ? QImage::Format_ARGB32 : QImage::Format_RGB32);
        for (int y = 0; y < h; ++y) {
            const unsigned char *s = rgb->samples + y * rgb->stride;
            QRgb *d = reinterpret_cast<QRgb *>(out.scanLine(y));
            for (int x = 0; x < w; ++x, s += rgb->n) {
                int a = 255;
                if (mask)
                    a = mask->samples[(y * mask->h / h) * mask->stride + (x * mask->w / w) * mask->n];
                d[x] = qRgba(s[0], s[1], s[2], a);
            }
        }
    }
    fz_always(ctx)
    {
        fz_drop_pixmap(ctx, pix);
        fz_drop_pixmap(ctx, rgb);
        fz_drop_pixmap(ctx, mask);
    }
    fz_catch(ctx) { fz_rethrow(ctx); }
    return out;
}

bool loadItemImage(fz_context *ctx, pdf_document *doc, pdf_obj *form, Item &it)
{
    pdf_obj *im = pdf_dict_gets(ctx, pdf_dict_getl(ctx, form, PDF_NAME(Resources), PDF_NAME(XObject), nullptr), "Im0");
    if (!im)
        return false;
    pdf_obj *filter = pdf_dict_get(ctx, im, PDF_NAME(Filter));
    if (pdf_array_len(ctx, filter) == 1)
        filter = pdf_array_get(ctx, filter, 0);
    const bool cmyk = pdf_name_eq(ctx, pdf_dict_get(ctx, im, PDF_NAME(ColorSpace)), PDF_NAME(DeviceCMYK));
    if (pdf_name_eq(ctx, filter, PDF_NAME(DCTDecode)) && !cmyk && !pdf_dict_get(ctx, im, PDF_NAME(SMask))) {
        fz_buffer *b = pdf_load_raw_stream(ctx, im);
        it.imageData = toBytes(ctx, b);
        fz_drop_buffer(ctx, b);
        it.image = QImage::fromData(it.imageData);
        if (!it.image.isNull())
            return true;
        it.imageData.clear();
    }
    fz_image *img = pdf_load_image(ctx, doc, im);
    it.image = pixmapToImage(ctx, img);
    fz_drop_image(ctx, img);
    return !it.image.isNull();
}

// Baut aus dem eingebetteten Seiten-Formular wieder eine kleine eigenständige PDF.
QByteArray extractClip(fz_context *ctx, pdf_obj *form)
{
    pdf_obj *p0 = pdf_dict_gets(ctx, pdf_dict_getl(ctx, form, PDF_NAME(Resources), PDF_NAME(XObject), nullptr), "P0");
    if (!p0)
        return {};
    const fz_rect box = fz_transform_rect(pdf_dict_get_rect(ctx, p0, PDF_NAME(BBox)), pdf_dict_get_matrix(ctx, p0, PDF_NAME(Matrix)));
    pdf_document *nd = nullptr;
    pdf_graft_map *map = nullptr;
    pdf_obj *res = nullptr, *page = nullptr;
    fz_buffer *cont = nullptr, *outBuf = nullptr;
    fz_output *out = nullptr;
    QByteArray bytes;
    fz_var(nd);
    fz_var(map);
    fz_var(res);
    fz_var(page);
    fz_var(cont);
    fz_var(outBuf);
    fz_var(out);
    fz_try(ctx)
    {
        nd = pdf_create_document(ctx);
        map = pdf_new_graft_map(ctx, nd);
        res = pdf_new_dict(ctx, nd, 1);
        pdf_obj *xo = pdf_dict_put_dict(ctx, res, PDF_NAME(XObject), 1);
        pdf_dict_puts_drop(ctx, xo, "P0", pdf_graft_mapped_object(ctx, map, p0));
        cont = fz_new_buffer(ctx, 64);
        fz_append_printf(ctx, cont, "q 1 0 0 -1 0 %g cm /P0 Do Q", box.y1);
        page = pdf_add_page(ctx, nd, fz_make_rect(0, 0, box.x1, box.y1), 0, res, cont);
        pdf_dict_puts_drop(ctx, page, "NBInner", PDF_TRUE);
        pdf_insert_page(ctx, nd, -1, page);
        outBuf = fz_new_buffer(ctx, 4096);
        out = fz_new_output_with_buffer(ctx, outBuf);
        pdf_write_options opt = pdf_default_write_options;
        opt.do_compress = 1;
        pdf_write_document(ctx, nd, out, &opt);
        fz_close_output(ctx, out);
        bytes = toBytes(ctx, outBuf);
    }
    fz_always(ctx)
    {
        fz_drop_output(ctx, out);
        fz_drop_buffer(ctx, outBuf);
        fz_drop_buffer(ctx, cont);
        pdf_drop_obj(ctx, page);
        pdf_drop_obj(ctx, res);
        pdf_drop_graft_map(ctx, map);
        pdf_drop_document(ctx, nd);
    }
    fz_catch(ctx) { fz_rethrow(ctx); }
    return bytes;
}

// Von Motiz geschriebene Annotation. Änderungen anderer Programme (verschoben,
// skaliert, umgefärbt, Seite gedreht) werden übernommen.
bool readOwn(fz_context *ctx, pdf_document *doc, pdf_obj *annot, const QTransform &ctm, ItemList &out)
{
    size_t n = 0;
    const char *s = pdf_to_string(ctx, pdf_dict_gets(ctx, annot, "NBItem"), &n);
    if (!s || n < 3)
        return false;
    pdf_obj *form = pdf_dict_getl(ctx, annot, PDF_NAME(AP), PDF_NAME(N), nullptr);
    if (!pdf_is_stream(ctx, form))
        return false;

    Item it;
    if (!Item::fromCbor(QCborValue::fromCbor(QByteArray(s, qsizetype(n))).toMap(), it))
        return false;
    if (it.type == ItemType::Image && !loadItemImage(ctx, doc, form, it))
        return false;
    if (it.type == ItemType::PdfClip) {
        const QByteArray d = extractClip(ctx, form);
        it.clipSrc = d.isEmpty() ? nullptr : PdfSource::open(d);
        if (!it.clipSrc)
            return false;
        it.clipPage = 0;
    }

    const QTransform m = fromFz(pdf_dict_get_matrix(ctx, form, PDF_NAME(Matrix)));
    const QRectF expected = m.mapRect(fromFz(pdf_dict_get_rect(ctx, form, PDF_NAME(BBox))));
    const QRectF actual = fromFz(pdf_dict_get_rect(ctx, annot, PDF_NAME(Rect)));
    QTransform moved;
    if (expected.width() > 0.01 && expected.height() > 0.01 &&
        (std::abs(expected.left() - actual.left()) > 0.3 || std::abs(expected.top() - actual.top()) > 0.3 ||
         std::abs(expected.right() - actual.right()) > 0.3 || std::abs(expected.bottom() - actual.bottom()) > 0.3)) {
        moved = QTransform::fromTranslate(-expected.left(), -expected.top()) *
                QTransform::fromScale(actual.width() / expected.width(), actual.height() / expected.height()) *
                QTransform::fromTranslate(actual.left(), actual.top());
    }
    const QColor c = readColor(ctx, pdf_dict_get(ctx, annot, PDF_NAME(C)), it.color);
    if (std::abs(c.red() - it.color.red()) > 2 || std::abs(c.green() - it.color.green()) > 2 ||
        std::abs(c.blue() - it.color.blue()) > 2)
        it.color = c;

    ItemPtr p = finalize(std::move(it));
    const QTransform t = m * moved * ctm;
    const bool same = std::abs(t.m11() - 1) < 1e-3 && std::abs(t.m22() - 1) < 1e-3 && std::abs(t.m12()) < 1e-3 &&
                      std::abs(t.m21()) < 1e-3 && std::abs(t.dx()) < 0.05 && std::abs(t.dy()) < 0.05;
    if (!same)
        p = transformed(*p, t);
    if (p->type == ItemType::PdfClip)
        p = withClipPreview(p);
    out << p;
    return true;
}

// Annotationen anderer Programme, die sich gut auf unsere Objekte abbilden lassen.
bool readForeign(fz_context *ctx, pdf_obj *annot, const QTransform &ctm, ItemList &out)
{
    pdf_obj *sub = pdf_dict_get(ctx, annot, PDF_NAME(Subtype));
    const double unitScale = std::sqrt(std::abs(ctm.determinant()));
    Item base;
    base.color = readColor(ctx, pdf_dict_get(ctx, annot, PDF_NAME(C)), Qt::black);
    if (pdf_obj *ca = pdf_dict_get(ctx, annot, PDF_NAME(CA)))
        base.opacity = std::clamp(double(pdf_to_real(ctx, ca)), 0.05, 1.0);
    base.width = std::max(borderWidth(ctx, annot), 0.1) * unitScale;

    if (pdf_name_eq(ctx, sub, PDF_NAME(Ink))) {
        pdf_obj *list = pdf_dict_get(ctx, annot, PDF_NAME(InkList));
        if (pdf_array_len(ctx, list) == 0)
            return false;
        base.type = ItemType::Stroke;
        base.pen = usesMultiply(ctx, annot) ? PenKind::Highlighter : PenKind::Ballpoint;
        for (int i = 0; i < pdf_array_len(ctx, list); ++i) {
            pdf_obj *path = pdf_array_get(ctx, list, i);
            Item it = base;
            QVector<StrokePoint> pts;
            for (int k = 0; k + 1 < pdf_array_len(ctx, path); k += 2) {
                const QPointF q = ctm.map(QPointF(pdf_array_get_real(ctx, path, k), pdf_array_get_real(ctx, path, k + 1)));
                pts << StrokePoint{float(q.x()), float(q.y()), 0.5f};
            }
            it.pts = fitStroke(pts, 0.05);
            if (!it.pts.isEmpty())
                out << finalize(std::move(it));
        }
        return true;
    }

    const bool hl = pdf_name_eq(ctx, sub, PDF_NAME(Highlight)), ul = pdf_name_eq(ctx, sub, PDF_NAME(Underline)),
               so = pdf_name_eq(ctx, sub, PDF_NAME(StrikeOut)), sq = pdf_name_eq(ctx, sub, PDF_NAME(Squiggly));
    if (hl || ul || so || sq) {
        pdf_obj *q = pdf_dict_get(ctx, annot, PDF_NAME(QuadPoints));
        const int n = pdf_array_len(ctx, q) / 8;
        if (n == 0)
            return false;
        base.type = ItemType::TextMark;
        base.mark = hl ? MarkKind::Highlight : ul ? MarkKind::Underline : so ? MarkKind::StrikeOut : MarkKind::Squiggly;
        for (int i = 0; i < n; ++i) {
            QPolygonF poly;
            double area = 0;
            for (int k = 0; k < 4; ++k)
                poly << ctm.map(QPointF(pdf_array_get_real(ctx, q, i * 8 + 2 * k), pdf_array_get_real(ctx, q, i * 8 + 2 * k + 1)));
            std::swap(poly[2], poly[3]); // übliche Reihenfolge: OL OR UL UR
            for (int k = 0; k < 4; ++k)
                area += poly[k].x() * poly[(k + 1) % 4].y() - poly[(k + 1) % 4].x() * poly[k].y();
            const QRectF r = poly.boundingRect();
            if (std::abs(area) / 2 < 0.9 * r.width() * r.height())
                return false; // schräger Text: Darstellung des Originals behalten
            base.quads << r;
        }
        out << finalize(std::move(base));
        return true;
    }

    const bool square = pdf_name_eq(ctx, sub, PDF_NAME(Square)), circle = pdf_name_eq(ctx, sub, PDF_NAME(Circle));
    if (square || circle) {
        if (pdf_dict_get(ctx, annot, PDF_NAME(BE)))
            return false;
        QRectF r = fromFz(pdf_dict_get_rect(ctx, annot, PDF_NAME(Rect)));
        if (pdf_obj *rd = pdf_dict_get(ctx, annot, PDF_NAME(RD))) {
            r.adjust(pdf_array_get_real(ctx, rd, 0), pdf_array_get_real(ctx, rd, 1), -pdf_array_get_real(ctx, rd, 2),
                     -pdf_array_get_real(ctx, rd, 3));
        } else {
            const double h = borderWidth(ctx, annot) / 2;
            r.adjust(h, h, -h, -h);
        }
        base.type = ItemType::Shape;
        base.shape = square ? ShapeKind::Rect : ShapeKind::Ellipse;
        base.rect = ctm.mapRect(r);
        base.fill = readColor(ctx, pdf_dict_get(ctx, annot, PDF_NAME(IC)), QColor(0, 0, 0, 0));
        if (!pdf_array_len(ctx, pdf_dict_get(ctx, annot, PDF_NAME(C))))
            base.width = 0;
        out << finalize(std::move(base));
        return true;
    }

    if (pdf_name_eq(ctx, sub, PDF_NAME(Line))) {
        pdf_obj *l = pdf_dict_get(ctx, annot, PDF_NAME(L));
        if (pdf_array_len(ctx, l) != 4 || pdf_dict_get(ctx, annot, PDF_NAME(LL)))
            return false;
        const QPointF a = ctm.map(QPointF(pdf_array_get_real(ctx, l, 0), pdf_array_get_real(ctx, l, 1)));
        const QPointF b = ctm.map(QPointF(pdf_array_get_real(ctx, l, 2), pdf_array_get_real(ctx, l, 3)));
        pdf_obj *le = pdf_dict_get(ctx, annot, PDF_NAME(LE));
        auto arrow = [&](int i) { return QByteArray(pdf_to_name(ctx, pdf_array_get(ctx, le, i))).contains("Arrow"); };
        const bool s = arrow(0), e = arrow(1);
        base.type = ItemType::Shape;
        base.shape = s && e ? ShapeKind::DoubleArrow : s || e ? ShapeKind::Arrow : ShapeKind::Line;
        base.pts = {{float(a.x()), float(a.y()), 0.5f}, {float(b.x()), float(b.y()), 0.5f}};
        if (s && !e)
            std::swap(base.pts[0], base.pts[1]);
        out << finalize(std::move(base));
        return true;
    }
    return false;
}

// Setzt eine von uns verbreiterte Seite zurück. Hat ein anderes Programm den Inhalt
// verändert, bleibt die Seite wie sie ist und gilt als normale (breite) Seite.
void unextend(fz_context *ctx, pdf_obj *page, PdfPageInfo &info)
{
    pdf_obj *mark = pdf_dict_gets(ctx, page, "NBExt");
    if (!mark)
        return;
    pdf_obj *cont = pdf_dict_get(ctx, page, PDF_NAME(Contents));
    pdf_obj *orig = pdf_dict_gets(ctx, mark, "C");
    const int n = pdf_array_len(ctx, cont), no = pdf_is_array(ctx, orig) ? pdf_array_len(ctx, orig) : orig ? 1 : 0;
    bool ok = n == no + 2 && pdf_objcmp(ctx, pdf_array_get(ctx, cont, 0), pdf_dict_gets(ctx, mark, "H")) == 0 &&
              pdf_objcmp(ctx, pdf_array_get(ctx, cont, n - 1), pdf_dict_gets(ctx, mark, "F")) == 0 &&
              pdf_to_int(ctx, pdf_dict_get_inheritable(ctx, page, PDF_NAME(Rotate))) == pdf_to_int(ctx, pdf_dict_gets(ctx, mark, "Rot"));
    if (ok) {
        const fz_rect now = pdf_dict_get_rect(ctx, page, PDF_NAME(MediaBox)), was = pdf_to_rect(ctx, pdf_dict_gets(ctx, mark, "New"));
        ok = std::abs(now.x0 - was.x0) < 0.1 && std::abs(now.x1 - was.x1) < 0.1 && std::abs(now.y0 - was.y0) < 0.1 &&
             std::abs(now.y1 - was.y1) < 0.1;
    }
    if (ok) {
        pdf_obj *e = pdf_dict_gets(ctx, mark, "E");
        info.ext.l = pdf_array_get_real(ctx, e, 0);
        info.ext.t = pdf_array_get_real(ctx, e, 1);
        info.ext.r = pdf_array_get_real(ctx, e, 2);
        info.ext.b = pdf_array_get_real(ctx, e, 3);
        size_t len = 0;
        const char *t = pdf_to_string(ctx, pdf_dict_gets(ctx, mark, "Tpl"), &len);
        info.ext.tpl = Template::fromJson(QByteArray(t, qsizetype(len)));
        if (orig)
            pdf_dict_put(ctx, page, PDF_NAME(Contents), orig);
        else
            pdf_dict_del(ctx, page, PDF_NAME(Contents));
        pdf_dict_put(ctx, page, PDF_NAME(MediaBox), pdf_dict_gets(ctx, mark, "Box"));
        if (pdf_obj *crop = pdf_dict_gets(ctx, mark, "Crop"))
            pdf_dict_put(ctx, page, PDF_NAME(CropBox), crop);
        else
            pdf_dict_del(ctx, page, PDF_NAME(CropBox));
    }
    pdf_dict_dels(ctx, page, "NBExt");
}

void readBlank(fz_context *ctx, pdf_obj *page, PdfPageInfo &info)
{
    pdf_obj *mark = pdf_dict_gets(ctx, page, "NBBlank");
    if (!mark)
        return;
    const bool ok = pdf_objcmp(ctx, pdf_dict_get(ctx, page, PDF_NAME(Contents)), pdf_dict_gets(ctx, mark, "C")) == 0 &&
                    pdf_to_int(ctx, pdf_dict_get_inheritable(ctx, page, PDF_NAME(Rotate))) == 0;
    if (ok) {
        size_t len = 0;
        const char *t = pdf_to_string(ctx, pdf_dict_gets(ctx, mark, "Tpl"), &len);
        info.tpl = Template::fromJson(QByteArray(t, qsizetype(len)));
        info.blank = true;
    } else {
        pdf_dict_dels(ctx, page, "NBBlank");
    }
}

void preparePage(fz_context *ctx, pdf_document *doc, pdf_obj *page, PdfPageInfo &info, const PdfPageInfo *like)
{
    unextend(ctx, page, info);
    readBlank(ctx, page, info);
    if (pdf_obj *mark = pdf_dict_gets(ctx, page, "NBMark")) {
        info.marked = true;
        info.mark = QString::fromUtf8(pdf_to_text_string(ctx, mark));
    }
    const QTransform ctm = pageTransform(ctx, page, &info.size);

    pdf_obj *annots = pdf_dict_get(ctx, page, PDF_NAME(Annots));
    const int n = pdf_array_len(ctx, annots);
    if (n == 0)
        return;
    QSet<int> taken; // Objektnummern übernommener Annotationen, für deren Popups
    QVector<bool> drop(n, false);
    if (like) {
        for (int i : like->takenAnnots)
            if (i < n) {
                drop[i] = true;
                if (const int num = pdf_to_num(ctx, pdf_array_get(ctx, annots, i)))
                    taken << num;
            }
    } else {
        for (int i = 0; i < n; ++i) {
            pdf_obj *a = pdf_array_get(ctx, annots, i);
            if (!pdf_is_dict(ctx, a))
                continue;
            if (pdf_dict_get_int(ctx, a, PDF_NAME(F)) & (2 | 32)) // versteckt
                continue;
            ItemList items;
            bool ok = false;
            if (!guarded(ctx, [&] { ok = readOwn(ctx, doc, a, ctm, items) || readForeign(ctx, a, ctm, items); }))
                ok = false;
            if (!ok || items.isEmpty())
                continue;
            drop[i] = true;
            info.takenAnnots << i;
            info.items += items;
            if (const int num = pdf_to_num(ctx, a)) {
                taken << num;
                info.annotItems.insert(num, items);
            }
        }
    }
    if (!drop.contains(true))
        return;
    pdf_obj *keep = pdf_new_array(ctx, doc, n);
    for (int i = 0; i < n; ++i) {
        pdf_obj *a = pdf_array_get(ctx, annots, i);
        if (drop[i])
            continue;
        if (pdf_name_eq(ctx, pdf_dict_get(ctx, a, PDF_NAME(Subtype)), PDF_NAME(Popup)) &&
            taken.contains(pdf_to_num(ctx, pdf_dict_get(ctx, a, PDF_NAME(Parent)))))
            continue;
        pdf_array_push(ctx, keep, a);
    }
    pdf_dict_put_drop(ctx, page, PDF_NAME(Annots), keep);
}

} // namespace

void preparePdf(fz_context *ctx, pdf_document *doc, QVector<PdfPageInfo> &out)
{
    const int n = pdf_count_pages(ctx, doc);
    out.resize(n);
    for (int i = 0; i < n; ++i) {
        guarded(ctx, [&] { preparePage(ctx, doc, pdf_lookup_page_obj(ctx, doc, i), out[i], nullptr); });
        if (out[i].size.isEmpty())
            out[i].size = QSizeF(595, 842);
    }
    guarded(ctx, [&] { dropMarks(ctx, doc); });
}

void preparePdfLike(fz_context *ctx, pdf_document *doc, const PdfSource &src)
{
    for (int i = 0; i < src.pageCount(); ++i) {
        PdfPageInfo tmp;
        guarded(ctx, [&] { preparePage(ctx, doc, pdf_lookup_page_obj(ctx, doc, i), tmp, &src.info(i)); });
    }
    guarded(ctx, [&] { dropMarks(ctx, doc); });
}
