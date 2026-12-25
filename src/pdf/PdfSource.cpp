#include "PdfSource.h"

#include "Fz.h"
#include "PdfPrepare.h"
#include "core/Language.h"
#include "infinity/World.h"

#include <QMutexLocker>
#include <cmath>
#include <limits>

using namespace fzx;

// ---------------------------------------------------------------- Text

int TextPage::nearestChar(const QPointF &p, double maxDist) const
{
    int best = -1;
    double bd = maxDist;
    for (int i = 0; i < rects.size(); ++i) {
        const QRectF &r = rects[i];
        if (r.isEmpty())
            continue;
        const double dx = std::max({r.left() - p.x(), 0.0, p.x() - r.right()});
        const double dy = std::max({r.top() - p.y(), 0.0, p.y() - r.bottom()});
        const double d = std::hypot(dx, dy * 2.5); // in der Zeile bleiben
        if (d < bd) {
            bd = d;
            best = i;
        }
    }
    return best;
}

QVector<QRectF> TextPage::quads(int from, int to) const
{
    QVector<QRectF> out;
    if (from > to)
        std::swap(from, to);
    int cur = -1;
    for (int i = std::max(from, 0); i <= to && i < rects.size(); ++i) {
        if (rects[i].isEmpty())
            continue;
        // große Lücken (Spalten) trennen die Markierung
        if (line[i] == cur && rects[i].left() - out.last().right() < rects[i].height() * 3)
            out.last() = out.last().united(rects[i]);
        else
            out << rects[i];
        cur = line[i];
    }
    return out;
}

QString searchable(const QString &text, QVector<int> *index)
{
    QString hay;
    hay.reserve(text.size());
    for (int i = 0; i < text.size(); ++i) {
        const QChar c = text[i];
        if (c == u'-' && i + 1 < text.size() && text[i + 1] == u'\n' && i > 0 && text[i - 1].isLetter()) {
            ++i;
            continue;
        }
        const bool sp = c.isSpace();
        if (sp && !hay.isEmpty() && hay.back() == u' ')
            continue;
        hay += sp ? QChar(u' ') : c;
        if (index)
            *index << i;
    }
    return hay;
}

QVector<QPair<int, int>> TextPage::find(const QString &needleIn) const
{
    QVector<QPair<int, int>> out;
    const QString needle = needleIn.simplified();
    if (needle.isEmpty())
        return out;
    QVector<int> idx;
    const QString hay = searchable(text, &idx);
    for (qsizetype p = 0; (p = hay.indexOf(needle, p, Qt::CaseInsensitive)) >= 0; p += needle.size())
        out << qMakePair(idx[p], idx[p + needle.size() - 1]);
    return out;
}

QPair<int, int> TextPage::wordAt(int i) const
{
    int a = i, b = i;
    auto w = [&](int k) { return k >= 0 && k < text.size() && (text[k].isLetterOrNumber() || text[k] == u'-'); };
    if (!w(i))
        return {i, i};
    while (w(a - 1))
        --a;
    while (w(b + 1))
        ++b;
    return {a, b};
}

// ---------------------------------------------------------------- Öffnen

std::shared_ptr<PdfSource> PdfSource::open(const QByteArray &data, const QString &password, Status *status, QString *error)
{
    Status dummy;
    Status &st = status ? *status : dummy;
    st = Broken;
    fz_context *c = ctx();
    std::shared_ptr<PdfSource> s(new PdfSource);
    s->m_data = data;
    s->m_password = password;
    bool needPw = false;
    const QByteArray pw = password.toUtf8();
    const bool ok = guarded(c, [&] {
        s->m_doc = openMemory(c, s->m_data);
        if (pdf_needs_password(c, s->m_doc) && !pdf_authenticate_password(c, s->m_doc, pw.constData())) {
            needPw = true;
            return;
        }
        pdf_obj *root = pdf_dict_get(c, pdf_trailer(c, s->m_doc), PDF_NAME(Root));
        s->m_createdByUs = pdf_to_bool(c, pdf_dict_gets(c, root, "NBCreated"));
        s->m_touchedByUs = pdf_to_bool(c, pdf_dict_gets(c, root, "NBTouched"));
        s->m_signed = pdf_to_int(c, pdf_dict_gets(c, pdf_dict_get(c, root, PDF_NAME(AcroForm)), "SigFlags")) & 1;
        if (pdf_count_pages(c, s->m_doc) == 1)
            s->readWorld(pdf_dict_gets(c, pdf_lookup_page_obj(c, s->m_doc, 0), "NBWorld"));
        preparePdf(c, s->m_doc, s->m_pages);
    }, error);
    if (needPw) {
        st = NeedsPassword;
        return nullptr;
    }
    if (!ok || s->m_pages.isEmpty()) {
        if (error && error->isEmpty())
            *error = lang::t("Die Datei enthält keine Seiten.");
        return nullptr;
    }
    st = Ok;
    return s;
}

void PdfSource::readWorld(pdf_obj *d)
{
    fz_context *c = ctx();
    if (!pdf_is_dict(c, d) || pdf_to_int(c, pdf_dict_gets(c, d, "V")) != 1)
        return;
    const auto stream = [&](pdf_obj *o) {
        QByteArray r;
        fz_buffer *b = nullptr;
        if (guarded(c, [&] { b = pdf_load_stream(c, o); })) {
            r = toBytes(c, b);
            fz_drop_buffer(c, b);
        }
        return r;
    };
    inf::Stored all;
    all.head = stream(pdf_dict_gets(c, d, "M"));
    pdf_obj *chunks = pdf_dict_gets(c, d, "C"), *blobs = pdf_dict_gets(c, d, "B");
    for (int i = 0; i < pdf_array_len(c, chunks); ++i)
        all.chunks << stream(pdf_array_get(c, chunks, i));
    for (int i = 0; i + 1 < pdf_array_len(c, blobs); i += 2) {
        size_t n = 0;
        const char *name = pdf_to_string(c, pdf_array_get(c, blobs, i), &n);
        all.blobs.insert(QByteArray(name, qsizetype(n)), stream(pdf_array_get(c, blobs, i + 1)));
    }
    inf::Frame view;
    m_world = inf::unpack(all, view);
    m_view = std::make_shared<const inf::Frame>(view);
}

PdfSource::~PdfSource()
{
    fz_context *c = ctx();
    for (auto &l : m_lists)
        fz_drop_display_list(c, l.list);
    if (m_doc)
        pdf_drop_document(c, m_doc);
}

DocState PdfSource::stateFor(const std::shared_ptr<PdfSource> &src)
{
    DocState st;
    st.primary = src;
    st.world = src->m_world;
    st.view = src->m_view;
    st.pages.reserve(src->pageCount());
    for (int i = 0; i < src->pageCount(); ++i) {
        const PdfPageInfo &in = src->info(i);
        PageState p;
        p.id = newPageId();
        p.src = src;
        p.srcPage = i;
        p.blank = in.blank;
        p.tpl = in.tpl;
        p.size = in.size;
        p.ext = in.ext;
        p.items = in.items;
        p.marked = in.marked;
        p.mark = in.mark;
        st.pages << std::make_shared<const PageState>(std::move(p));
    }
    return st;
}

QTransform PdfSource::rotation(const QSizeF &s, int rot)
{
    switch (((rot % 360) + 360) % 360) {
    case 90:  return QTransform(0, 1, -1, 0, s.height(), 0);
    case 180: return QTransform(-1, 0, 0, -1, s.width(), s.height());
    case 270: return QTransform(0, -1, 1, 0, 0, s.width());
    default:  return {};
    }
}

// ---------------------------------------------------------------- Rendern

fz_display_list *PdfSource::displayList(int page)
{
    fz_context *c = ctx();
    QMutexLocker lock(&m_mutex);
    for (auto it = m_lists.begin(); it != m_lists.end(); ++it)
        if (it->page == page) {
            m_lists.splice(m_lists.begin(), m_lists, it);
            return fz_keep_display_list(c, m_lists.front().list);
        }
    fz_display_list *list = nullptr;
    pdf_page *pg = nullptr;
    fz_device *dev = nullptr;
    fz_var(list);
    fz_var(pg);
    fz_var(dev);
    fz_try(c)
    {
        pg = pdf_load_page(c, m_doc, page);
        const fz_rect b = pdf_bound_page(c, pg, FZ_CROP_BOX);
        const fz_matrix m = fz_translate(-b.x0, -b.y0);
        list = fz_new_display_list(c, fz_make_rect(0, 0, b.x1 - b.x0, b.y1 - b.y0));
        dev = fz_new_list_device(c, list);
        // Fehler im Inhalt sollen nicht verhindern, dass der Rest erscheint
        fz_try(c) { pdf_run_page_contents(c, pg, dev, m, nullptr); }
        fz_catch(c) { fz_ignore_error(c); }
        fz_try(c)
        {
            pdf_run_page_annots(c, pg, dev, m, nullptr);
            pdf_run_page_widgets(c, pg, dev, m, nullptr);
        }
        fz_catch(c) { fz_ignore_error(c); }
        fz_close_device(c, dev);
    }
    fz_always(c)
    {
        fz_drop_device(c, dev);
        pdf_drop_page(c, pg);
    }
    fz_catch(c)
    {
        fz_ignore_error(c);
        fz_drop_display_list(c, list);
        list = nullptr;
    }
    if (!list)
        return nullptr;
    m_lists.push_front({page, list});
    while (m_lists.size() > 24) {
        fz_drop_display_list(c, m_lists.back().list);
        m_lists.pop_back();
    }
    return fz_keep_display_list(c, list);
}

QImage PdfSource::render(int page, double scale, const QRect &dev, int rot, const std::atomic_bool *cancel)
{
    QImage img(dev.size(), kPaperFormat);
    img.fill(Qt::white);
    if (page < 0 || page >= m_pages.size() || m_pages[page].blank || dev.isEmpty())
        return img;
    if (cancel && *cancel)
        return img;
    fz_display_list *list = displayList(page);
    if (!list)
        return img;
    fz_context *c = ctx();
    const QTransform t = rotation(m_pages[page].size, rot) * QTransform::fromScale(scale, scale) *
                         QTransform::fromTranslate(-dev.x(), -dev.y());
    const QRectF pageDev = t.mapRect(QRectF(QPointF(0, 0), m_pages[page].size));
    fz_pixmap *pix = nullptr;
    fz_device *d = nullptr;
    fz_var(pix);
    fz_var(d);
    fz_try(c)
    {
        pix = fz_new_pixmap_with_data(c, kPaperFormat == QImage::Format_RGB32 ? fz_device_bgr(c) : fz_device_rgb(c), img.width(), img.height(), nullptr, 1, int(img.bytesPerLine()), img.bits());
        const fz_irect clip = fz_round_rect(toFz(pageDev));
        d = fz_new_draw_device_with_bbox(c, fz_identity, pix, &clip);
        fz_run_display_list(c, list, d, toFz(t), fz_make_rect(0, 0, float(img.width()), float(img.height())), nullptr);
        fz_close_device(c, d);
    }
    fz_always(c)
    {
        fz_drop_device(c, d);
        fz_drop_pixmap(c, pix);
        fz_drop_display_list(c, list);
    }
    fz_catch(c) { fz_ignore_error(c); }
    return img;
}

std::shared_ptr<const TextPage> PdfSource::text(int page, int rot)
{
    static const auto empty = std::make_shared<const TextPage>();
    if (page < 0 || page >= m_pages.size() || m_pages[page].blank)
        return empty;
    {
        QMutexLocker lock(&m_mutex);
        if (rot == 0 && m_text.contains(page))
            return m_text[page];
    }
    fz_display_list *list = displayList(page);
    if (!list)
        return empty;
    fz_context *c = ctx();
    auto out = std::make_shared<TextPage>();
    fz_stext_page *tp = nullptr;
    fz_var(tp);
    fz_try(c)
    {
        fz_stext_options opt = {};
        tp = fz_new_stext_page_from_display_list(c, list, &opt);
        const QTransform rt = rotation(m_pages[page].size, rot);
        const QRectF vis(QPointF(0, 0), m_pages[page].size);
        int lineNo = 0;
        for (fz_stext_block *b = tp->first_block; b; b = b->next) {
            if (b->type != FZ_STEXT_BLOCK_TEXT)
                continue;
            for (fz_stext_line *l = b->u.t.first_line; l; l = l->next) {
                bool any = false;
                for (fz_stext_char *ch = l->first_char; ch; ch = ch->next) {
                    const QRectF r = fromFz(fz_rect_from_quad(ch->quad));
                    if (!vis.intersects(r))
                        continue;
                    const char32_t u = char32_t(ch->c);
                    for (const QChar q : QString::fromUcs4(&u, 1)) {
                        out->text += q;
                        out->rects << rt.mapRect(r);
                        out->line << lineNo;
                    }
                    any = true;
                }
                if (any) {
                    out->text += u'\n';
                    out->rects << QRectF();
                    out->line << lineNo;
                    ++lineNo;
                }
            }
        }
    }
    fz_always(c)
    {
        fz_drop_stext_page(c, tp);
        fz_drop_display_list(c, list);
    }
    fz_catch(c) { fz_ignore_error(c); }
    if (rot == 0) {
        QMutexLocker lock(&m_mutex);
        if (m_text.size() > 400)
            m_text.clear();
        m_text.insert(page, out);
    }
    return out;
}

QVector<PageLink> PdfSource::links(int page, int rot)
{
    QVector<PageLink> out;
    if (page < 0 || page >= m_pages.size())
        return out;
    fz_context *c = ctx();
    QMutexLocker lock(&m_mutex);
    pdf_page *pg = nullptr;
    fz_link *ls = nullptr;
    fz_var(pg);
    fz_var(ls);
    fz_try(c)
    {
        pg = pdf_load_page(c, m_doc, page);
        ls = pdf_load_links(c, pg);
        const QTransform rt = rotation(m_pages[page].size, rot);
        for (fz_link *l = ls; l; l = l->next) {
            PageLink pl;
            pl.rect = rt.mapRect(fromFz(l->rect));
            if (fz_is_external_link(c, l->uri)) {
                pl.uri = QString::fromUtf8(l->uri);
            } else {
                float x = 0, y = 0;
                const fz_location loc = fz_resolve_link(c, &m_doc->super, l->uri, &x, &y);
                pl.page = fz_page_number_from_location(c, &m_doc->super, loc);
                pl.y = std::isfinite(y) ? y : 0;
            }
            out << pl;
        }
    }
    fz_always(c)
    {
        fz_drop_link(c, ls);
        pdf_drop_page(c, pg);
    }
    fz_catch(c) { fz_ignore_error(c); }
    return out;
}

QVector<OutlineEntry> PdfSource::outline()
{
    QMutexLocker lock(&m_mutex);
    if (m_outline)
        return *m_outline;
    QVector<OutlineEntry> out;
    fz_context *c = ctx();
    fz_outline *o = nullptr;
    fz_var(o);
    fz_try(c)
    {
        o = fz_load_outline(c, &m_doc->super);
        auto walk = [&](auto &&self, fz_outline *n, int level) -> void {
            for (; n && out.size() < 5000; n = n->next) {
                OutlineEntry e;
                e.title = QString::fromUtf8(n->title).simplified();
                e.level = level;
                e.page = fz_page_number_from_location(c, &m_doc->super, n->page);
                e.y = std::isfinite(n->y) ? n->y : 0;
                out << e;
                self(self, n->down, level + 1);
            }
        };
        walk(walk, o, 0);
    }
    fz_always(c) { fz_drop_outline(c, o); }
    fz_catch(c) { fz_ignore_error(c); }
    m_outline = out;
    return out;
}

static std::shared_ptr<LinePage> readLines(fz_context *c, pdf_document *doc, int page)
{
    auto out = std::make_shared<LinePage>();
    pdf_page *pg = nullptr;
    fz_stext_page *tp = nullptr;
    fz_device *dev = nullptr;
    fz_var(pg);
    fz_var(tp);
    fz_var(dev);
    fz_try(c)
    {
        pg = pdf_load_page(c, doc, page);
        const fz_rect b = pdf_bound_page(c, pg, FZ_CROP_BOX);
        out->size = QSizeF(b.x1 - b.x0, b.y1 - b.y0);
        fz_stext_options opt = {};
        tp = fz_new_stext_page(c, fz_make_rect(0, 0, b.x1 - b.x0, b.y1 - b.y0));
        dev = fz_new_stext_device(c, tp, &opt);
        fz_try(c) { pdf_run_page_contents(c, pg, dev, fz_translate(-b.x0, -b.y0), nullptr); }
        fz_catch(c) { fz_ignore_error(c); }
        fz_close_device(c, dev);
        const QRectF vis(QPointF(0, 0), out->size);
        for (fz_stext_block *bl = tp->first_block; bl; bl = bl->next) {
            if (bl->type != FZ_STEXT_BLOCK_TEXT)
                continue;
            for (fz_stext_line *l = bl->u.t.first_line; l; l = l->next) {
                if (l->wmode || std::abs(l->dir.y) > 0.1)
                    continue;
                TextLine t;
                int letters = 0, bold = 0;
                double size = 0;
                for (fz_stext_char *ch = l->first_char; ch; ch = ch->next) {
                    const QRectF r = fromFz(fz_rect_from_quad(ch->quad));
                    if (!vis.intersects(r))
                        continue;
                    const char32_t u = char32_t(ch->c);
                    t.text += QString::fromUcs4(&u, 1);
                    if (QChar::isSpace(u))
                        continue;
                    t.rect = t.rect.united(r);
                    ++letters;
                    size += ch->size;
                    if ((ch->flags & FZ_STEXT_BOLD) || (ch->font && fz_font_is_bold(c, ch->font)))
                        ++bold;
                }
                t.text = t.text.simplified();
                if (t.text.isEmpty())
                    continue;
                t.size = size / letters;
                t.bold = bold > letters * 0.7;
                // „1.2“ und der Titel dahinter kommen oft getrennt: dieselbe Zeile wieder zusammensetzen
                if (!out->lines.isEmpty()) {
                    TextLine &p = out->lines.last();
                    const double gap = t.rect.left() - p.rect.right();
                    if (std::abs(p.rect.bottom() - t.rect.bottom()) < 0.35 * t.size && gap > -1 && gap < 4 * t.size && std::abs(p.size - t.size) < 0.2 * t.size) {
                        const double a = p.text.size(), z = t.text.size();
                        p.size = (p.size * a + t.size * z) / (a + z);
                        p.bold = p.bold && t.bold;
                        p.text += u' ' + t.text;
                        p.rect = p.rect.united(t.rect);
                        continue;
                    }
                }
                out->lines << t;
            }
        }
    }
    fz_always(c)
    {
        fz_drop_device(c, dev);
        fz_drop_stext_page(c, tp);
        pdf_drop_page(c, pg);
    }
    fz_catch(c) { fz_ignore_error(c); }
    return out;
}

QVector<std::shared_ptr<const LinePage>> PdfSource::lines(const QVector<int> &pages, const std::function<bool()> &stop)
{
    QVector<std::shared_ptr<const LinePage>> out(pages.size());
    bool missing = false;
    {
        QMutexLocker lock(&m_mutex);
        for (int i = 0; i < pages.size(); ++i) {
            out[i] = m_lines.value(pages[i]);
            missing |= !out[i];
        }
    }
    if (!missing)
        return out;
    // Ein zweites, eigenes Dokument: So bleibt das Papier beim Lesen von hunderten Seiten flüssig
    fz_context *c = ctx();
    pdf_document *doc = nullptr;
    const QByteArray pw = m_password.toUtf8();
    if (guarded(c, [&] {
            doc = openMemory(c, m_data);
            if (pdf_needs_password(c, doc))
                pdf_authenticate_password(c, doc, pw.constData());
            preparePdfLike(c, doc, *this);
        }))
        for (int i = 0; i < pages.size(); ++i) {
            if (out[i])
                continue;
            if (stop && stop())
                break;
            out[i] = readLines(c, doc, pages[i]);
            QMutexLocker lock(&m_mutex);
            m_lines.insert(pages[i], out[i]);
        }
    pdf_drop_document(c, doc);
    return out;
}

// ---------------------------------------------------------------- Ausschnitte

QImage renderClip(const Item &it, double pxPerPt, int maxSide)
{
    if (!it.clipSrc || it.clipRect.isEmpty())
        return {};
    const double k = std::min({pxPerPt, maxSide / it.clipRect.width(), maxSide / it.clipRect.height()});
    const QRect dev(qFloor(it.clipRect.x() * k), qFloor(it.clipRect.y() * k), std::max(1, qRound(it.clipRect.width() * k)),
                    std::max(1, qRound(it.clipRect.height() * k)));
    return it.clipSrc->render(it.clipPage, k, dev);
}

ItemPtr withClipPreview(const ItemPtr &item)
{
    Item it = *item;
    const double zoom = it.rect.width() / std::max(it.clipRect.width(), 0.1);
    it.image = renderClip(it, 3.0 * zoom, 2400);
    return finalize(std::move(it));
}

bool canCrop(const Item &it)
{
    return !it.rect.isEmpty() && (it.type == ItemType::Image ? !it.image.isNull() : it.type == ItemType::PdfClip && it.clipSrc && !it.clipRect.isEmpty());
}

static QRectF clipPageRect(const Item &it) { return {QPointF(0, 0), it.clipSrc->info(it.clipPage).size}; }

QRectF uncropped(const Item &it)
{
    QRectF c = it.crop;
    if (it.type == ItemType::PdfClip) {
        const QSizeF s = clipPageRect(it).size();
        c = QRectF(it.clipRect.x() / s.width(), it.clipRect.y() / s.height(), it.clipRect.width() / s.width(), it.clipRect.height() / s.height());
    }
    const double w = it.rect.width() / c.width(), h = it.rect.height() / c.height();
    return {it.rect.x() - c.x() * w, it.rect.y() - c.y() * h, w, h};
}

ItemPtr withCrop(const Item &src, const QRectF &rect)
{
    const QRectF all = uncropped(src), r = rect & all;
    if (r.isEmpty())
        return std::make_shared<const Item>(src);
    Item it = src;
    // Kleine Rechenreste am Rand glätten, damit „ganz“ auch wieder ganz heißt
    const auto part = [](double v) { return v < 1e-6 ? 0.0 : v > 1 - 1e-6 ? 1.0 : v; };
    const double x0 = part((r.left() - all.left()) / all.width()), x1 = part((r.right() - all.left()) / all.width());
    const double y0 = part((r.top() - all.top()) / all.height()), y1 = part((r.bottom() - all.top()) / all.height());
    const QRectF c(x0, y0, x1 - x0, y1 - y0);
    if (it.type == ItemType::PdfClip) {
        const QSizeF s = clipPageRect(it).size();
        it.clipRect = QRectF(c.x() * s.width(), c.y() * s.height(), c.width() * s.width(), c.height() * s.height());
    } else {
        it.crop = c;
    }
    return withRect(it, r);
}
