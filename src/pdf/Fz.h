#pragma once
// Dünne Hülle um MuPDF: ein Kontext pro Thread und Fehlerbehandlung.

#include <QByteArray>
#include <QRectF>
#include <QString>
#include <QTransform>

#include <mupdf/fitz.h>
#include <mupdf/pdf.h>

namespace fzx {

// Kontext des aktuellen Threads (Klon des globalen; wird beim Thread-Ende freigegeben)
fz_context *ctx();

// Führt f aus und fängt MuPDF-Fehler. MuPDF nutzt longjmp: In f sollten zwischen
// MuPDF-Aufrufen möglichst keine großen C++-Objekte leben, sie würden im Fehlerfall lecken.
template <class F>
bool guarded(fz_context *c, F &&f, QString *err = nullptr)
{
    volatile bool ok = true;
    fz_try(c)
    {
        f();
    }
    fz_catch(c)
    {
        ok = false;
        if (err)
            *err = QString::fromUtf8(fz_caught_message(c));
        fz_ignore_error(c);
    }
    return ok;
}

inline fz_matrix toFz(const QTransform &t)
{
    return fz_make_matrix(float(t.m11()), float(t.m12()), float(t.m21()), float(t.m22()), float(t.dx()), float(t.dy()));
}
inline QTransform fromFz(const fz_matrix &m) { return QTransform(m.a, m.b, m.c, m.d, m.e, m.f); }
inline QRectF fromFz(const fz_rect &r) { return QRectF(QPointF(r.x0, r.y0), QPointF(r.x1, r.y1)); }
inline fz_rect toFz(const QRectF &r) { return fz_make_rect(float(r.left()), float(r.top()), float(r.right()), float(r.bottom())); }

inline QByteArray toBytes(fz_context *c, fz_buffer *b)
{
    unsigned char *d = nullptr;
    const size_t n = fz_buffer_storage(c, b, &d);
    return QByteArray(reinterpret_cast<const char *>(d), qsizetype(n));
}

// Öffnet ein Dokument aus dem Speicher; data muss länger leben als das Dokument.
pdf_document *openMemory(fz_context *c, const QByteArray &data);

} // namespace fzx
