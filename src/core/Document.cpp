#include "Document.h"

#include "Language.h"
#include "Platform.h"
#include "pdf/PdfWriter.h"

#include <QCoreApplication>
#include <QDir>
#include <QElapsedTimer>
#include <QFileInfo>
#include <QPointer>
#include <QSaveFile>
#include <QSettings>
#include <QStandardPaths>
#include <QThreadPool>
#include <algorithm>
#include <utility>

// ---------------------------------------------------------------- Pfade

namespace paths {

QString library()
{
    const QString d = QSettings().value("library", sys::home() + "/Motiz").toString();
    QDir().mkpath(d);
    return d;
}

void setLibrary(const QString &dir)
{
    QSettings().setValue("library", dir);
    QSettings().setValue("libraryChosen", true);
}

bool libraryChosen()
{
#ifdef Q_OS_WASM
    return true; // im Browser gibt es nur einen Ort
#else
    return QSettings().value("libraryChosen", false).toBool();
#endif
}

QString recovery()
{
    const QString d = QStandardPaths::writableLocation(QStandardPaths::AppDataLocation) + "/Rettung";
    QDir().mkpath(d);
    return d;
}

QString freeName(const QString &wanted)
{
    if (!QFileInfo::exists(wanted))
        return wanted;
    const QFileInfo f(wanted);
    for (int i = 2;; ++i) {
        const QString p = QStringLiteral("%1/%2 %3.%4").arg(f.path(), f.completeBaseName()).arg(i).arg(f.suffix());
        if (!QFileInfo::exists(p))
            return p;
    }
}

bool writeAtomically(const QString &path, const QByteArray &data, QString *error)
{
    QDir().mkpath(QFileInfo(path).path());
    QSaveFile f(path);
    if (!f.open(QIODevice::WriteOnly) || f.write(data) != data.size() || !f.commit()) {
        if (error)
            *error = f.errorString();
        return false;
    }
    return true;
}

} // namespace paths

// ---------------------------------------------------------------- Grundlagen

constexpr int kUndoLimit = 500;

Document::Document(DocState state, const QString &path, QObject *parent)
    : QObject(parent), m_state(std::move(state)), m_path(path)
{
    m_timer.setSingleShot(true);
    connect(&m_timer, &QTimer::timeout, this, &Document::startSave);
    m_stamp = stampOf(path);
    // Von uns angelegte oder schon einmal gesicherte Dateien brauchen keine Originalkopie
    m_backupDone = !m_state.primary || m_state.primary->createdByUs() || m_state.primary->touchedByUs();
    openSheet();
}

void Document::openSheet()
{
    m_sheet.reset();
    if (!m_state.world)
        return;
    m_state.primary.reset(); // geschrieben wird immer die ganze Fläche
    // Ein anderes Programm oder ein älteres Motiz hat auf dem Überblick geschrieben: gehört ab jetzt dazu
    if (!m_state.pages.isEmpty() && !m_state.pages[0]->items.isEmpty()) {
        const inf::Overview o = inf::overview(*m_state.world);
        const auto at = std::make_shared<const inf::Frame>(o.frame);
        QVector<inf::Thing> l;
        for (const ItemPtr &i : m_state.pages[0]->items)
            l << inf::thing(transformed(*i, QTransform::fromTranslate(-o.size.width() / 2, -o.size.height() / 2)), at);
        m_state.world = std::make_shared<const inf::World>(m_state.world->appended(l));
    }
    m_sheet = std::make_unique<inf::Sheet>(m_state.view ? *m_state.view : inf::Frame());
    m_state.pages = {m_sheet->page(*m_state.world)};
}

// Die Seite der endlosen Fläche lässt sich jederzeit neu ausrechnen, ihre Objekte brauchen in den alten Ständen keinen Platz
DocState Document::remembered() const
{
    if (!m_sheet)
        return m_state;
    DocState s = m_state;
    PageState p = *s.pages.first();
    p.items.clear();
    p.endless.reset();
    s.pages = {std::make_shared<const PageState>(std::move(p))};
    return s;
}

void Document::noteView()
{
    if (m_sheet && viewNow)
        m_state.view = std::make_shared<const inf::Frame>(viewNow());
}

Document::~Document() = default;

Document::Stamp Document::stampOf(const QString &path)
{
    const QFileInfo f(path);
    return f.exists() ? Stamp{f.size(), f.lastModified()} : Stamp{};
}

QString Document::title() const { return QFileInfo(m_path).completeBaseName(); }

int Document::indexOf(quint64 id) const
{
    for (int i = 0; i < m_state.pages.size(); ++i)
        if (m_state.pages[i]->id == id)
            return i;
    return -1;
}

void Document::touch()
{
    ++m_dirtyRev;
    noteView(); // die Datei öffnet sich später dort, wo zuletzt etwas geändert wurde
    if (m_save != Saving) {
        m_save = Dirty;
        emit saveStateChanged();
    }
    saveSoon();
}

void Document::commit(DocState next)
{
    if (m_gesture) {
        m_gestureChanged = true;
    } else {
        m_undo << remembered();
        if (m_undo.size() > kUndoLimit)
            m_undo.removeFirst();
        m_redo.clear();
    }
    m_state = std::move(next);
}

void Document::beginGesture()
{
    if (m_gesture)
        endGesture();
    m_gesture = true;
    m_gestureChanged = false;
    m_gestureStart = remembered();
}

void Document::endGesture()
{
    if (!m_gesture)
        return;
    m_gesture = false;
    if (m_gestureChanged) {
        m_undo << m_gestureStart;
        if (m_undo.size() > kUndoLimit)
            m_undo.removeFirst();
        m_redo.clear();
        emit undoChanged();
    }
    m_gestureStart = {};
}

void Document::setItems(int i, const ItemList &items, const QRectF &dirty)
{
    if (m_sheet) {
        DocState next = m_state;
        next.world = std::make_shared<const inf::World>(m_sheet->edited(*m_state.world, m_state.pages[0]->items, items));
        next.pages = {m_sheet->page(*next.world)};
        commit(std::move(next));
        emit itemsChanged(m_state.pages[0]->id, dirty);
        if (!m_gesture)
            emit undoChanged();
        touch();
        return;
    }
    PageState p = *m_state.pages[i];
    p.items = items;
    DocState next = m_state;
    next.pages[i] = std::make_shared<const PageState>(std::move(p));
    commit(std::move(next));
    emit itemsChanged(m_state.pages[i]->id, dirty);
    if (!m_gesture)
        emit undoChanged();
    touch();
}

void Document::addItems(int i, const ItemList &add)
{
    QRectF d;
    for (const ItemPtr &it : add)
        d = d.united(it->bounds);
    setItems(i, m_state.pages[i]->items + add, d);
}

void Document::raise(int i, const ItemList &l, bool front)
{
    QSet<const Item *> which;
    QSet<quint64> ids;
    QRectF d;
    for (const ItemPtr &it : l) {
        which << it.get();
        ids << it->id;
        d = d.united(it->bounds);
    }
    if (m_sheet) {
        DocState next = m_state;
        next.world = std::make_shared<const inf::World>(m_state.world->raised(ids, front));
        next.pages = {m_sheet->page(*next.world)};
        commit(std::move(next));
        emit itemsChanged(m_state.pages[0]->id, d);
        emit undoChanged();
        touch();
        return;
    }
    ItemList rest = m_state.pages[i]->items, moved;
    rest.removeIf([&](const ItemPtr &it) {
        const bool hit = which.contains(it.get());
        if (hit)
            moved << it;
        return hit;
    });
    setItems(i, front ? rest + moved : moved + rest, d);
}

// ---------------------------------------------------------------- Endlose Fläche

void Document::lookAt(const inf::Frame &f, const QSet<quint64> &hold)
{
    m_left << m_state.pages;
    m_state.pages.clear();
    m_sheet->moveTo(f);
    m_sheet->hold(hold);
    m_state.pages = {m_sheet->page(*m_state.world)};
    for (qsizetype i = m_left.size() - 1; i >= 0; --i)
        if (m_left[i].use_count() == 1)
            inf::discard(m_left.takeAt(i));
}

bool Document::reveal(const QPainterPath &area)
{
    if (!m_sheet || !m_sheet->reveal(*m_state.world, area))
        return false;
    m_state.pages = {m_sheet->page(*m_state.world)};
    return true;
}

void Document::setPaper(const Template &t)
{
    if (!m_sheet || m_state.world->paper == t)
        return;
    DocState next = m_state;
    auto w = std::make_shared<inf::World>(*m_state.world);
    w->paper = t;
    next.world = w;
    next.pages = {m_sheet->page(*w)};
    apply(std::move(next));
}

void Document::setPlaces(const QVector<inf::Place> &l)
{
    if (!m_sheet || m_state.world->places == l)
        return;
    DocState next = m_state;
    auto w = std::make_shared<inf::World>(*m_state.world);
    w->places = l;
    next.world = w;
    commit(std::move(next));
    emit undoChanged();
    touch();
}

void Document::apply(DocState next)
{
    commit(std::move(next));
    emit structureChanged();
    emit undoChanged();
    touch();
}

void Document::restore(const DocState &toIn)
{
    const DocState from = m_state;
    DocState to = toIn;
    if (m_sheet) { // dieselbe Stelle weiter anschauen, nur mit dem alten Inhalt
        to.view = from.view;
        const QRectF d = m_sheet->turned(*from.world, *to.world);
        to.pages = {m_sheet->page(*to.world)};
        if (from.world->paper == to.world->paper) {
            m_state = to;
            emit itemsChanged(to.pages[0]->id, d);
            emit undoChanged();
            touch();
            return;
        }
    }
    m_state = to;
    bool same = from.pages.size() == to.pages.size(), marks = false;
    for (int i = 0; same && i < to.pages.size(); ++i) {
        const PageState &a = *from.pages[i], &b = *to.pages[i];
        same = a.id == b.id && a.size == b.size && a.ext == b.ext && a.src == b.src && a.srcPage == b.srcPage &&
               a.rot == b.rot && a.blank == b.blank && a.tpl == b.tpl;
        marks |= a.marked != b.marked || a.mark != b.mark;
    }
    if (!same) {
        emit structureChanged();
    } else {
        for (int i = 0; i < to.pages.size(); ++i) {
            if (from.pages[i] == to.pages[i] || from.pages[i]->items == to.pages[i]->items)
                continue;
            // nur Bereiche neu zeichnen, die sich wirklich unterscheiden
            QSet<const Item *> a, b;
            for (const ItemPtr &p : from.pages[i]->items) a << p.get();
            for (const ItemPtr &p : to.pages[i]->items) b << p.get();
            QRectF d;
            for (const Item *p : a) if (!b.contains(p)) d = d.united(p->bounds);
            for (const Item *p : b) if (!a.contains(p)) d = d.united(p->bounds);
            if (d.isNull())
                d = to.pages[i]->rect(); // nur die Reihenfolge hat sich geändert
            emit itemsChanged(to.pages[i]->id, d);
        }
        if (marks)
            emit marksChanged();
    }
    emit undoChanged();
    touch();
}

void Document::undo()
{
    endGesture();
    if (m_undo.isEmpty())
        return;
    m_redo << remembered();
    restore(m_undo.takeLast());
}

void Document::redo()
{
    endGesture();
    if (m_redo.isEmpty())
        return;
    m_undo << remembered();
    restore(m_redo.takeLast());
}

// ---------------------------------------------------------------- Seiten

void Document::insertPages(int at, QVector<PagePtr> pages)
{
    if (pages.isEmpty())
        return;
    DocState n = m_state;
    at = std::clamp<int>(at, 0, n.pages.size());
    for (int i = 0; i < pages.size(); ++i)
        n.pages.insert(at + i, pages[i]);
    apply(std::move(n));
}

void Document::removePages(QVector<int> idx)
{
    std::sort(idx.begin(), idx.end(), std::greater<>());
    if (idx.isEmpty() || idx.size() >= m_state.pages.size())
        return;
    DocState n = m_state;
    for (int i : idx)
        n.pages.removeAt(i);
    apply(std::move(n));
}

void Document::movePages(QVector<int> idx, int before)
{
    std::sort(idx.begin(), idx.end());
    QVector<PagePtr> moved, rest;
    int at = 0;
    for (int i = 0; i < m_state.pages.size(); ++i) {
        if (i == before)
            at = rest.size();
        (idx.contains(i) ? moved : rest) << m_state.pages[i];
    }
    if (before >= m_state.pages.size())
        at = rest.size();
    DocState n = m_state;
    n.pages = rest;
    for (int i = 0; i < moved.size(); ++i)
        n.pages.insert(at + i, moved[i]);
    if (n.pages != m_state.pages)
        apply(std::move(n));
}

void Document::duplicatePages(QVector<int> idx)
{
    std::sort(idx.begin(), idx.end());
    if (idx.isEmpty())
        return;
    DocState n = m_state;
    QVector<PagePtr> copies;
    for (int i : idx) {
        PageState p = *m_state.pages[i];
        p.id = newPageId();
        p.marked = false; // das Lesezeichen bleibt beim Original
        p.mark.clear();
        for (ItemPtr &it : p.items) {
            Item c = *it;
            c.id = newItemId();
            it = std::make_shared<const Item>(std::move(c));
        }
        copies << std::make_shared<const PageState>(std::move(p));
    }
    for (int k = 0; k < copies.size(); ++k)
        n.pages.insert(idx.last() + 1 + k, copies[k]);
    apply(std::move(n));
}

void Document::rotatePages(const QVector<int> &idx, int deg)
{
    deg = ((deg % 360) + 360) % 360;
    if (idx.isEmpty() || !deg)
        return;
    DocState n = m_state;
    for (int i : idx) {
        PageState p = *n.pages[i];
        const QTransform t = PdfSource::rotation(p.size, deg);
        for (ItemPtr &it : p.items)
            it = transformed(*it, t);
        for (int k = 0; k < deg / 90; ++k) {
            const Extension e = p.ext;
            p.ext.t = e.l;
            p.ext.r = e.t;
            p.ext.b = e.r;
            p.ext.l = e.b;
            p.size.transpose();
        }
        if (!p.blank)
            p.rot = (p.rot + deg) % 360;
        n.pages[i] = std::make_shared<const PageState>(std::move(p));
    }
    apply(std::move(n));
}

void Document::setExtension(const QVector<int> &idx, const Extension &e)
{
    DocState n = m_state;
    for (int i : idx) {
        PageState p = *n.pages[i];
        p.ext = e;
        n.pages[i] = std::make_shared<const PageState>(std::move(p));
    }
    apply(std::move(n));
}

void Document::setTemplate(const QVector<int> &idx, const Template &t)
{
    if (m_sheet)
        return setPaper(t);
    DocState n = m_state;
    bool any = false;
    for (int i : idx) {
        if (!n.pages[i]->blank || n.pages[i]->tpl == t)
            continue;
        PageState p = *n.pages[i];
        p.tpl = t;
        n.pages[i] = std::make_shared<const PageState>(std::move(p));
        any = true;
    }
    if (any)
        apply(std::move(n));
}

void Document::setMark(int i, bool on, const QString &name)
{
    if (i < 0 || i >= m_state.pages.size())
        return;
    PageState p = *m_state.pages[i];
    const QString n = on ? name.simplified() : QString();
    if (p.marked == on && p.mark == n)
        return;
    p.marked = on;
    p.mark = n;
    DocState next = m_state;
    next.pages[i] = std::make_shared<const PageState>(std::move(p));
    commit(std::move(next));
    emit marksChanged();
    emit undoChanged();
    touch();
}

bool Document::flatten(const QVector<int> &idx, QString *error)
{
    WriteOptions o;
    for (int i : idx)
        o.flattenPages << m_state.pages[i]->id;
    const QByteArray bytes = writePdf(m_state, o, error);
    const auto src = bytes.isEmpty() ? nullptr : PdfSource::open(bytes, m_state.primary ? m_state.primary->password() : QString(), nullptr, error);
    if (!src || src->pageCount() != m_state.pages.size())
        return false;
    DocState n = PdfSource::stateFor(src);
    // Seiten behalten ihre Kennung, nicht betroffene auch ihre Objekte
    for (int i = 0; i < n.pages.size(); ++i) {
        PageState p = *n.pages[i];
        p.id = m_state.pages[i]->id;
        n.pages[i] = std::make_shared<const PageState>(std::move(p));
    }
    apply(std::move(n));
    return true;
}

// ---------------------------------------------------------------- Speichern

void Document::saveSoon()
{
    if (!m_autosave)
        return;
    // Große Dateien seltener schreiben
    const int delay = int(std::clamp<qint64>(m_lastSaveMs * 4, 1200, 20000));
    m_timer.start(m_save == Failed ? 10000 : delay);
}

void Document::flush()
{
    if (m_autosave && hasUnsavedChanges() && m_save != Failed)
        m_timer.start(0);
}

void Document::startSave()
{
    if (m_running || !hasUnsavedChanges())
        return;
    if (m_gesture) { // nicht mitten im Strich
        m_timer.start(500);
        return;
    }
    m_running = true;
    m_save = Saving;
    emit saveStateChanged();
    const DocState st = m_state;
    const quint64 rev = m_dirtyRev;
    QPointer<Document> self(this);
    QThreadPool::globalInstance()->start([st, rev, self] {
        QElapsedTimer t;
        t.start();
        QString err;
        const QByteArray b = writePdf(st, {}, &err);
        const qint64 ms = t.elapsed();
        QMetaObject::invokeMethod(QCoreApplication::instance(), [self, rev, b, err, ms] {
            if (self)
                self->finishSave(rev, b, err, ms);
        });
    });
}

void Document::finishSave(quint64 rev, const QByteArray &bytes, const QString &error, qint64 ms)
{
    m_running = false;
    if (rev <= m_savedRev)
        return; // saveNow war schneller
    QElapsedTimer t;
    t.start();
    QString err = error;
    const bool ok = !bytes.isEmpty() && store(bytes, &err);
    m_lastSaveMs = ms + t.elapsed();
    if (ok) {
        m_savedRev = rev;
        m_error.clear();
        m_warned = false;
        m_save = hasUnsavedChanges() ? Dirty : Clean;
        emit saved(m_path);
        if (hasUnsavedChanges())
            saveSoon();
    } else {
        m_save = Failed;
        m_error = err;
        if (!bytes.isEmpty())
            paths::writeAtomically(paths::recovery() + "/" + QFileInfo(m_path).fileName(), bytes, nullptr);
        saveSoon(); // später erneut versuchen
        if (!std::exchange(m_warned, true))
            emit notice(tr("%1 lässt sich gerade nicht speichern (%2). Ist die PDF noch in einem anderen Programm offen? Motiz versucht es weiter.").arg(title(), err));
    }
    emit saveStateChanged();
}

bool Document::store(const QByteArray &bytes, QString *error)
{
    const QFileInfo fi(m_path);
    // 1. Original sichern, bevor wir es zum ersten Mal überschreiben
    if (!m_backupDone && fi.exists()) {
        if (m_state.primary && m_state.primary->isSigned()) {
            m_path = paths::freeName(fi.path() + "/" + fi.completeBaseName() + lang::t(" (Notizen)") + ".pdf");
            m_stamp = {};
            emit pathChanged();
            emit notice(tr("Die PDF ist digital signiert. Deine Notizen liegen deshalb in einer Kopie: %1").arg(QFileInfo(m_path).fileName()));
        } else {
            // Von der Platte lesen: m_state.primary kann nach einem Flatten schon verändert sein
            QFile orig(m_path);
            const QByteArray data = orig.open(QIODevice::ReadOnly) ? orig.readAll() : QByteArray();
            const QString dir = fi.path() + "/" + lang::t("Originale");
            if (data.isEmpty() || !QDir().mkpath(dir) || !paths::writeAtomically(paths::freeName(dir + "/" + fi.fileName()), data, error)) {
                // Ordner nicht beschreibbar: im eigenen Notizordner weiterarbeiten
                m_path = paths::freeName(paths::library() + "/" + fi.fileName());
                m_stamp = {};
                emit pathChanged();
                emit notice(tr("Der Ordner ist schreibgeschützt. Gespeichert wird in %1").arg(m_path));
            }
        }
        m_backupDone = true;
    }
    // 2. Wurde die Datei inzwischen von außen geändert? Dann beide Fassungen behalten
    const Stamp now = stampOf(m_path);
    if (now.size >= 0 && !(now == m_stamp)) {
        const QFileInfo f(m_path);
        m_path = paths::freeName(f.path() + "/" + f.completeBaseName() + lang::t(" (Konflikt %1)").arg(QDateTime::currentDateTime().toString("yyyy-MM-dd HHmm")) +
                                 ".pdf");
        emit pathChanged();
        emit notice(tr("Die Datei wurde woanders geändert. Deine Fassung liegt jetzt in: %1").arg(QFileInfo(m_path).fileName()));
    }
    if (!paths::writeAtomically(m_path, bytes, error))
        return false;
    m_stamp = stampOf(m_path);
    return true;
}

bool Document::saveNow()
{
    endGesture();
    m_timer.stop();
    if (!hasUnsavedChanges())
        return true;
    const quint64 rev = m_dirtyRev;
    QString err;
    const QByteArray b = writePdf(m_state, {}, &err);
    finishSave(rev, b, err, 0);
    return m_savedRev >= rev;
}

bool Document::saveAs(const QString &path, QString *error)
{
    const QByteArray b = writePdf(m_state, {}, error);
    if (b.isEmpty() || !paths::writeAtomically(path, b, error))
        return false;
    m_path = path;
    m_backupDone = true;
    m_stamp = stampOf(path);
    m_savedRev = m_dirtyRev;
    m_save = Clean;
    emit pathChanged();
    emit saveStateChanged();
    emit saved(m_path);
    return true;
}

bool Document::rename(const QString &newTitle, QString *error)
{
    const QString t = sys::safeName(newTitle);
    if (t.isEmpty() || t == title())
        return true;
    const QString to = QFileInfo(m_path).path() + "/" + t + ".pdf";
    if (QFileInfo::exists(to)) {
        if (error)
            *error = tr("Es gibt schon eine Datei mit diesem Namen.");
        return false;
    }
    if (QFileInfo::exists(m_path) && !QFile::rename(m_path, to)) {
        if (error)
            *error = tr("Umbenennen nicht möglich.");
        return false;
    }
    m_path = to;
    m_stamp = stampOf(to);
    emit pathChanged();
    return true;
}

void Document::checkExternalChange()
{
    if (m_running || hasUnsavedChanges())
        return; // Konflikte klärt store()
    const Stamp now = stampOf(m_path);
    if (now.size <= 0 || now == m_stamp)
        return;
    QFile f(m_path);
    if (!f.open(QIODevice::ReadOnly))
        return;
    const auto src = PdfSource::open(f.readAll(), m_state.primary ? m_state.primary->password() : QString());
    if (!src)
        return; // wird vielleicht gerade noch geschrieben
    m_stamp = now;
    m_undo.clear();
    m_redo.clear();
    const inf::FramePtr at = m_sheet ? m_sheet->frame() : nullptr;
    m_state = PdfSource::stateFor(src);
    openSheet();
    if (m_sheet && at)
        lookAt(*at);
    emit structureChanged();
    emit undoChanged();
    emit notice(tr("Neue Fassung geladen: %1").arg(title()));
}
