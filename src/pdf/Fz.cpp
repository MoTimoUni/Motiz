#include "Fz.h"

#include <mutex>

namespace fzx {

static std::mutex g_locks[FZ_LOCK_MAX];

static void lockFn(void *, int n) { g_locks[n].lock(); }
static void unlockFn(void *, int n) { g_locks[n].unlock(); }

static fz_context *baseContext()
{
    static fz_context *base = [] {
        static const fz_locks_context locks{nullptr, lockFn, unlockFn};
        fz_context *c = fz_new_context(nullptr, &locks, 192u << 20);
        if (!c)
            qFatal("MuPDF konnte nicht gestartet werden");
        fz_disable_icc(c); // spürbar schneller, für Notizen ohne sichtbaren Unterschied
        fz_set_warning_callback(c, [](void *, const char *) {}, nullptr);
        fz_set_error_callback(c, [](void *, const char *) {}, nullptr);
        return c;
    }();
    return base;
}

fz_context *ctx()
{
    struct Holder {
        fz_context *c = nullptr;
        ~Holder() { fz_drop_context(c); }
    };
    static std::mutex m;
    static thread_local Holder h;
    if (!h.c) {
        std::lock_guard l(m);
        h.c = fz_clone_context(baseContext());
        if (!h.c)
            qFatal("MuPDF-Kontext konnte nicht angelegt werden");
    }
    return h.c;
}

pdf_document *openMemory(fz_context *c, const QByteArray &data)
{
    fz_stream *st = nullptr;
    pdf_document *doc = nullptr;
    fz_var(st);
    fz_var(doc);
    fz_try(c)
    {
        st = fz_open_memory(c, reinterpret_cast<const unsigned char *>(data.constData()), size_t(data.size()));
        doc = pdf_open_document_with_stream(c, st);
    }
    fz_always(c) { fz_drop_stream(c, st); }
    fz_catch(c) { fz_rethrow(c); }
    return doc;
}

} // namespace fzx
