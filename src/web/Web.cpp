#include "Web.h"

#include "core/Document.h"
#include "core/Platform.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QHash>
#include <emscripten.h>

// ---------------------------------------------------------------- Browser

// clang-format off
EM_JS(void, js_pick, (int id, int image), {
    const M = Module.motiz ??= { links: new Map(), busy: new Set(), again: new Set() };
    const take = async (file, handle) => {
        const dir = '/tmp/geraet/' + id;
        FS.mkdirTree(dir);
        const path = dir + '/' + file.name.replace(/[\\/]/g, '-');
        FS.writeFile(path, new Uint8Array(await file.arrayBuffer()));
        if (handle)
            M.links.set(path, handle);
        const p = stringToNewUTF8(path);
        _motiz_picked(id, p);
        _free(p);
    };
    if (window.showOpenFilePicker) {
        window.showOpenFilePicker({
            types: [image ? { description: 'Bilder', accept: { 'image/*': ['.png', '.jpg', '.jpeg', '.webp', '.gif', '.bmp', '.svg'] } }
                          : { description: 'PDF', accept: { 'application/pdf': ['.pdf'] } }]
        }).then(async ([h]) => {
            let ok = false;
            if (!image)
                try { ok = await h.requestPermission({ mode: 'readwrite' }) === 'granted'; } catch (e) {}
            await take(await h.getFile(), ok ? h : null);
        }).catch(e => { if (e.name !== 'AbortError') console.error(e); });
        return;
    }
    const i = document.createElement('input');
    i.type = 'file';
    i.accept = image ? 'image/*' : 'application/pdf,.pdf';
    i.style.display = 'none';
    i.onchange = () => { if (i.files[0]) take(i.files[0], null); i.remove(); };
    i.oncancel = () => i.remove();
    document.body.appendChild(i);
    i.click();
});

EM_JS(void, js_move_link, (const char *from, const char *to), {
    const M = Module.motiz, a = UTF8ToString(from), h = M?.links.get(a);
    if (!h)
        return;
    M.links.delete(a);
    M.links.set(UTF8ToString(to), h);
});

EM_JS(char *, js_linked, (const char *path), {
    const h = Module.motiz?.links.get(UTF8ToString(path));
    return h ? stringToNewUTF8(h.name) : 0;
});

// Schreibt die Datei auf dem Gerät neu. Läuft schon ein Durchgang, folgt danach noch einer.
EM_JS(void, js_write_back, (const char *cpath), {
    const M = Module.motiz, path = UTF8ToString(cpath), h = M?.links.get(path);
    if (!h)
        return;
    if (M.busy.has(path)) {
        M.again.add(path);
        return;
    }
    M.busy.add(path);
    (async () => {
        try {
            do {
                M.again.delete(path);
                const w = await h.createWritable();
                try {
                    await w.write(new Uint8Array(FS.readFile(path))); // eigene Kopie: der Speicher gehört mehreren Threads
                    await w.close();
                } catch (e) {
                    await w.abort().catch(() => {});
                    throw e;
                }
            } while (M.again.has(path));
        } catch (e) {
            console.error(e);
            M.links.delete(path);
            const p = stringToNewUTF8(h.name);
            _motiz_write_failed(p);
            _free(p);
        }
        M.busy.delete(path);
    })();
});

EM_JS(void, js_download, (const char *name, const char *mime, const void *data, int size, int tab), {
    const url = URL.createObjectURL(new Blob([HEAPU8.slice(data, data + size)], { type: UTF8ToString(mime) }));
    if (!tab || !window.open(url, '_blank')) {
        const a = document.createElement('a');
        a.href = url;
        a.download = UTF8ToString(name);
        document.body.appendChild(a);
        a.click();
        a.remove();
    }
    setTimeout(() => URL.revokeObjectURL(url), 120000);
});

EM_JS(int, js_confirm, (const char *t), { return window.confirm(UTF8ToString(t)) ? 1 : 0; });
EM_JS(int, js_is_fullscreen, (), { return document.fullscreenElement ? 1 : 0; });
EM_JS(void, js_fullscreen, (int on), {
    if (on)
        document.documentElement.requestFullscreen?.({ navigationUI: 'hide' }).catch(() => {});
    else if (document.fullscreenElement)
        document.exitFullscreen().catch(() => {});
});

EM_JS(void, js_watch, (), {
    Module.motiz ??= { links: new Map(), busy: new Set(), again: new Set() };
    document.addEventListener('visibilitychange', () => { if (document.visibilityState === 'hidden') _motiz_hidden(); });
    window.addEventListener('pagehide', () => _motiz_hidden());
    window.addEventListener('beforeunload', e => { if (_motiz_unsaved() || Module.motiz.busy.size) e.preventDefault(); });
    document.addEventListener('fullscreenchange', () => _motiz_fullscreen_changed());
    navigator.storage?.persist?.(); // sonst darf der Browser bei Platzmangel aufräumen
});
// clang-format on

// ---------------------------------------------------------------- Motiz

static QHash<int, std::function<void(const QString &)>> g_picks;
static web::Page g_page;

extern "C" {
EMSCRIPTEN_KEEPALIVE void motiz_picked(int id, const char *path)
{
    if (const auto f = g_picks.take(id))
        f(QString::fromUtf8(path));
}
EMSCRIPTEN_KEEPALIVE void motiz_hidden()
{
    if (g_page.hidden)
        g_page.hidden();
}
EMSCRIPTEN_KEEPALIVE int motiz_unsaved() { return g_page.unsaved && g_page.unsaved(); }
EMSCRIPTEN_KEEPALIVE void motiz_fullscreen_changed()
{
    if (g_page.fullscreenChanged)
        g_page.fullscreenChanged();
}
EMSCRIPTEN_KEEPALIVE void motiz_write_failed(const char *name)
{
    if (g_page.writeFailed)
        g_page.writeFailed(QString::fromUtf8(name));
}
}

void web::pick(Kind k, const std::function<void(const QString &)> &done)
{
    static int id = 0;
    g_picks = {{++id, done}}; // die vorige Auswahl wurde abgebrochen
    js_pick(id, k == Image);
}

static QByteArray content(const QString &path)
{
    QFile f(path);
    return f.open(QIODevice::ReadOnly) ? f.readAll() : QByteArray();
}

QString web::adopt(const QString &path)
{
    const QString lib = paths::library();
    if (sys::under(path, lib))
        return path;
    // Dieselbe Datei noch einmal geöffnet: dort weitermachen statt „Skript 2“ anzulegen
    QString to = lib + "/" + QFileInfo(path).fileName();
    if (QFileInfo(to).size() != QFileInfo(path).size() || content(to) != content(path)) {
        to = paths::freeName(to);
        if (!QFile::copy(path, to))
            return path;
    }
    js_move_link(path.toUtf8().constData(), to.toUtf8().constData());
    QFile::remove(path);
    return to;
}

QString web::linkedName(const QString &path)
{
    char *n = js_linked(path.toUtf8().constData());
    const QString s = QString::fromUtf8(n);
    free(n);
    return s;
}

void web::moved(const QString &from, const QString &to) { js_move_link(from.toUtf8().constData(), to.toUtf8().constData()); }
void web::stored(const QString &path) { js_write_back(path.toUtf8().constData()); }
void web::download(const QString &name, const QByteArray &b, const char *mime) { js_download(name.toUtf8().constData(), mime, b.constData(), int(b.size()), 0); }
void web::show(const QByteArray &pdf) { js_download("Motiz.pdf", "application/pdf", pdf.constData(), int(pdf.size()), 1); }
bool web::confirm(const QString &text) { return js_confirm(text.toUtf8().constData()); }
bool web::isFullscreen() { return js_is_fullscreen(); }
void web::setFullscreen(bool on) { js_fullscreen(on); }
void web::watch(const Page &p)
{
    g_page = p;
    js_watch();
}
