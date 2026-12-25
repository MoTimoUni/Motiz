#include "PdfWriter.h"

#include "Fz.h"
#include "Outline.h"
#include "PdfPrepare.h"
#include "PdfSource.h"
#include "Toc.h"
#include "core/Language.h"
#include "infinity/Show.h"

#include <QCborValue>
#include <QDateTime>
#include <QMutexLocker>
#include <QPainter>
#include <cmath>
#include <map>

using namespace fzx;

namespace {

// ---------------------------------------------------------------- Inhaltsströme

void num(QByteArray &s, double v)
{
    // zwei Nachkommastellen reichen (0,003 mm) und halten die Dateien klein
    qint64 n = qRound64(v * 100);
    if (n < 0) {
        s += '-';
        n = -n;
    }
    s += QByteArray::number(n / 100);
    if (const int f = int(n % 100)) {
        s += '.';
        s += char('0' + f / 10);
        if (f % 10)
            s += char('0' + f % 10);
    }
    s += ' ';
}

void pt(QByteArray &s, const QPointF &p)
{
    num(s, p.x());
    num(s, p.y());
}

void mat(QByteArray &s, const QTransform &t)
{
    for (double v : {t.m11(), t.m12(), t.m21(), t.m22(), t.dx(), t.dy()})
        s += QByteArray::number(v, 'f', 6) + ' ';
    s += "cm\n";
}

void pathOps(QByteArray &s, const QPainterPath &p)
{
    QPointF start, last;
    bool open = false, drawn = false;
    auto finish = [&] {
        if (open && drawn && QLineF(start, last).length() < 1e-4)
            s += "h\n";
        open = false;
    };
    for (int i = 0; i < p.elementCount(); ++i) {
        const auto e = p.elementAt(i);
        switch (e.type) {
        case QPainterPath::MoveToElement:
            finish();
            pt(s, e);
            s += "m\n";
            start = last = e;
            open = true;
            drawn = false;
            break;
        case QPainterPath::LineToElement:
            pt(s, e);
            s += "l\n";
            last = e;
            drawn = true;
            break;
        case QPainterPath::CurveToElement:
            pt(s, e);
            pt(s, p.elementAt(i + 1));
            pt(s, p.elementAt(i + 2));
            s += "c\n";
            last = p.elementAt(i + 2);
            drawn = true;
            i += 2;
            break;
        default: break;
        }
    }
    finish();
}

void colorOp(QByteArray &s, const QColor &cIn, bool strokeOp)
{
    const QColor c = cIn.toRgb();
    for (double v : {c.redF(), c.greenF(), c.blueF()})
        s += QByteArray::number(std::round(v * 1000) / 1000) + ' ';
    s += strokeOp ? "RG\n" : "rg\n";
}

QByteArray pdfDate()
{
    return "D:" + QDateTime::currentDateTimeUtc().toString(QStringLiteral("yyyyMMddHHmmss")).toLatin1() + "Z";
}

// ---------------------------------------------------------------- Schreiber

struct Writer {
    fz_context *c;
    pdf_document *doc = nullptr;
    std::map<PdfSource *, pdf_graft_map *> maps;
    QHash<int, pdf_obj *> gsCache;                      // Deckkraft/Mischmodus
    QHash<QByteArray, pdf_obj *> imageCache;            // Bildinhalt -> XObject
    std::map<std::pair<PdfSource *, int>, pdf_obj *> clipCache;
    pdf_obj *grain = nullptr;
    QVector<QTransform> toPdf;                          // je Seite: unsere Koordinaten -> PDF

    explicit Writer(fz_context *ctx) : c(ctx) {}
    ~Writer()
    {
        for (auto &m : maps)
            pdf_drop_graft_map(c, m.second);
        for (pdf_obj *o : std::as_const(gsCache))
            pdf_drop_obj(c, o);
        for (pdf_obj *o : std::as_const(imageCache))
            pdf_drop_obj(c, o);
        for (auto &o : clipCache)
            pdf_drop_obj(c, o.second);
        pdf_drop_obj(c, grain);
        pdf_drop_document(c, doc);
    }

    pdf_graft_map *mapFor(PdfSource *s)
    {
        auto it = maps.find(s);
        if (it != maps.end())
            return it->second;
        return maps[s] = pdf_new_graft_map(c, doc);
    }

    fz_buffer *buffer(const QByteArray &b)
    {
        return fz_new_buffer_from_copied_data(c, reinterpret_cast<const unsigned char *>(b.constData()), size_t(b.size()));
    }

    pdf_obj *addStream(const QByteArray &b, pdf_obj *dict = nullptr)
    {
        fz_buffer *buf = buffer(b);
        pdf_obj *o = pdf_add_stream(c, doc, buf, dict, 0);
        fz_drop_buffer(c, buf);
        return o;
    }

    void putStr(pdf_obj *d, const char *key, const QByteArray &v)
    {
        pdf_dict_puts_drop(c, d, key, pdf_new_string(c, v.constData(), size_t(v.size())));
    }

    // Name eines ExtGState in den Ressourcen; legt ihn bei Bedarf an
    QByteArray gs(pdf_obj *res, double alpha, bool multiply)
    {
        const int a = std::clamp(qRound(alpha * 1000), 0, 1000), key = a * 2 + multiply;
        if (!gsCache.contains(key)) {
            pdf_obj *g = pdf_new_dict(c, doc, 4);
            pdf_dict_put(c, g, PDF_NAME(Type), PDF_NAME(ExtGState));
            pdf_dict_put_real(c, g, PDF_NAME(ca), a / 1000.0);
            pdf_dict_put_real(c, g, PDF_NAME(CA), a / 1000.0);
            pdf_dict_put(c, g, PDF_NAME(BM), multiply ? PDF_NAME(Multiply) : PDF_NAME(Normal));
            gsCache[key] = pdf_add_object_drop(c, doc, g);
        }
        const QByteArray name = "G" + QByteArray::number(key);
        pdf_obj *d = pdf_dict_get(c, res, PDF_NAME(ExtGState));
        if (!d)
            d = pdf_dict_put_dict(c, res, PDF_NAME(ExtGState), 2);
        pdf_dict_puts(c, d, name.constData(), gsCache[key]);
        return name;
    }

    // Bleistift: einfarbiges Kachelmuster aus einer 1-Bit-Maske
    pdf_obj *grainPattern()
    {
        if (grain)
            return grain;
        const QImage &t = grainTile();
        const int n = t.width();
        QByteArray bits;
        for (int y = 0; y < n; ++y)
            for (int x = 0; x < n; x += 8) {
                uchar b = 0;
                for (int k = 0; k < 8; ++k)
                    b = uchar(b << 1) | (t.constScanLine(y)[x + k] ? 1 : 0);
                bits += char(b);
            }
        pdf_obj *im = pdf_new_dict(c, doc, 8);
        pdf_dict_put(c, im, PDF_NAME(Type), PDF_NAME(XObject));
        pdf_dict_put(c, im, PDF_NAME(Subtype), PDF_NAME(Image));
        pdf_dict_put_int(c, im, PDF_NAME(Width), n);
        pdf_dict_put_int(c, im, PDF_NAME(Height), n);
        pdf_dict_put_bool(c, im, PDF_NAME(ImageMask), 1);
        pdf_dict_put_int(c, im, PDF_NAME(BitsPerComponent), 1);
        pdf_obj *dec = pdf_dict_put_array(c, im, PDF_NAME(Decode), 2);
        pdf_array_push_int(c, dec, 1);
        pdf_array_push_int(c, dec, 0);
        pdf_obj *imRef = addStream(bits, im);
        pdf_drop_obj(c, im);

        const double side = n * kGrainScale;
        pdf_obj *p = pdf_new_dict(c, doc, 10);
        pdf_dict_put(c, p, PDF_NAME(Type), PDF_NAME(Pattern));
        pdf_dict_put_int(c, p, PDF_NAME(PatternType), 1);
        pdf_dict_put_int(c, p, PDF_NAME(PaintType), 2);
        pdf_dict_put_int(c, p, PDF_NAME(TilingType), 1);
        pdf_dict_put_rect(c, p, PDF_NAME(BBox), fz_make_rect(0, 0, float(side), float(side)));
        pdf_dict_put_real(c, p, PDF_NAME(XStep), side);
        pdf_dict_put_real(c, p, PDF_NAME(YStep), side);
        pdf_obj *res = pdf_dict_put_dict(c, p, PDF_NAME(Resources), 1);
        pdf_obj *xo = pdf_dict_put_dict(c, res, PDF_NAME(XObject), 1);
        pdf_dict_puts_drop(c, xo, "I", imRef);
        QByteArray s;
        // y-Achse zeigt nach unten: Bild spiegeln, damit die Kachel wie am Bildschirm liegt
        mat(s, QTransform(side, 0, 0, -side, 0, side));
        s += "/I Do\n";
        grain = addStream(s, p);
        pdf_drop_obj(c, p);
        return grain;
    }

    pdf_obj *imageFor(const Item &it)
    {
        const QByteArray key = it.imageData.isEmpty()
                                   ? QByteArray("q") + QByteArray::number(it.image.cacheKey())
                                   : QByteArray("d") + QByteArray::number(qHash(it.imageData)) + '/' + QByteArray::number(it.imageData.size());
        if (imageCache.contains(key))
            return imageCache[key];
        fz_image *img = nullptr;
        pdf_obj *ref = nullptr;
        if (!it.imageData.isEmpty()) {
            fz_buffer *b = buffer(it.imageData);
            img = fz_new_image_from_buffer(c, b);
            fz_drop_buffer(c, b);
        } else {
            const bool alpha = it.image.hasAlphaChannel();
            const QImage im = it.image.convertToFormat(alpha ? QImage::Format_RGBA8888_Premultiplied : QImage::Format_RGB888);
            fz_pixmap *pix = fz_new_pixmap(c, fz_device_rgb(c), im.width(), im.height(), nullptr, alpha);
            for (int y = 0; y < im.height(); ++y)
                memcpy(pix->samples + y * pix->stride, im.constScanLine(y), size_t(pix->stride));
            img = fz_new_image_from_pixmap(c, pix, nullptr);
            fz_drop_pixmap(c, pix);
        }
        ref = pdf_add_image(c, doc, img);
        fz_drop_image(c, img);
        imageCache[key] = ref;
        return ref;
    }

    // Seite einer anderen PDF als Formular, das in kanonische Koordinaten (y nach unten) zeichnet
    pdf_obj *clipForm(const Item &it)
    {
        PdfSource *s = it.clipSrc.get();
        const auto key = std::make_pair(s, it.clipPage);
        if (auto f = clipCache.find(key); f != clipCache.end())
            return f->second;
        QMutexLocker lock(&s->mutex());
        pdf_obj *page = pdf_lookup_page_obj(c, s->doc(), it.clipPage);
        pdf_graft_map *map = mapFor(s);
        pdf_obj *form = nullptr;
        if (pdf_to_bool(c, pdf_dict_gets(c, page, "NBInner"))) {
            pdf_obj *p0 = pdf_dict_gets(c, pdf_dict_getl(c, page, PDF_NAME(Resources), PDF_NAME(XObject), nullptr), "P0");
            form = pdf_graft_mapped_object(c, map, p0);
        } else {
            fz_rect box;
            fz_matrix m;
            pdf_page_obj_transform(c, page, &box, &m);
            fz_buffer *all = fz_new_buffer(c, 1024);
            pdf_obj *cont = pdf_dict_get(c, page, PDF_NAME(Contents));
            const int n = pdf_is_array(c, cont) ? pdf_array_len(c, cont) : cont ? 1 : 0;
            for (int i = 0; i < n; ++i) {
                fz_buffer *b = nullptr;
                pdf_obj *part = pdf_is_array(c, cont) ? pdf_array_get(c, cont, i) : cont;
                if (!guarded(c, [&] { b = pdf_load_stream(c, part); }))
                    continue;
                fz_append_buffer(c, all, b);
                fz_append_byte(c, all, '\n');
                fz_drop_buffer(c, b);
            }
            pdf_obj *res = pdf_dict_get_inheritable(c, page, PDF_NAME(Resources));
            pdf_obj *g = res ? pdf_graft_mapped_object(c, map, res) : pdf_new_dict(c, doc, 1);
            form = pdf_new_xobject(c, doc, box, m, g, all);
            pdf_drop_obj(c, g);
            fz_drop_buffer(c, all);
        }
        clipCache[key] = form;
        return form;
    }

    pdf_obj *xobjects(pdf_obj *res)
    {
        pdf_obj *x = pdf_dict_get(c, res, PDF_NAME(XObject));
        return x ? x : pdf_dict_put_dict(c, res, PDF_NAME(XObject), 1);
    }

    // Übersetzt Zeichenbefehle; Ressourcen landen in res
    void emitOps(QByteArray &s, pdf_obj *res, const DrawOps &ops, double opacity, bool multiply, const Item *item)
    {
        for (const DrawOp &o : ops) {
            const double a = opacity * o.color.alphaF();
            const bool state = a < 0.9995 || multiply;
            if (state || o.kind != DrawOp::Fill || o.grain)
                s += "q\n";
            const bool wrapped = state || o.kind != DrawOp::Fill || o.grain;
            if (state)
                s += "/" + gs(res, a, multiply) + " gs\n";
            if (o.kind == DrawOp::Fill) {
                if (o.grain) {
                    pdf_obj *pd = pdf_dict_get(c, res, PDF_NAME(Pattern));
                    if (!pd)
                        pd = pdf_dict_put_dict(c, res, PDF_NAME(Pattern), 1);
                    pdf_dict_puts(c, pd, "PB", grainPattern());
                    pdf_obj *cs = pdf_dict_get(c, res, PDF_NAME(ColorSpace));
                    if (!cs)
                        cs = pdf_dict_put_dict(c, res, PDF_NAME(ColorSpace), 1);
                    if (!pdf_dict_gets(c, cs, "CP")) {
                        pdf_obj *arr = pdf_new_array(c, doc, 2);
                        pdf_array_push(c, arr, PDF_NAME(Pattern));
                        pdf_array_push(c, arr, PDF_NAME(DeviceRGB));
                        pdf_dict_puts_drop(c, cs, "CP", arr);
                    }
                    s += "/CP cs ";
                    for (double v : {o.color.redF(), o.color.greenF(), o.color.blueF()})
                        s += QByteArray::number(v, 'f', 3) + ' ';
                    s += "/PB scn\n";
                } else {
                    colorOp(s, o.color, false);
                }
                pathOps(s, o.path);
                s += o.path.fillRule() == Qt::OddEvenFill ? "f*\n" : "f\n";
            } else if (o.kind == DrawOp::Stroke) {
                colorOp(s, o.color, true);
                num(s, o.width);
                s += "w 1 j ";
                s += o.cap == Qt::RoundCap ? "1 J\n" : o.cap == Qt::SquareCap ? "2 J\n" : "0 J\n";
                if (!o.dash.isEmpty()) {
                    s += '[';
                    for (double d : o.dash)
                        num(s, d);
                    s += "] 0 d\n";
                }
                pathOps(s, o.path);
                s += "S\n";
            } else if (item && item->type == ItemType::PdfClip && item->clipSrc) {
                pdf_dict_puts(c, xobjects(res), "P0", clipForm(*item));
                const QRectF &r = item->clipRect;
                mat(s, QTransform::fromTranslate(-r.x(), -r.y()) * QTransform::fromScale(1 / r.width(), 1 / r.height()) * o.imageXf);
                num(s, r.x());
                num(s, r.y());
                num(s, r.width());
                num(s, r.height());
                s += "re W n\n";
                // weißes Papier unter dem Ausschnitt, wie am Bildschirm
                s += "1 g ";
                num(s, r.x());
                num(s, r.y());
                num(s, r.width());
                num(s, r.height());
                s += "re f\n0 g /P0 Do\n";
            } else if (item && !o.image.isNull()) {
                pdf_dict_puts(c, xobjects(res), "Im0", imageFor(*item));
                const QTransform up(1, 0, 0, -1, 0, 1);
                if (o.src == QRectF(0, 0, 1, 1)) {
                    mat(s, up * o.imageXf);
                } else { // zugeschnitten: Rahmen begrenzt das ganze Bild
                    mat(s, o.imageXf);
                    s += "0 0 1 1 re W n\n";
                    mat(s, up * QTransform::fromTranslate(-o.src.x(), -o.src.y()) * QTransform::fromScale(1 / o.src.width(), 1 / o.src.height()));
                }
                s += "/Im0 Do\n";
            }
            if (wrapped)
                s += "Q\n";
        }
    }

    // Formular mit dem Aussehen eines Objekts. inv: kanonisch -> PDF-Koordinaten
    pdf_obj *appearance(const Item &it, const QTransform &inv)
    {
        pdf_obj *res = pdf_new_dict(c, doc, 2);
        QByteArray s;
        emitOps(s, res, it.ops, it.opacity, it.multiply(), &it);
        fz_buffer *buf = buffer(s);
        const QRectF b = it.bounds.adjusted(-0.5, -0.5, 0.5, 0.5);
        pdf_obj *f = pdf_new_xobject(c, doc, toFz(b), toFz(inv), res, buf);
        fz_drop_buffer(c, buf);
        pdf_drop_obj(c, res);
        return f;
    }

    void pushPts(pdf_obj *arr, const QPointF &p, const QTransform &inv)
    {
        const QPointF q = inv.map(p);
        pdf_array_push_real(c, arr, std::round(q.x() * 100) / 100);
        pdf_array_push_real(c, arr, std::round(q.y() * 100) / 100);
    }

    pdf_obj *annotation(const Item &it, const QTransform &inv, pdf_obj *page)
    {
        pdf_obj *a = pdf_new_dict(c, doc, 14);
        pdf_dict_put(c, a, PDF_NAME(Type), PDF_NAME(Annot));
        pdf_dict_put_rect(c, a, PDF_NAME(Rect), toFz(inv.mapRect(it.bounds.adjusted(-0.5, -0.5, 0.5, 0.5))));
        pdf_dict_put_int(c, a, PDF_NAME(F), 4);
        pdf_dict_put(c, a, PDF_NAME(P), page);
        putStr(a, "NM", "nb-" + QByteArray::number(it.id, 16));
        putStr(a, "M", pdfDate());
        const QColor col = it.color.toRgb();
        pdf_obj *carr = pdf_dict_put_array(c, a, PDF_NAME(C), 3);
        for (double v : {col.redF(), col.greenF(), col.blueF()})
            pdf_array_push_real(c, carr, std::round(v * 1000) / 1000);
        if (it.opacity < 1)
            pdf_dict_put_real(c, a, PDF_NAME(CA), it.opacity);

        auto border = [&] {
            pdf_obj *bs = pdf_dict_put_dict(c, a, PDF_NAME(BS), 4);
            pdf_dict_put_real(c, bs, PDF_NAME(W), std::round(it.width * 100) / 100);
            pdf_dict_put(c, bs, PDF_NAME(S), it.dash == LineDash::Solid ? PDF_NAME(S) : PDF_NAME(D));
        };
        auto interior = [&] {
            if (it.fill.alpha() == 0)
                return;
            pdf_obj *ic = pdf_dict_put_array(c, a, PDF_NAME(IC), 3);
            for (double v : {it.fill.redF(), it.fill.greenF(), it.fill.blueF()})
                pdf_array_push_real(c, ic, v);
        };

        switch (it.type) {
        case ItemType::Stroke: {
            pdf_dict_put(c, a, PDF_NAME(Subtype), PDF_NAME(Ink));
            pdf_obj *path = pdf_array_push_array(c, pdf_dict_put_array(c, a, PDF_NAME(InkList), 1), it.pts.size() * 4);
            const auto pts = sampleStroke(it.pts, 6);
            for (const StrokePoint &p : pts)
                pushPts(path, p.pos(), inv);
            if (pts.size() == 1)
                pushPts(path, pts[0].pos(), inv);
            border();
            break;
        }
        case ItemType::Shape:
            border();
            if (isLineShape(it.shape)) {
                pdf_dict_put(c, a, PDF_NAME(Subtype), PDF_NAME(Line));
                pdf_obj *l = pdf_dict_put_array(c, a, PDF_NAME(L), 4);
                pushPts(l, it.pts[0].pos(), inv);
                pushPts(l, it.pts[1].pos(), inv);
                pdf_obj *le = pdf_dict_put_array(c, a, PDF_NAME(LE), 2);
                pdf_array_push_name(c, le, it.shape == ShapeKind::DoubleArrow ? "ClosedArrow" : "None");
                pdf_array_push_name(c, le, it.shape == ShapeKind::Line ? "None" : "ClosedArrow");
            } else if ((it.shape == ShapeKind::Rect || it.shape == ShapeKind::Ellipse) && std::fmod(std::abs(it.angle), 90.0) < 0.01) {
                pdf_dict_put(c, a, PDF_NAME(Subtype), it.shape == ShapeKind::Rect ? PDF_NAME(Square) : PDF_NAME(Circle));
                const double m = it.width / 2 + 0.5;
                pdf_obj *rd = pdf_dict_put_array(c, a, PDF_NAME(RD), 4);
                for (int i = 0; i < 4; ++i)
                    pdf_array_push_real(c, rd, m);
                interior();
            } else if (it.shape == ShapeKind::Brace || it.shape == ShapeKind::Axes) {
                pdf_dict_put(c, a, PDF_NAME(Subtype), PDF_NAME(Stamp));
            } else {
                pdf_dict_put(c, a, PDF_NAME(Subtype), PDF_NAME(Polygon));
                pdf_obj *v = pdf_dict_put_array(c, a, PDF_NAME(Vertices), 16);
                const auto polys = it.ops.isEmpty() ? QList<QPolygonF>() : it.ops[0].path.toSubpathPolygons();
                if (!polys.isEmpty())
                    for (const QPointF &p : polys[0])
                        pushPts(v, p, inv);
                interior();
            }
            break;
        case ItemType::Text: {
            pdf_dict_put(c, a, PDF_NAME(Subtype), PDF_NAME(FreeText));
            pdf_dict_put_text_string(c, a, PDF_NAME(Contents), it.text.toUtf8().constData());
            putStr(a, "DA", "/Helv " + QByteArray::number(it.fontSize, 'f', 1) + " Tf " + QByteArray::number(col.redF(), 'f', 3) + ' ' +
                                QByteArray::number(col.greenF(), 'f', 3) + ' ' + QByteArray::number(col.blueF(), 'f', 3) + " rg");
            pdf_obj *bs = pdf_dict_put_dict(c, a, PDF_NAME(BS), 1);
            pdf_dict_put_int(c, bs, PDF_NAME(W), 0);
            break;
        }
        case ItemType::TextMark: {
            pdf_dict_put(c, a, PDF_NAME(Subtype),
                         it.mark == MarkKind::Highlight   ? PDF_NAME(Highlight)
                         : it.mark == MarkKind::Underline ? PDF_NAME(Underline)
                         : it.mark == MarkKind::StrikeOut ? PDF_NAME(StrikeOut)
                                                          : PDF_NAME(Squiggly));
            pdf_obj *q = pdf_dict_put_array(c, a, PDF_NAME(QuadPoints), it.quads.size() * 8);
            for (const QRectF &r : it.quads) {
                pushPts(q, r.topLeft(), inv);
                pushPts(q, r.topRight(), inv);
                pushPts(q, r.bottomLeft(), inv);
                pushPts(q, r.bottomRight(), inv);
            }
            break;
        }
        case ItemType::Table: {
            pdf_dict_put(c, a, PDF_NAME(Subtype), PDF_NAME(Stamp));
            const QString t = it.cells.join(QStringLiteral(" | ")).simplified();
            if (!t.isEmpty())
                pdf_dict_put_text_string(c, a, PDF_NAME(Contents), t.toUtf8().constData());
            break;
        }
        default: pdf_dict_put(c, a, PDF_NAME(Subtype), PDF_NAME(Stamp));
        }
        pdf_obj *ap = pdf_dict_put_dict(c, a, PDF_NAME(AP), 1);
        pdf_dict_put_drop(c, ap, PDF_NAME(N), appearance(it, inv));
        putStr(a, "NBItem", QCborValue(it.toCbor()).toCbor());
        return pdf_add_object_drop(c, doc, a);
    }

    // Hintergrund (Linien usw.) als Inhaltsstrom in PDF-Koordinaten der Seite
    QByteArray background(const DrawOps &ops, const QTransform &inv)
    {
        QByteArray s = "q\n";
        mat(s, inv);
        pdf_obj *dummy = pdf_new_dict(c, doc, 1); // Vorlagen sind deckend, brauchen keine Ressourcen
        emitOps(s, dummy, ops, 1, false, nullptr);
        pdf_drop_obj(c, dummy);
        return s + "Q\n";
    }

    void writePage(pdf_obj *page, const PageState &st, bool fromPrimary, bool flatten)
    {
        const PdfPageInfo *in = st.src ? &st.src->info(st.srcPage) : nullptr;
        if (st.marked)
            pdf_dict_puts_drop(c, page, "NBMark", pdf_new_text_string(c, st.mark.toUtf8().constData()));
        else
            pdf_dict_dels(c, page, "NBMark");
        if (!fromPrimary) // eingefügt: hier nur noch ein Bild der endlosen Fläche
            pdf_dict_dels(c, page, "NBWorld");

        // --- Seiteninhalt
        if (st.blank) {
            const bool keep = fromPrimary && in && in->blank && in->tpl == st.tpl && in->size == st.size && st.rot == 0;
            if (!keep) {
                const fz_rect box = fz_make_rect(0, 0, float(st.size.width()), float(st.size.height()));
                pdf_dict_put_rect(c, page, PDF_NAME(MediaBox), box);
                pdf_dict_del(c, page, PDF_NAME(CropBox));
                pdf_dict_put_int(c, page, PDF_NAME(Rotate), 0);
                pdf_dict_put_dict(c, page, PDF_NAME(Resources), 1);
                const QTransform inv(1, 0, 0, -1, 0, st.size.height());
                pdf_obj *cont = addStream(background(st.tpl.ops(st.baseRect()), inv));
                pdf_dict_put(c, page, PDF_NAME(Contents), cont);
                pdf_obj *mark = pdf_new_dict(c, doc, 2);
                pdf_dict_puts(c, mark, "C", cont);
                putStr(mark, "Tpl", st.tpl.toJson());
                pdf_dict_puts_drop(c, page, "NBBlank", mark);
                pdf_drop_obj(c, cont);
            }
        } else if (st.rot) {
            const int r = pdf_to_int(c, pdf_dict_get_inheritable(c, page, PDF_NAME(Rotate)));
            pdf_dict_put_int(c, page, PDF_NAME(Rotate), ((r + st.rot) % 360 + 360) % 360);
        }

        fz_rect box;
        fz_matrix fm;
        pdf_page_obj_transform(c, page, &box, &fm);
        const fz_rect vb = fz_transform_rect(box, fm);
        const QTransform inv = (fromFz(fm) * QTransform::fromTranslate(-vb.x0, -vb.y0)).inverted();
        toPdf << inv;

        // --- Verbreiterung
        if (st.ext.any()) {
            pdf_obj *orig = pdf_dict_get(c, page, PDF_NAME(Contents));
            pdf_obj *mark = pdf_new_dict(c, doc, 10);
            if (orig)
                pdf_dict_puts(c, mark, "C", orig);
            pdf_dict_puts(c, mark, "Box", pdf_dict_get_inheritable(c, page, PDF_NAME(MediaBox)));
            if (pdf_obj *crop = pdf_dict_get_inheritable(c, page, PDF_NAME(CropBox)))
                pdf_dict_puts(c, mark, "Crop", crop);
            pdf_obj *e = pdf_new_array(c, doc, 4);
            for (double v : {st.ext.l, st.ext.t, st.ext.r, st.ext.b})
                pdf_array_push_real(c, e, v);
            pdf_dict_puts_drop(c, mark, "E", e);
            putStr(mark, "Tpl", st.ext.tpl.toJson());
            pdf_dict_puts_drop(c, mark, "Rot", pdf_new_int(c, pdf_to_int(c, pdf_dict_get_inheritable(c, page, PDF_NAME(Rotate)))));

            // Der Inhalt wird auf die alte Fläche beschnitten, damit nichts Verstecktes auftaucht
            const QRectF ob = fromFz(box);
            QByteArray head = "q\n";
            num(head, ob.x());
            num(head, ob.y());
            num(head, ob.width());
            num(head, ob.height());
            head += "re W n\nq\n";
            PageState bg = st;
            bg.blank = false; // nur Erweiterung
            DrawOps ops;
            for (const QRectF &r : extensionRects(st))
                ops += st.ext.tpl.ops(r);
            const DrawOps all = backgroundOps(bg);
            pdf_obj *h = addStream(head), *f = addStream("\nQ\nQ\n" + background(st.blank ? ops : all, inv));
            pdf_obj *arr = pdf_new_array(c, doc, 4);
            pdf_array_push(c, arr, h);
            if (pdf_is_array(c, orig))
                for (int i = 0; i < pdf_array_len(c, orig); ++i)
                    pdf_array_push(c, arr, pdf_array_get(c, orig, i));
            else if (orig)
                pdf_array_push(c, arr, orig);
            pdf_array_push(c, arr, f);
            pdf_dict_puts(c, mark, "H", h);
            pdf_dict_puts(c, mark, "F", f);
            pdf_drop_obj(c, h);
            pdf_drop_obj(c, f);
            const fz_rect nb = toFz(inv.mapRect(st.rect()));
            pdf_dict_put_drop(c, page, PDF_NAME(Contents), arr);
            pdf_dict_put_rect(c, page, PDF_NAME(MediaBox), nb);
            pdf_dict_put_rect(c, page, PDF_NAME(CropBox), nb);
            pdf_dict_puts(c, mark, "New", pdf_dict_get(c, page, PDF_NAME(MediaBox)));
            pdf_dict_puts_drop(c, page, "NBExt", mark);
        }

        // --- Objekte
        if (st.items.isEmpty())
            return;
        if (flatten) {
            pdf_obj *res = pdf_dict_get_inheritable(c, page, PDF_NAME(Resources));
            res = res ? pdf_copy_dict(c, res) : pdf_new_dict(c, doc, 2);
            pdf_obj *xo = pdf_dict_get(c, res, PDF_NAME(XObject));
            xo = xo ? pdf_copy_dict(c, xo) : pdf_new_dict(c, doc, 4);
            QByteArray s = "\nq\n";
            int k = 0;
            for (const ItemPtr &it : st.items) {
                QByteArray name;
                do
                    name = "NBF" + QByteArray::number(k++);
                while (pdf_dict_gets(c, xo, name.constData()));
                pdf_dict_puts_drop(c, xo, name.constData(), appearance(*it, inv));
                s += "/" + name + " Do\n";
            }
            s += "Q\n";
            pdf_dict_put_drop(c, res, PDF_NAME(XObject), xo);
            pdf_dict_put_drop(c, page, PDF_NAME(Resources), res);
            pdf_obj *orig = pdf_dict_get(c, page, PDF_NAME(Contents));
            pdf_obj *arr = pdf_new_array(c, doc, 4);
            pdf_array_push_drop(c, arr, addStream("q\n"));
            if (pdf_is_array(c, orig))
                for (int i = 0; i < pdf_array_len(c, orig); ++i)
                    pdf_array_push(c, arr, pdf_array_get(c, orig, i));
            else if (orig)
                pdf_array_push(c, arr, orig);
            pdf_array_push_drop(c, arr, addStream("\nQ" + s));
            pdf_dict_put_drop(c, page, PDF_NAME(Contents), arr);
            // Ab jetzt eine gewöhnliche Seite
            pdf_dict_dels(c, page, "NBExt");
            pdf_dict_dels(c, page, "NBBlank");
            return;
        }

        // Unveränderte Annotationen aus der Originaldatei weiterverwenden
        QHash<const Item *, QPair<int, int>> reuse; // Item -> (Objektnummer, Position in der Gruppe)
        if (fromPrimary && in && st.rot == 0)
            for (auto it = in->annotItems.cbegin(); it != in->annotItems.cend(); ++it)
                for (int i = 0; i < it.value().size(); ++i)
                    reuse.insert(it.value()[i].get(), {it.key(), i});
        pdf_obj *annots = pdf_dict_get(c, page, PDF_NAME(Annots));
        annots = annots ? pdf_copy_array(c, annots) : pdf_new_array(c, doc, st.items.size());
        for (int i = 0; i < st.items.size(); ++i) {
            const auto r = reuse.constFind(st.items[i].get());
            if (r != reuse.constEnd() && r->second == 0) {
                const ItemList &group = in->annotItems[r->first];
                bool whole = i + group.size() <= st.items.size();
                for (int k = 0; whole && k < group.size(); ++k)
                    whole = st.items[i + k] == group[k];
                if (whole) {
                    pdf_array_push_drop(c, annots, pdf_new_indirect(c, doc, r->first, 0));
                    i += group.size() - 1;
                    continue;
                }
            }
            pdf_array_push_drop(c, annots, annotation(*st.items[i], inv, page));
        }
        pdf_dict_put_drop(c, page, PDF_NAME(Annots), annots);
    }

    // Fremde Annotationen einer Seite aus einer anderen Datei mitnehmen
    void graftForeignAnnots(PdfSource *s, pdf_obj *srcPage, pdf_obj *page)
    {
        pdf_obj *src = pdf_dict_get(c, srcPage, PDF_NAME(Annots));
        const int n = pdf_array_len(c, src);
        if (n == 0)
            return;
        pdf_obj *dst = pdf_new_array(c, doc, n);
        for (int i = 0; i < n; ++i) {
            pdf_obj *a = pdf_array_get(c, src, i), *sub = pdf_dict_get(c, a, PDF_NAME(Subtype));
            if (pdf_name_eq(c, sub, PDF_NAME(Popup)) || pdf_name_eq(c, sub, PDF_NAME(Widget)))
                continue;
            if (pdf_name_eq(c, sub, PDF_NAME(Link)) && !pdf_dict_getl(c, a, PDF_NAME(A), PDF_NAME(URI), nullptr))
                continue; // Sprungziele gelten nur in der alten Datei
            pdf_obj *cp = pdf_copy_dict(c, a);
            for (const char *k : {"P", "Popup", "Parent", "IRT", "StructParent"})
                pdf_dict_dels(c, cp, k);
            pdf_obj *g = pdf_graft_mapped_object(c, mapFor(s), cp);
            pdf_drop_obj(c, cp);
            pdf_array_push_drop(c, dst, pdf_add_object_drop(c, doc, g));
        }
        pdf_dict_put_drop(c, page, PDF_NAME(Annots), dst);
    }

    // Verzeichnis für andere Programme: unsere Lesezeichen und die Einträge eingefügter PDFs
    void writeOutline(const DocState &st, const QVector<pdf_obj *> &pages)
    {
        if (toc::hasOutline(st)) {
            QVector<OutlineNode> more;
            for (const TocEntry &e : toc::outline(st, true))
                more << OutlineNode{e.title, e.level, pages[e.page], toPdf[e.page].map(QPointF(0, e.y)).y(), st.pages[e.page]->rot != 0};
            appendOutline(c, doc, more);
        }
        QVector<OutlineNode> marks;
        for (int i = 0; i < st.pages.size(); ++i)
            if (st.pages[i]->marked)
                marks << OutlineNode{markName(*st.pages[i], i), 0, pages[i]};
        writeMarks(c, doc, lang::t("Lesezeichen"), marks);
    }

    // Endlose Fläche: Die Seite zeigt alles im Überblick, für andere Programme und die Startseite.
    // Daneben liegt die Fläche selbst, samt allem, was auf der Seite zu klein ist.
    QByteArray runEndless(const DocState &st, const WriteOptions &opt)
    {
        const inf::World &w = *st.world;
        const inf::Overview o = inf::overview(w);
        doc = pdf_create_document(c);
        pdf_obj *res = pdf_new_dict(c, doc, 4);
        QByteArray s;
        colorOp(s, w.paper.paper, false);
        s += "0 0 ";
        pt(s, QPointF(o.size.width(), o.size.height()));
        s += "re f\nq\n";
        const QTransform inv(1, 0, 0, -1, o.size.width() / 2, o.size.height() / 2);
        mat(s, inv);
        int k = 0;
        const auto form = [&](const Item &it) {
            const QByteArray name = "F" + QByteArray::number(k++);
            pdf_dict_puts_drop(c, xobjects(res), name.constData(), appearance(it, {}));
            s += "/" + name + " Do\n";
        };
        if (o.heavy) {
            constexpr double kSharp = 2.6;
            Item it;
            it.type = ItemType::Image;
            it.image = QImage((o.size * kSharp).toSize(), QImage::Format_RGB32);
            it.image.fill(w.paper.paper);
            it.rect = QRectF(QPointF(-o.size.width() / 2, -o.size.height() / 2), o.size);
            QPainter p(&it.image);
            p.setRenderHint(QPainter::Antialiasing);
            p.scale(kSharp, kSharp);
            p.translate(-it.rect.topLeft());
            inf::paint(p, o.shown);
            p.end();
            form(*finalize(it));
        } else {
            qsizetype at = 0;
            const auto specks = [&](qsizetype upTo) {
                for (; at < o.shown.specks.size() && o.shown.specks[at].before <= upTo; ++at) {
                    const Endless::Speck &d = o.shown.specks[at];
                    DrawOp op;
                    op.color = QColor::fromRgba(d.color);
                    op.path.addRect(QRectF(d.x, d.y, d.w, d.h));
                    emitOps(s, res, {op}, 1, false, nullptr);
                }
            };
            for (qsizetype i = 0; i < o.shown.items.size(); ++i) {
                specks(i);
                const Item &it = *o.shown.items[i];
                if (it.type == ItemType::Image)
                    form(it);
                else
                    emitOps(s, res, it.ops, it.opacity, it.multiply(), &it);
            }
            specks(o.shown.items.size());
        }
        s += "Q\n";
        fz_buffer *buf = buffer(s);
        pdf_obj *page = pdf_add_page(c, doc, fz_make_rect(0, 0, float(o.size.width()), float(o.size.height())), 0, res, buf);
        pdf_insert_page(c, doc, -1, page);
        fz_drop_buffer(c, buf);
        pdf_drop_obj(c, res);
        if (!opt.flattenAll) {
            const inf::Stored all = inf::pack(w, st.view ? *st.view : inf::Frame());
            pdf_obj *d = pdf_dict_puts_dict(c, page, "NBWorld", 4);
            pdf_dict_puts_drop(c, d, "V", pdf_new_int(c, 1));
            pdf_dict_puts_drop(c, d, "M", addStream(all.head));
            pdf_obj *chunks = pdf_new_array(c, doc, int(all.chunks.size()));
            for (const QByteArray &b : all.chunks) {
                pdf_obj *how = pdf_new_dict(c, doc, 1);
                pdf_dict_put(c, how, PDF_NAME(Filter), PDF_NAME(FlateDecode));
                fz_buffer *raw = buffer(b);
                pdf_array_push_drop(c, chunks, pdf_add_stream(c, doc, raw, how, 1));
                fz_drop_buffer(c, raw);
                pdf_drop_obj(c, how);
            }
            pdf_dict_puts_drop(c, d, "C", chunks);
            pdf_obj *blobs = pdf_new_array(c, doc, int(all.blobs.size()) * 2);
            for (auto b = all.blobs.cbegin(); b != all.blobs.cend(); ++b) {
                pdf_array_push_drop(c, blobs, pdf_new_string(c, b.key().constData(), size_t(b.key().size())));
                pdf_array_push_drop(c, blobs, addStream(b.value()));
            }
            pdf_dict_puts_drop(c, d, "B", blobs);
        }
        pdf_drop_obj(c, page);
        return finished(nullptr, w.created);
    }

    QByteArray run(const DocState &st, const WriteOptions &opt)
    {
        if (st.world)
            return runEndless(st, opt);
        PdfSource *prim = st.primary.get();
        if (prim) {
            doc = openMemory(c, prim->data());
            if (pdf_needs_password(c, doc))
                pdf_authenticate_password(c, doc, prim->password().toUtf8().constData());
            preparePdfLike(c, doc, *prim);
        } else {
            doc = pdf_create_document(c);
        }
        const int n0 = pdf_count_pages(c, doc);
        QVector<bool> used(n0, false);
        QVector<int> order;
        QVector<pdf_obj *> pages;
        QVector<bool> isPrim;
        int next = n0;

        for (const PagePtr &pp : st.pages) {
            const PageState &p = *pp;
            pdf_obj *obj = nullptr;
            bool primaryPage = false;
            if (p.src && p.src.get() == prim && p.srcPage < n0) {
                primaryPage = true;
                if (!used[p.srcPage]) {
                    used[p.srcPage] = true;
                    order << p.srcPage;
                    obj = pdf_keep_obj(c, pdf_lookup_page_obj(c, doc, p.srcPage));
                } else {
                    // Kopie einer Seite: eigenes Seitenobjekt, gemeinsame Ressourcen.
                    // Der erste Durchlauf hat das Original evtl. schon verändert, daher frisch grafen.
                    primaryPage = false;
                }
            }
            if (!obj) {
                if (p.src && !p.blank) {
                    QMutexLocker lock(&p.src->mutex());
                    pdf_graft_mapped_page(c, mapFor(p.src.get()), -1, p.src->doc(), p.srcPage);
                    obj = pdf_keep_obj(c, pdf_lookup_page_obj(c, doc, next));
                    graftForeignAnnots(p.src.get(), pdf_lookup_page_obj(c, p.src->doc(), p.srcPage), obj);
                } else {
                    fz_buffer *empty = fz_new_buffer(c, 8);
                    pdf_obj *res = pdf_new_dict(c, doc, 1);
                    obj = pdf_add_page(c, doc, fz_make_rect(0, 0, float(p.size.width()), float(p.size.height())), 0, res, empty);
                    pdf_insert_page(c, doc, -1, obj);
                    pdf_drop_obj(c, res);
                    fz_drop_buffer(c, empty);
                }
                order << next++;
            }
            pages << obj;
            isPrim << primaryPage;
        }
        for (int i = 0; i < pages.size(); ++i) {
            const PageState &p = *st.pages[i];
            writePage(pages[i], p, isPrim[i], opt.flattenAll || opt.flattenPages.contains(p.id));
        }

        bool identity = order.size() == next;
        for (int i = 0; identity && i < order.size(); ++i)
            identity = order[i] == i;
        if (!identity)
            pdf_rearrange_pages(c, doc, int(order.size()), order.constData(), PDF_CLEAN_STRUCTURE_KEEP);
        writeOutline(st, pages);
        for (pdf_obj *o : std::as_const(pages))
            pdf_drop_obj(c, o);

        if (opt.flattenAll) {
            pdf_bake_document(c, doc, 1, 1);
            for (int i = 0; i < pdf_count_pages(c, doc); ++i) {
                pdf_obj *pg = pdf_lookup_page_obj(c, doc, i);
                pdf_dict_dels(c, pg, "NBExt");
                pdf_dict_dels(c, pg, "NBBlank");
                pdf_dict_dels(c, pg, "NBWorld");
            }
        }
        return finished(prim);
    }

    // Eigenschaften eintragen und schreiben. created: Sekunden seit 1970, 0 = jetzt
    QByteArray finished(PdfSource *prim, int64_t created = 0)
    {
        if (!prim || prim->createdByUs())
            pdf_dict_puts(c, pdf_dict_get(c, pdf_trailer(c, doc), PDF_NAME(Root)), "NBCreated", PDF_TRUE);
        pdf_dict_puts(c, pdf_dict_get(c, pdf_trailer(c, doc), PDF_NAME(Root)), "NBTouched", PDF_TRUE);

        // „Geändert am“ in den Dokumenteigenschaften, das zeigen PDF-Programme an
        const int64_t now = QDateTime::currentSecsSinceEpoch();
        pdf_obj *info = pdf_dict_get(c, pdf_trailer(c, doc), PDF_NAME(Info));
        if (!pdf_is_dict(c, info)) {
            info = pdf_dict_put_dict(c, pdf_trailer(c, doc), PDF_NAME(Info), 2);
            if (!prim)
                pdf_dict_put_date(c, info, PDF_NAME(CreationDate), created ? created : now);
        }
        pdf_dict_put_date(c, info, PDF_NAME(ModDate), now);

        fz_buffer *buf = fz_new_buffer(c, prim ? size_t(prim->data().size()) + (1 << 20) : 1 << 20);
        fz_output *out = fz_new_output_with_buffer(c, buf);
        pdf_write_options wo = pdf_default_write_options;
        wo.do_garbage = 1;
        wo.do_compress = 1;
        wo.do_compress_images = 1;
        wo.do_compress_fonts = 1;
        wo.do_use_objstms = 1;
        wo.do_encrypt = PDF_ENCRYPT_KEEP;
        pdf_write_document(c, doc, out, &wo);
        fz_close_output(c, out);
        const QByteArray bytes = toBytes(c, buf);
        fz_drop_output(c, out);
        fz_drop_buffer(c, buf);
        return bytes;
    }
};

} // namespace

QByteArray writePdf(const DocState &state, const WriteOptions &opt, QString *error)
{
    if (state.pages.isEmpty()) {
        if (error)
            *error = lang::t("Das Dokument hat keine Seiten.");
        return {};
    }
    fz_context *c = ctx();
    Writer w(c);
    QByteArray out;
    QString err;
    if (!guarded(c, [&] { out = w.run(state, opt); }, &err)) {
        if (error)
            *error = err;
        return {};
    }
    return out;
}
