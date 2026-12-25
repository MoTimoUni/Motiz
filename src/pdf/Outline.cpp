#include "Outline.h"

#include <cstdlib>

namespace {

pdf_obj *outlines(fz_context *c, pdf_document *doc, bool create)
{
    pdf_obj *root = pdf_dict_get(c, pdf_trailer(c, doc), PDF_NAME(Root)), *out = pdf_dict_get(c, root, PDF_NAME(Outlines));
    if (!pdf_is_dict(c, out) && create) {
        out = pdf_add_new_dict(c, doc, 4);
        pdf_dict_put(c, out, PDF_NAME(Type), PDF_NAME(Outlines));
        pdf_dict_put_drop(c, root, PDF_NAME(Outlines), out);
        out = pdf_dict_get(c, root, PDF_NAME(Outlines));
    } else if (create && !pdf_is_indirect(c, out)) { // sonst enthielte sich der Baum über /Parent selbst
        pdf_dict_put_drop(c, root, PDF_NAME(Outlines), pdf_add_object(c, doc, out));
        out = pdf_dict_get(c, root, PDF_NAME(Outlines));
    }
    return pdf_is_dict(c, out) ? out : nullptr;
}

// Anzahl der sichtbaren Einträge neu zählen
void recount(fz_context *c, pdf_obj *out)
{
    int n = 0, guard = 0;
    for (pdf_obj *o = pdf_dict_get(c, out, PDF_NAME(First)); o && guard < 100000; o = pdf_dict_get(c, o, PDF_NAME(Next)), ++guard)
        n += 1 + std::max(0, pdf_dict_get_int(c, o, PDF_NAME(Count)));
    pdf_dict_put_int(c, out, PDF_NAME(Count), n);
}

// Baut die Einträge und hängt sie an parent, vorn oder hinten. open: aufgeklappt
QVector<pdf_obj *> build(fz_context *c, pdf_document *doc, pdf_obj *parent, const QVector<OutlineNode> &nodes, bool front, bool open)
{
    QVector<pdf_obj *> made, stack;
    for (const OutlineNode &n : nodes) {
        const int level = std::min<int>(n.level, stack.size());
        stack.resize(level);
        pdf_obj *up = level ? stack.last() : parent;
        pdf_obj *o = pdf_add_new_dict(c, doc, 6);
        pdf_dict_put_text_string(c, o, PDF_NAME(Title), n.title.toUtf8().constData());
        pdf_dict_put(c, o, PDF_NAME(Parent), up);
        if (n.page && pdf_is_indirect(c, n.page)) {
            pdf_obj *d = pdf_dict_put_array(c, o, PDF_NAME(Dest), 5);
            pdf_array_push(c, d, n.page);
            if (n.wholePage) {
                pdf_array_push(c, d, PDF_NAME(Fit));
            } else {
                pdf_array_push(c, d, PDF_NAME(XYZ));
                pdf_array_push(c, d, PDF_NULL);
                pdf_array_push_real(c, d, n.y);
                pdf_array_push(c, d, PDF_NULL);
            }
        }
        pdf_obj *last = pdf_dict_get(c, up, PDF_NAME(Last)), *first = pdf_dict_get(c, up, PDF_NAME(First));
        if (level == 0 && front && first) {
            pdf_dict_put(c, o, PDF_NAME(Next), first);
            pdf_dict_put(c, first, PDF_NAME(Prev), o);
            pdf_dict_put(c, up, PDF_NAME(First), o);
        } else {
            if (last) {
                pdf_dict_put(c, o, PDF_NAME(Prev), last);
                pdf_dict_put(c, last, PDF_NAME(Next), o);
            }
            if (!first)
                pdf_dict_put(c, up, PDF_NAME(First), o);
            pdf_dict_put(c, up, PDF_NAME(Last), o);
        }
        if (level) {
            const int k = std::abs(pdf_dict_get_int(c, up, PDF_NAME(Count))) + 1;
            pdf_dict_put_int(c, up, PDF_NAME(Count), open ? k : -k);
        }
        stack << o;
        made << o;
    }
    return made;
}

void drop(fz_context *c, const QVector<pdf_obj *> &l)
{
    for (pdf_obj *o : l)
        pdf_drop_obj(c, o);
}

} // namespace

void dropMarks(fz_context *c, pdf_document *doc)
{
    pdf_obj *out = outlines(c, doc, false);
    if (!out)
        return;
    bool any = false;
    pdf_obj *o = pdf_dict_get(c, out, PDF_NAME(First));
    for (int guard = 0; o && guard < 100000; ++guard) {
        pdf_obj *next = pdf_dict_get(c, o, PDF_NAME(Next)), *prev = pdf_dict_get(c, o, PDF_NAME(Prev));
        if (pdf_dict_gets(c, o, "NBMarks")) {
            any = true;
            next ? pdf_dict_put(c, prev ? prev : out, prev ? PDF_NAME(Next) : PDF_NAME(First), next)
                 : pdf_dict_del(c, prev ? prev : out, prev ? PDF_NAME(Next) : PDF_NAME(First));
            prev ? pdf_dict_put(c, next ? next : out, next ? PDF_NAME(Prev) : PDF_NAME(Last), prev)
                 : pdf_dict_del(c, next ? next : out, next ? PDF_NAME(Prev) : PDF_NAME(Last));
        }
        o = next;
    }
    if (!any)
        return;
    if (pdf_dict_get(c, out, PDF_NAME(First)))
        recount(c, out);
    else
        pdf_dict_del(c, pdf_dict_get(c, pdf_trailer(c, doc), PDF_NAME(Root)), PDF_NAME(Outlines));
}

void writeMarks(fz_context *c, pdf_document *doc, const QString &title, const QVector<OutlineNode> &marks)
{
    if (marks.isEmpty())
        return;
    QVector<OutlineNode> all{{title, 0, nullptr, 0, true}};
    for (OutlineNode n : marks) {
        n.level = 1;
        all << n;
    }
    pdf_obj *out = outlines(c, doc, true);
    const auto made = build(c, doc, out, all, true, true);
    pdf_dict_puts(c, made.first(), "NBMarks", PDF_TRUE);
    drop(c, made);
    recount(c, out);
}

void appendOutline(fz_context *c, pdf_document *doc, const QVector<OutlineNode> &nodes)
{
    if (nodes.isEmpty())
        return;
    pdf_obj *out = outlines(c, doc, true);
    drop(c, build(c, doc, out, nodes, false, false));
    recount(c, out);
}
