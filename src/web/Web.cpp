#include "Web.h"

#include "core/Document.h"
#include "core/Platform.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QHash>
#include <QRegularExpression>
#include <emscripten.h>

// ---------------------------------------------------------------- Browser

// clang-format off
// Verbindungen zu Dateien auf dem Gerät: Pfad in Motiz -> { h: Datei, stand: Datum und Größe nach dem letzten Schreiben,
// ok: darf geschrieben werden }. Sie überdauern das Neuladen in einer eigenen kleinen Datenbank.
EM_JS(void, js_links, (), {
    const M = Module.motiz = { links: new Map(), busy: new Set(), again: new Set() };
    M.stand = async h => { const f = await h.getFile(); return f.lastModified + ':' + f.size; };
    M.db = new Promise((ja, nein) => {
        const r = indexedDB.open('motiz-dateien', 1);
        r.onupgradeneeded = () => r.result.createObjectStore('links');
        r.onsuccess = () => ja(r.result);
        r.onerror = () => nein(r.error);
    });
    const laden = async tat => {
        const r = tat((await M.db).transaction('links', 'readwrite').objectStore('links'));
        return new Promise((ja, nein) => { r.onsuccess = () => ja(r.result); r.onerror = () => nein(r.error); });
    };
    M.set = (path, l) => { M.links.set(path, l); laden(s => s.put({ h: l.h, stand: l.stand }, path)).catch(console.error); };
    M.del = path => { M.links.delete(path); laden(s => s.delete(path)).catch(console.error); };
    (async () => {
        const namen = await laden(s => s.getAllKeys()), werte = await laden(s => s.getAll());
        for (let i = 0; i < namen.length; i++) {
            if (M.links.has(namen[i]))
                continue;
            if (!FS.analyzePath(namen[i]).exists) {
                M.del(namen[i]);
                continue;
            }
            const l = werte[i];
            l.ok = await l.h.queryPermission({ mode: 'readwrite' }) === 'granted';
            M.links.set(namen[i], l);
        }
        _motiz_links_ready();
    })().catch(console.error);
});

EM_JS(void, js_pick, (int id, int image), {
    const M = Module.motiz;
    const take = async (file, h) => {
        const dir = '/tmp/geraet/' + id;
        FS.mkdirTree(dir);
        const path = dir + '/' + file.name.replace(/[\\/]/g, '-');
        FS.writeFile(path, new Uint8Array(await file.arrayBuffer()));
        if (h)
            M.links.set(path, { h, stand: file.lastModified + ':' + file.size, ok: true });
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

// Ohne Verbindung am alten Pfad fällt auch eine vergessene am neuen weg: Sonst landete eine andere Notiz in jener Datei
EM_JS(void, js_move_link, (const char *from, const char *to), {
    const M = Module.motiz, a = UTF8ToString(from), b = UTF8ToString(to), l = M.links.get(a);
    if (l || M.links.has(a))
        M.del(a);
    l ? M.set(b, l) : M.links.has(b) && M.del(b);
});

EM_JS(char *, js_linked, (const char *path, int waiting), {
    const l = Module.motiz.links.get(UTF8ToString(path));
    return l && l.ok === !waiting ? stringToNewUTF8(l.h.name) : 0;
});

// Schreibt die Datei auf dem Gerät neu. Läuft schon ein Durchgang, folgt danach noch einer.
// Hat sie inzwischen ein anderes Programm geändert, bleibt sie, wie sie ist.
EM_JS(void, js_write_back, (const char *cpath), {
    const M = Module.motiz, path = UTF8ToString(cpath), l = M.links.get(path);
    if (!l || !l.ok)
        return;
    if (M.busy.has(path)) {
        M.again.add(path);
        return;
    }
    M.busy.add(path);
    (async () => {
        let changed = 0;
        try {
            do {
                M.again.delete(path);
                if (await M.stand(l.h) !== l.stand) {
                    changed = 1;
                    throw new Error('Die Datei wurde woanders geändert: ' + l.h.name);
                }
                const w = await l.h.createWritable();
                try {
                    await w.write(new Uint8Array(FS.readFile(path))); // eigene Kopie: der Speicher gehört mehreren Threads
                    await w.close();
                } catch (e) {
                    await w.abort().catch(() => {});
                    throw e;
                }
                l.stand = await M.stand(l.h);
                if (M.links.get(path) === l)
                    M.set(path, l);
            } while (M.again.has(path));
        } catch (e) {
            console.warn(e);
            if (M.links.get(path) === l)
                M.del(path);
            const p = stringToNewUTF8(l.h.name);
            _motiz_write_failed(p, changed);
            _free(p);
        }
        M.busy.delete(path);
    })();
});

// Nach dem Neuladen will der Browser noch einmal gefragt werden, und zwar gleich nach einem Tippen
EM_JS(void, js_relink, (const char *cpath), {
    const path = UTF8ToString(cpath), l = Module.motiz.links.get(path);
    l?.h.requestPermission({ mode: 'readwrite' }).then(r => {
        l.ok = r === 'granted';
        const p = stringToNewUTF8(path);
        _motiz_relinked(p, l.ok);
        _free(p);
    }).catch(console.error);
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

// Erst fragen, dann rechnen: Der Browser zeigt sein Fenster nur kurz nach einem Tippen
EM_JS(int, js_can_ask, (), { return window.showSaveFilePicker && window.showDirectoryPicker ? 1 : 0; });
EM_JS(void, js_ask_where, (int id, const char *cname, const char *cmime, int folder), {
    const M = Module.motiz, name = UTF8ToString(cname), mime = UTF8ToString(cmime), endung = name.slice(name.lastIndexOf('.'));
    (folder ? window.showDirectoryPicker({ mode: 'readwrite' })
            : window.showSaveFilePicker({ suggestedName: name, types: [{ accept: { [mime]: [endung] } }] })).then(h => {
        (M.places ??= new Map()).set(id, h);
        const p = stringToNewUTF8(h.name);
        _motiz_place(id, 1, p);
        _free(p);
    }).catch(e => {
        if (e.name !== 'AbortError')
            console.warn(e);
        _motiz_place(id, e.name === 'AbortError' ? 0 : -1, 0);
    });
});
EM_JS(void, js_put, (int id, int job, const char *cname, const void *data, int size), {
    const M = Module.motiz, h = M.places.get(id), bytes = HEAPU8.slice(data, data + size);
    let name = UTF8ToString(cname);
    (async () => {
        let f = h;
        if (h.kind === 'directory') {
            const punkt = name.lastIndexOf('.'), vorn = name.slice(0, punkt), hinten = name.slice(punkt);
            const da = n => h.getFileHandle(n).then(() => true, e => e.name !== 'NotFoundError');
            name = vorn + hinten;
            for (let i = 2; await da(name); i++)
                name = vorn + ' ' + i + hinten;
            f = await h.getFileHandle(name, { create: true });
        }
        const w = await f.createWritable();
        try {
            await w.write(bytes);
            await w.close();
        } catch (e) {
            await w.abort().catch(() => {});
            throw e;
        }
        // Ist es eine Datei, die Motiz ohnehin mitschreibt, war das keine fremde Änderung
        for (const [path, l] of M.links)
            if (await l.h.isSameEntry(f)) {
                l.stand = await M.stand(l.h);
                M.set(path, l);
            }
        _motiz_put(job, 1);
    })().catch(e => { console.warn(e); _motiz_put(job, 0); });
});
EM_JS(void, js_follow, (int id, const char *cpath), {
    const M = Module.motiz, h = M.places.get(id), path = UTF8ToString(cpath);
    M.stand(h).then(stand => {
        M.set(path, { h, stand, ok: true });
        const p = stringToNewUTF8(path);
        _motiz_relinked(p, 1);
        _free(p);
    }).catch(console.error);
});

EM_JS(int, js_confirm, (const char *t), { return window.confirm(UTF8ToString(t)) ? 1 : 0; });
EM_JS(int, js_pick_color, (), {
    if (!window.EyeDropper)
        return 0;
    new EyeDropper().open().then(r => {
        const n = /^#[0-9a-f]{6}$/i.test(r.sRGBHex) ? parseInt(r.sRGBHex.slice(1), 16) : -2;
        _motiz_color(n);
    }).catch(e => _motiz_color(e.name === 'AbortError' ? -1 : -2));
    return 1;
});
// Qt meldet jedes Textfeld beim Browser an, und auf dem Tablet käme dessen Tastatur zu der von Motiz dazu
EM_JS(void, js_own_keyboard, (int on), {
    if (Module.motizTastatur === undefined) {
        const p = HTMLElement.prototype, alt = Object.getOwnPropertyDescriptor(p, 'inputMode');
        Object.defineProperty(p, 'inputMode', { ...alt, set(v) { alt.set.call(this, Module.motizTastatur ? 'none' : v); } });
    }
    Module.motizTastatur = !!on;
});
EM_JS(int, js_is_fullscreen, (), { return document.fullscreenElement ? 1 : 0; });
EM_JS(void, js_fullscreen, (int on), {
    if (on)
        document.documentElement.requestFullscreen?.({ navigationUI: 'hide' }).catch(() => {});
    else if (document.fullscreenElement)
        document.exitFullscreen().catch(() => {});
});

EM_JS(void, js_watch, (), {
    document.addEventListener('visibilitychange', () => { if (document.visibilityState === 'hidden') _motiz_hidden(); });
    window.addEventListener('pagehide', () => _motiz_hidden());
    window.addEventListener('beforeunload', e => {
        if (!_motiz_unsaved() && !Module.motiz.busy.size && !Module.motizUngesichert())
            return;
        _motiz_hidden(); // sichern, solange der Browser noch fragt
        e.preventDefault();
    });
    document.addEventListener('fullscreenchange', () => _motiz_fullscreen_changed());
    navigator.storage?.persist?.(); // sonst darf der Browser bei Platzmangel aufräumen
});
// clang-format on

// ---------------------------------------------------------------- Motiz

static QHash<int, std::function<void(const QString &)>> g_picks;
static web::Page g_page;
static std::function<void(const QColor &, bool)> g_color;
static int g_next = 0;
struct Place {
    QString name;
    std::function<void(int, const QString &)> ready;
};
static QHash<int, Place> g_places;
static QHash<int, std::function<void(bool)>> g_puts;

extern "C" {
EMSCRIPTEN_KEEPALIVE void motiz_picked(int id, const char *path)
{
    if (const auto f = g_picks.take(id))
        f(QString::fromUtf8(path));
}
// 0: abgebrochen, -1: ging nicht, dann eben zu den Downloads
EMSCRIPTEN_KEEPALIVE void motiz_place(int id, int ok, const char *name)
{
    if (const Place p = g_places.take(id); ok && p.ready)
        p.ready(ok > 0 ? id : 0, ok > 0 ? QString::fromUtf8(name) : p.name);
}
EMSCRIPTEN_KEEPALIVE void motiz_put(int job, int ok)
{
    if (const auto f = g_puts.take(job))
        f(ok);
}
// -1: abgebrochen, -2: ging nicht
EMSCRIPTEN_KEEPALIVE void motiz_color(int rgb)
{
    if (const auto f = std::exchange(g_color, {}))
        f(rgb < 0 ? QColor() : QColor(QRgb(rgb)), rgb == -2);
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
EMSCRIPTEN_KEEPALIVE void motiz_write_failed(const char *name, int changed)
{
    if (g_page.writeFailed)
        g_page.writeFailed(QString::fromUtf8(name), changed);
}
EMSCRIPTEN_KEEPALIVE void motiz_store_failed()
{
    if (g_page.storeFailed)
        g_page.storeFailed();
}
EMSCRIPTEN_KEEPALIVE void motiz_links_ready()
{
    if (g_page.linksReady)
        g_page.linksReady();
}
EMSCRIPTEN_KEEPALIVE void motiz_relinked(const char *path, int ok)
{
    if (ok)
        js_write_back(path); // was seit dem Neuladen dazukam
    if (g_page.linksReady)
        g_page.linksReady();
}
}

bool web::pickColor(const std::function<void(const QColor &, bool)> &done)
{
    g_color = done;
    return js_pick_color();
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

QString web::linkedName(const QString &path, bool waiting)
{
    char *n = js_linked(path.toUtf8().constData(), waiting);
    const QString s = QString::fromUtf8(n);
    free(n);
    return s;
}

void web::moved(const QString &from, const QString &to) { js_move_link(from.toUtf8().constData(), to.toUtf8().constData()); }
void web::stored(const QString &path) { js_write_back(path.toUtf8().constData()); }
bool web::canAskWhere() { return js_can_ask(); }
void web::askWhere(const QString &name, const char *mime, bool folder, const std::function<void(int, const QString &)> &ready)
{
    if (!canAskWhere())
        return ready(0, name);
    g_places[++g_next] = {name, ready};
    js_ask_where(g_next, name.toUtf8().constData(), mime, folder);
}
void web::put(int place, const QString &name, const QByteArray &b, const char *mime, const std::function<void(bool)> &done)
{
    if (!place) {
        js_download(name.toUtf8().constData(), mime, b.constData(), int(b.size()), 0);
        return done(true);
    }
    static const QRegularExpression bad("[\\\\/:*?\"<>|]");
    g_puts[++g_next] = done;
    js_put(place, g_next, QString(name).replace(bad, "-").toUtf8().constData(), b.constData(), int(b.size()));
}
void web::follow(int place, const QString &path)
{
    if (place)
        js_follow(place, path.toUtf8().constData());
}
void web::show(const QByteArray &pdf) { js_download("Motiz.pdf", "application/pdf", pdf.constData(), int(pdf.size()), 1); }
void web::relink(const QString &path) { js_relink(path.toUtf8().constData()); }
bool web::confirm(const QString &text) { return js_confirm(text.toUtf8().constData()); }
void web::ownKeyboard(bool on) { js_own_keyboard(on); }
bool web::isFullscreen() { return js_is_fullscreen(); }
void web::setFullscreen(bool on) { js_fullscreen(on); }
void web::watch(const Page &p)
{
    g_page = p;
    js_links();
    js_watch();
}
