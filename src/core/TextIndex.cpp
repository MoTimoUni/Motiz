#include "TextIndex.h"

#include "Sync.h"
#include "infinity/World.h"
#include "pdf/PdfSource.h"

#include <QCryptographicHash>
#include <QDataStream>
#include <QDateTime>
#include <QDir>
#include <QDirIterator>
#include <QElapsedTimer>
#include <QFileInfo>
#include <QMutex>
#include <QPointer>
#include <QSaveFile>
#include <QSet>
#include <QStandardPaths>
#include <algorithm>
#include <atomic>

constexpr quint32 kFormat = 0x4d5a5431; // „MZT1“: bei Änderungen am Inhalt hochzählen
constexpr qint64 kMaxLocal = 400ll << 20, kMaxCloud = 30ll << 20;
constexpr int kMaxFiles = 20000;

namespace {
struct Text {
    qint64 time = 0, size = 0;
    bool readable = false;
    QVector<QStringList> pages;
};
using TextPtr = std::shared_ptr<const Text>;

QString cacheFile(const QString &path)
{
    return TextIndex::cacheDir() + "/" + QString::fromLatin1(QCryptographicHash::hash(path.toUtf8(), QCryptographicHash::Sha1).toHex());
}

TextPtr load(const QString &path, qint64 time, qint64 size)
{
    QFile f(cacheFile(path));
    if (!f.open(QIODevice::ReadOnly))
        return {};
    QDataStream s(&f);
    s.setVersion(QDataStream::Qt_6_4);
    quint32 format = 0;
    QString p;
    auto t = std::make_shared<Text>();
    s >> format;
    if (format != kFormat)
        return {};
    s >> p >> t->time >> t->size >> t->readable;
    if (p != path || t->time != time || t->size != size)
        return {};
    QByteArray packed;
    s >> packed;
    const QByteArray raw = qUncompress(packed);
    QDataStream d(raw);
    d.setVersion(QDataStream::Qt_6_4);
    d >> t->pages;
    return s.status() == QDataStream::Ok && d.status() == QDataStream::Ok ? t : nullptr;
}

void store(const QString &path, const Text &t)
{
    QDir().mkpath(TextIndex::cacheDir());
    QSaveFile f(cacheFile(path));
    if (!f.open(QIODevice::WriteOnly))
        return;
    QByteArray raw;
    QDataStream d(&raw, QIODevice::WriteOnly);
    d.setVersion(QDataStream::Qt_6_4);
    d << t.pages;
    QDataStream s(&f);
    s.setVersion(QDataStream::Qt_6_4);
    s << kFormat << path << t.time << t.size << t.readable << qCompress(raw, 3);
    f.commit();
}

// Texte von Dateien, die es nicht mehr gibt, nicht aufheben
void tidy(const std::function<bool()> &stop)
{
    const bool cloud = !findPCloudDrive().isEmpty();
    for (const QFileInfo &i : QDir(TextIndex::cacheDir()).entryInfoList(QDir::Files)) {
        if (stop())
            return;
        QFile f(i.absoluteFilePath());
        if (!f.open(QIODevice::ReadOnly))
            continue;
        QDataStream s(&f);
        s.setVersion(QDataStream::Qt_6_4);
        quint32 format = 0;
        QString p;
        s >> format;
        if (format == kFormat)
            s >> p;
        if (!p.isEmpty() && (QFileInfo::exists(p) || (inCloud(p) && !cloud)))
            continue;
        f.close();
        f.remove();
    }
}

// Ausschnitt um den Treffer, an Wortgrenzen
TextIndex::Hit passage(const QString &s, int at, int length)
{
    int a = std::max(0, at - 45), b = std::min<int>(int(s.size()), at + length + 130);
    while (a > 0 && a < at && !s[a - 1].isSpace())
        ++a;
    while (b < s.size() && b > at + length && !s[b].isSpace())
        --b;
    TextIndex::Hit h;
    h.text = s.mid(a, b - a);
    for (QChar &c : h.text)
        if (c.isSpace())
            c = u' ';
    h.at = at - a;
    h.length = length;
    if (a > 0) {
        h.text.prepend("… ");
        h.at += 2;
    }
    if (b < s.size())
        h.text += " …";
    return h;
}

void findIn(const Text &t, const QString &needle, TextIndex::Found &out)
{
    for (int i = 0; i < t.pages.size(); ++i) {
        int nth = 0;
        for (int k = 0; k < t.pages[i].size(); ++k) {
            const QString &s = t.pages[i][k];
            for (qsizetype p = 0; (p = s.indexOf(needle, p, Qt::CaseInsensitive)) >= 0; p += needle.size()) {
                if (out.hits.size() < TextIndex::kMaxHits) {
                    TextIndex::Hit h = passage(s, int(p), int(needle.size()));
                    h.page = i;
                    h.nth = nth;
                    out.hits << h;
                }
                ++nth;
                ++out.count;
                if (k > 0)
                    break; // je Objekt ein Treffer
            }
        }
    }
}
} // namespace

bool inCloud(const QString &path) { return path.contains("pcloud", Qt::CaseInsensitive); }

QString TextIndex::cacheDir() { return QStandardPaths::writableLocation(QStandardPaths::CacheLocation) + "/texte"; }

QString TextIndex::displayName(const QString &path, bool dir)
{
    const QFileInfo f(path);
    return dir ? f.fileName() : f.completeBaseName();
}

QString TextIndex::itemText(const Item &it)
{
    return (it.type == ItemType::Text || it.type == ItemType::Shape ? it.text : it.type == ItemType::Table ? it.cells.join(' ') : QString()).simplified();
}

QStringList TextIndex::pageTexts(const PageState &p)
{
    QStringList l{p.src && !p.blank ? searchable(p.src->text(p.srcPage)->text).trimmed() : QString()};
    for (const ItemPtr &it : p.items)
        if (const QString s = itemText(*it); !s.isEmpty())
            l << s;
    return l;
}

// ---------------------------------------------------------------- Suche im Hintergrund

struct TextIndex::Shared {
    std::atomic_int gen = 0;
    std::atomic_bool quit = false, tidied = false;
    QMutex lock;
    QHash<QString, TextPtr> texts; // zuletzt gebrauchte, werden nach einer Weile vergessen
};

struct TextIndex::Job {
    std::shared_ptr<Shared> shared;
    QPointer<TextIndex> self;
    QThreadPool *pool;
    int gen = 0;
    QString needle;
    QVector<Place> places;
    QStringList files;
    std::atomic_int left = 0, done = 0, unread = 0;
    int total = 0;

    bool stale() const { return shared->quit || shared->gen != gen; }
    // Meldungen einer überholten Suche fallen weg
    template <class F> void tell(F f) const
    {
        QMetaObject::invokeMethod(qApp, [self = self, shared = shared, gen = gen, f] {
            if (self && shared->gen == gen)
                f(self.data());
        });
    }
};

void TextIndex::run(const std::shared_ptr<Job> &j)
{
    struct Entry {
        QFileInfo info;
        int nameAt;
        bool namesOnly;
    };
    QVector<Entry> dirs, pdfs;
    QSet<QString> seen, copies;
    const auto add = [&](const QFileInfo &f, bool namesOnly) {
        const QString path = f.absoluteFilePath();
        if (seen.contains(path) || seen.size() > kMaxFiles)
            return;
        seen << path;
        const Entry e{f, int(displayName(path, f.isDir()).indexOf(j->needle, 0, Qt::CaseInsensitive)), namesOnly};
        if (f.isDir()) {
            if (e.nameAt >= 0)
                dirs << e;
            return;
        }
        // Mit pCloud abgeglichene Dateien gibt es zweimal
        const QString same = f.fileName() + u'|' + QString::number(f.size());
        if (!copies.contains(same)) {
            copies << same;
            pdfs << e;
        }
    };
    for (const Place &p : std::as_const(j->places)) {
        // Selbst hinuntersteigen: Originale und Papierkorb sind Doppelgänger
        QStringList todo{p.dir};
        while (!todo.isEmpty() && !j->stale()) {
            for (QDirIterator it(todo.takeFirst(), {"*"}, QDir::Dirs | QDir::Files | QDir::NoDotAndDotDot | QDir::NoSymLinks | QDir::Readable); it.hasNext();) {
                it.next();
                const QFileInfo f = it.fileInfo();
                if (f.isDir()) {
                    static const QStringList skip{"Originale", "Originals", "Papierkorb"};
                    if (f.fileName().startsWith(u'.') || skip.contains(f.fileName()))
                        continue;
                    add(f, p.namesOnly);
                    todo << f.absoluteFilePath();
                } else if (f.suffix().compare("pdf", Qt::CaseInsensitive) == 0) {
                    add(f, p.namesOnly);
                }
            }
        }
    }
    for (const QString &p : std::as_const(j->files))
        if (const QFileInfo f(p); f.isFile())
            add(f, false);
    if (j->stale())
        return;
    // Zuerst, was dem Namen nach passt, dann das zuletzt Geänderte
    std::stable_sort(pdfs.begin(), pdfs.end(), [](const Entry &a, const Entry &b) {
        return (a.nameAt >= 0) != (b.nameAt >= 0) ? a.nameAt >= 0 : a.info.lastModified() > b.info.lastModified();
    });

    QVector<Found> batch;
    QElapsedTimer clock;
    clock.start();
    const auto send = [&](bool force) {
        if (batch.isEmpty() || (!force && clock.elapsed() < 60))
            return;
        j->tell([batch](TextIndex *t) { emit t->found(batch); });
        batch.clear();
        clock.restart();
    };
    for (const Entry &e : std::as_const(dirs))
        batch << Found{e.info.absoluteFilePath(), true, e.nameAt, 0, {}};
    const bool inside = j->needle.size() >= 2;
    QVector<Entry> fresh;
    for (const Entry &e : std::as_const(pdfs)) {
        if (j->stale())
            return;
        const QString path = e.info.absoluteFilePath();
        Found f{path, false, e.nameAt, 0, {}};
        if (inside) {
            const qint64 time = e.info.lastModified().toMSecsSinceEpoch(), size = e.info.size();
            TextPtr t;
            {
                QMutexLocker l(&j->shared->lock);
                t = j->shared->texts.value(path);
            }
            if (!t || t->time != time || t->size != size) {
                t = load(path, time, size);
                if (t) {
                    QMutexLocker l(&j->shared->lock);
                    j->shared->texts.insert(path, t);
                }
            }
            if (t) {
                findIn(*t, j->needle, f);
                j->unread += !t->readable;
            } else if (e.namesOnly) {
                // steht in einem Hinweis auf der Startseite
            } else if (size > (inCloud(path) ? kMaxCloud : kMaxLocal)) {
                ++j->unread;
            } else {
                fresh << e;
            }
        }
        if (f.nameAt >= 0 || f.count)
            batch << f;
        send(false);
    }
    send(true);
    j->total = int(fresh.size());
    j->left = int(fresh.size());
    const auto end = [](const std::shared_ptr<Job> &j) {
        j->tell([n = j->unread.load()](TextIndex *t) {
            t->m_running = false;
            t->m_forget.start();
            emit t->finished(n);
        });
        if (!j->shared->tidied.exchange(true))
            tidy([&] { return j->shared->quit.load(); });
    };
    if (fresh.isEmpty())
        return end(j);
    j->tell([n = j->total](TextIndex *t) { emit t->progress(0, n); });
    for (const Entry &e : std::as_const(fresh))
        j->pool->start([j, e, end] {
            if (j->stale())
                return;
            const QString path = e.info.absoluteFilePath();
            auto t = std::make_shared<Text>();
            t->time = e.info.lastModified().toMSecsSinceEpoch();
            t->size = e.info.size();
            QFile f(path);
            if (f.open(QIODevice::ReadOnly))
                if (const auto src = PdfSource::open(f.readAll())) {
                    const DocState st = PdfSource::stateFor(src);
                    t->readable = true;
                    for (const PagePtr &p : st.pages) {
                        if (j->shared->quit)
                            return;
                        t->pages << pageTexts(*p);
                    }
                    if (st.world && t->pages.size() == 1) // endlose Fläche: Die Seite zeigt nur den Überblick
                        for (const inf::ChunkPtr &c : st.world->chunks)
                            for (const inf::Thing &i : c->things)
                                if (const QString s = itemText(*i.item); !s.isEmpty())
                                    t->pages[0] << s;
                }
            // Auch wenn inzwischen weitergetippt wurde: Gelesen ist gelesen
            store(path, *t);
            {
                QMutexLocker l(&j->shared->lock);
                j->shared->texts.insert(path, t);
            }
            Found r{path, false, e.nameAt, 0, {}};
            findIn(*t, j->needle, r);
            j->unread += !t->readable;
            if (r.count)
                j->tell([r](TextIndex *t) { emit t->found({r}); });
            j->tell([n = ++j->done, all = j->total](TextIndex *t) { emit t->progress(n, all); });
            if (--j->left == 0)
                end(j);
        });
}

TextIndex::TextIndex(QObject *parent) : QObject(parent), m_shared(std::make_shared<Shared>())
{
    // Nebenbei: Das Papier und die Bedienung haben Vorrang
    m_pool.setMaxThreadCount(std::clamp(QThread::idealThreadCount() / 2, 1, 4));
    m_pool.setThreadPriority(QThread::LowPriority);
    m_forget.setSingleShot(true);
    m_forget.setInterval(120000);
    connect(&m_forget, &QTimer::timeout, this, [this] {
        QMutexLocker l(&m_shared->lock);
        m_shared->texts.clear();
    });
}

TextIndex::~TextIndex()
{
    m_shared->quit = true;
    m_pool.clear();
    m_pool.waitForDone();
}

void TextIndex::stop()
{
    ++m_shared->gen;
    m_pool.clear();
    m_running = false;
    m_forget.start();
}

void TextIndex::search(const QString &needle, const QVector<Place> &places, const QStringList &files)
{
    stop();
    m_forget.stop();
    auto j = std::make_shared<Job>();
    j->shared = m_shared;
    j->self = this;
    j->pool = &m_pool;
    j->gen = m_shared->gen;
    j->needle = needle.simplified();
    j->places = places;
    j->files = files;
    if (j->needle.isEmpty())
        return;
    m_running = true;
    m_pool.start([j] { run(j); }, 1);
}
