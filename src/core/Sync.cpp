#include "Sync.h"

#include "Document.h"
#include "Language.h"
#include "Platform.h"
#include "TakeOver.h"

#include <QCryptographicHash>
#include <QDir>
#include <QDirIterator>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#if QT_CONFIG(process) // nicht im Browser
#include <QProcess>
#endif
#include <QSettings>
#include <QStandardPaths>
#include <QStorageInfo>
#include <QTemporaryDir>
#include <utility>
#ifdef Q_OS_WIN
#include <qt_windows.h>
#endif

// Der Name bleibt: Andere Geräte erkennen den Ordner daran
static const QString kMarker = QStringLiteral(".notizblatt-abgleich");
static const QString kTrash = QStringLiteral("Papierkorb");
static const QString kTmp = QStringLiteral(".nbtmp-");

static bool wanted(const QString &rel)
{
    if (!rel.endsWith(QLatin1String(".pdf"), Qt::CaseInsensitive) || rel.startsWith(kTrash + "/"))
        return false;
    for (const auto &part : QStringView(rel).split(u'/'))
        if (part.startsWith(u'.'))
            return false;
    return true;
}

static RemoteFile statFile(const QString &p)
{
    const QFileInfo f(p);
    return {f.size(), f.lastModified().toSecsSinceEpoch()};
}

static FileMap listFolder(const QString &root)
{
    FileMap out;
    const QDir base(root);
    QDirIterator it(root, QDir::Files, QDirIterator::Subdirectories);
    while (it.hasNext()) {
        const QString rel = base.relativeFilePath(it.next());
        if (wanted(rel))
            out.insert(rel, {it.fileInfo().size(), it.fileInfo().lastModified().toSecsSinceEpoch()});
    }
    return out;
}

static QByteArray hashOf(const QString &path)
{
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly))
        return {};
    QCryptographicHash h(QCryptographicHash::Sha256);
    h.addData(&f);
    return h.result();
}

// Kopie über eine Zwischendatei, damit nie eine halbe Datei am Ziel liegt
static bool copyAtomic(const QString &from, const QString &to, QString *err)
{
    const QFileInfo t(to);
    QDir().mkpath(t.path());
    const QString tmp = t.path() + "/" + kTmp + t.fileName();
    QFile::remove(tmp);
    QFile in(from);
    if (!in.copy(tmp)) {
        *err = QStringLiteral("%1: %2").arg(t.fileName(), in.errorString());
        QFile::remove(tmp);
        return false;
    }
    if (QFileInfo(tmp).size() != QFileInfo(from).size()) {
        *err = lang::t("%1: unvollständig kopiert").arg(t.fileName());
        QFile::remove(tmp);
        return false;
    }
    // QFile::rename überschreibt nicht
    if (!sys::replaceFile(tmp, to)) {
        *err = lang::t("%1: konnte nicht ersetzt werden").arg(t.fileName());
        QFile::remove(tmp);
        return false;
    }
    return true;
}

static QString stamped(const QString &rel)
{
    const QFileInfo f(rel);
    const QString dir = f.path() == "." ? QString() : f.path() + "/";
    return dir + QDateTime::currentDateTime().toString("yyyy-MM-dd HHmmss ") + f.fileName();
}

// ---------------------------------------------------------------- Ordner

namespace {
class FolderBackend : public SyncBackend {
public:
    explicit FolderBackend(QString r) : root(std::move(r)) {}
    bool list(FileMap &out, bool &initialized, QString *err) override
    {
        if (!QFileInfo(root).isDir()) {
            // Der Elternordner muss da sein, sonst ist pCloud Drive nicht eingehängt
            initialized = false;
            if (!QFileInfo(QFileInfo(root).path()).isDir()) {
                *err = lang::t("pCloud Drive ist nicht erreichbar.");
                return false;
            }
            return true;
        }
        initialized = QFileInfo::exists(root + "/" + kMarker);
        out = listFolder(root);
        return true;
    }
    bool init(QString *err) override
    {
        if (!QDir().mkpath(root)) {
            *err = lang::t("Ordner kann nicht angelegt werden: %1").arg(root);
            return false;
        }
        return paths::writeAtomically(root + "/" + kMarker, "Motiz gleicht diesen Ordner ab.\n", err);
    }
    bool get(const QString &rel, const QString &to, QString *err) override { return copyAtomic(root + "/" + rel, to, err); }
    bool put(const QString &from, const QString &rel, QString *err) override { return copyAtomic(from, root + "/" + rel, err); }
    bool trash(const QString &rel, QString *err) override
    {
        const QString to = root + "/" + kTrash + "/" + stamped(rel);
        QDir().mkpath(QFileInfo(to).path());
        if (QFile::rename(root + "/" + rel, to))
            return true;
        *err = lang::t("Konnte nicht in den Papierkorb: %1").arg(rel);
        return false;
    }
    bool stat(const QString &rel, RemoteFile &out, QString *) override
    {
        out = statFile(root + "/" + rel);
        return true;
    }

private:
    QString root;
};

// ---------------------------------------------------------------- rclone

static QString noLogin() { return lang::t("Noch nicht bei pCloud angemeldet"); }
static QString oldLogin() { return lang::t("Die Anmeldung bei pCloud ist abgelaufen"); }

#if QT_CONFIG(process)
class RcloneBackend : public SyncBackend {
public:
    RcloneBackend(QString r, QString prog) : remote(std::move(r)), program(std::move(prog)) {}

    bool list(FileMap &out, bool &initialized, QString *err) override
    {
        QByteArray o;
        initialized = false;
        int code = 0;
        if (!run({"lsjson", "-R", "--files-only", remote}, &o, err, &code)) {
            if (code == 3) { // Ordner gibt es noch nicht
                err->clear();
                return true;
            }
            return false;
        }
        const QJsonArray arr = QJsonDocument::fromJson(o).array();
        for (const auto &v : arr) {
            const QJsonObject f = v.toObject();
            const QString p = f["Path"].toString();
            if (p == kMarker)
                initialized = true;
            if (wanted(p))
                out.insert(p, parse(f));
        }
        return true;
    }
    bool init(QString *err) override
    {
        QTemporaryDir d;
        const QString f = d.filePath("m");
        return paths::writeAtomically(f, "Motiz gleicht diesen Ordner ab.\n", err) &&
               run({"copyto", f, remote + "/" + kMarker}, nullptr, err);
    }
    bool get(const QString &rel, const QString &to, QString *err) override
    {
        const QFileInfo t(to);
        QDir().mkpath(t.path());
        const QString tmp = t.path() + "/" + kTmp + t.fileName();
        if (!run({"copyto", remote + "/" + rel, tmp}, nullptr, err))
            return false;
        if (!sys::replaceFile(tmp, to)) {
            *err = lang::t("%1: konnte nicht ersetzt werden").arg(t.fileName());
            return false;
        }
        return true;
    }
    bool put(const QString &from, const QString &rel, QString *err) override
    {
        return run({"copyto", "--no-check-dest", from, remote + "/" + rel}, nullptr, err);
    }
    bool trash(const QString &rel, QString *err) override
    {
        return run({"moveto", remote + "/" + rel, remote + "/" + kTrash + "/" + stamped(rel)}, nullptr, err);
    }
    bool stat(const QString &rel, RemoteFile &out, QString *err) override
    {
        QByteArray o;
        if (!run({"lsjson", "--files-only", remote + "/" + rel}, &o, err))
            return false;
        const QJsonArray a = QJsonDocument::fromJson(o).array();
        if (a.isEmpty())
            return false;
        out = parse(a[0].toObject());
        return true;
    }

private:
    static RemoteFile parse(const QJsonObject &f)
    {
        return {f["Size"].toInteger(), QDateTime::fromString(f["ModTime"].toString(), Qt::ISODateWithMs).toSecsSinceEpoch()};
    }
    bool run(const QStringList &args, QByteArray *out, QString *err, int *code = nullptr)
    {
        QProcess p;
        p.start(program, QStringList{"--contimeout", "15s", "--timeout", "60s", "--retries", "2"} + args);
        if (!p.waitForStarted(5000)) {
            *err = sys::rcloneMissing();
            return false;
        }
        if (!p.waitForFinished(10 * 60 * 1000)) {
            p.kill();
            *err = lang::t("Zeitüberschreitung bei der Übertragung.");
            return false;
        }
        if (code)
            *code = p.exitCode();
        if (p.exitStatus() != QProcess::NormalExit || p.exitCode() != 0) {
            const QString e = QString::fromUtf8(p.readAllStandardError()).trimmed();
            if (const QString l = loginProblem(e); !l.isEmpty()) {
                *err = l;
                return false;
            }
            *err = e.contains("dial tcp") || e.contains("no such host") ? lang::t("Keine Verbindung zu pCloud.")
                                                                      : e.section(u'\n', -1).left(200);
            return false;
        }
        if (out)
            *out = p.readAllStandardOutput();
        return true;
    }
    QString remote, program;
};
#endif
} // namespace

QString loginProblem(const QString &e)
{
    if (e.contains("didn't find section in config file"))
        return noLogin();
    // 1000/2000: Anmeldung nötig oder fehlgeschlagen, 2094: Zugang ungültig
    if (e.contains("access_token") || e.contains("Log in required") || e.contains("Log in failed") || e.contains("empty token found") ||
        e.contains("couldn't fetch token"))
        return oldLogin();
    return {};
}

std::unique_ptr<SyncBackend> folderBackend(const QString &root) { return std::make_unique<FolderBackend>(root); }
std::unique_ptr<SyncBackend> rcloneBackend(const QString &remote, const QString &program)
{
#if QT_CONFIG(process)
    return std::make_unique<RcloneBackend>(remote, program);
#else
    Q_UNUSED(remote) Q_UNUSED(program)
    return nullptr;
#endif
}

// ---------------------------------------------------------------- Abgleich

namespace {
struct Entry {
    RemoteFile l, r;
    enum Mark {
        Normal,
        Left,   // so gelassen: nicht anfassen, solange beide Seiten sind wie hier vermerkt (fehlt: 0, 0)
        Waiting // auf einer Seite verschwunden, der Benutzer ist gefragt
    } mark = Normal;
};
using Db = QMap<QString, Entry>;

Db loadDb(const QString &file)
{
    Db db;
    QFile f(file);
    if (!f.open(QIODevice::ReadOnly))
        return db;
    const QJsonObject o = QJsonDocument::fromJson(f.readAll()).object();
    for (auto it = o.begin(); it != o.end(); ++it) {
        const QJsonArray a = it.value().toArray();
        db.insert(it.key(), {{a[0].toInteger(), a[1].toInteger()}, {a[2].toInteger(), a[3].toInteger()}, Entry::Mark(a.at(4).toInt())});
    }
    return db;
}

void saveDb(const QString &file, const Db &db)
{
    QJsonObject o;
    for (auto it = db.begin(); it != db.end(); ++it) {
        QJsonArray a{it->l.size, it->l.mtime, it->r.size, it->r.mtime};
        if (it->mark != Entry::Normal)
            a << int(it->mark);
        o[it.key()] = a;
    }
    paths::writeAtomically(file, QJsonDocument(o).toJson(QJsonDocument::Compact), nullptr);
}
} // namespace

SyncResult syncOnce(const QString &root, SyncBackend &be, const QString &dbFile, const QString &localTrash, const SyncAnswer &answer,
                    const std::atomic_bool *cancel)
{
    SyncResult res;
    Db db = loadDb(dbFile);
    FileMap remote;
    bool initialized = false;
    if (!QFileInfo(root).isDir()) {
        res.error = lang::t("Der Notizordner fehlt: %1").arg(root);
        return res;
    }
    if (!be.list(remote, initialized, &res.error))
        return res;
    if (!initialized) {
        if (answer.kind == SyncAnswer::Renew)
            db.clear(); // wie beim ersten Mal: beide Seiten zusammenführen
        if (!db.isEmpty()) {
            // Früher gab es hier schon einen Abgleich: vermutlich falscher oder nicht eingehängter Ordner
            res.problem = SyncResult::Replaced;
            res.error = lang::t("Der pCloud-Ordner sieht leer oder ausgetauscht aus. Zur Sicherheit wurde nichts verändert.");
            return res;
        }
        if (!be.init(&res.error))
            return res;
    }
    const FileMap local = listFolder(root);

    // So gelassene Dateien, an denen sich etwas geändert hat, sind wieder wie neue: Gelöscht wird dabei nie etwas
    for (const QString &rel : db.keys())
        if (const Entry e = db[rel]; e.mark == Entry::Left && !(e.l == local.value(rel) && e.r == remote.value(rel)))
            db.remove(rel);
    // Auf einer Seite verschwunden, auf der anderen unverändert: hieße löschen
    const auto vanished = [&](const QString &rel) {
        const auto e = db.constFind(rel);
        const bool L = local.contains(rel), R = remote.contains(rel);
        return e != db.cend() && e->mark != Entry::Left && L != R && (L ? local.value(rel) == e->l : remote.value(rel) == e->r);
    };
    QSet<QString> agreed; // Löschen bestätigt
    for (const QString &rel : answer.files) {
        if (answer.kind == SyncAnswer::Leave && (local.contains(rel) || remote.contains(rel)))
            db[rel] = {local.value(rel), remote.value(rel), Entry::Left};
        else if (answer.kind == SyncAnswer::Restore && vanished(rel))
            db.remove(rel);
        else if (answer.kind == SyncAnswer::Remove && vanished(rel))
            agreed << rel;
    }
    // Notbremse gegen Massenlöschung: Diese Dateien bleiben liegen, bis der Benutzer entscheidet.
    // Einmal gefragt, gilt das weiter, auch wenn sich das Verhältnis durch neue Dateien verschiebt.
    int gone = 0, count = 0;
    for (auto it = db.cbegin(); it != db.cend(); ++it) {
        count += it->mark != Entry::Left;
        gone += !agreed.contains(it.key()) && vanished(it.key());
    }
    const bool many = (gone > 5 && gone * 2 > count) || (gone > 2 && gone == count);
    for (auto it = db.begin(); it != db.end(); ++it) {
        if (it->mark == Entry::Left)
            continue;
        const bool wait = !agreed.contains(it.key()) && vanished(it.key()) && (many || it->mark == Entry::Waiting);
        it->mark = wait ? Entry::Waiting : Entry::Normal;
        if (wait)
            (local.contains(it.key()) ? res.missingThere : res.missingHere) << it.key();
    }
    const int waiting = int(res.missingHere.size() + res.missingThere.size());
    saveDb(dbFile, db);

    QStringList all = local.keys();
    for (const QString &k : remote.keys())
        if (!local.contains(k))
            all << k;
    QString firstError;
    auto fail = [&](const QString &rel, const QString &e) {
        if (firstError.isEmpty())
            firstError = e;
        if (!res.stuck.contains(rel))
            res.stuck << rel;
    };
    auto record = [&](const QString &rel) {
        RemoteFile r;
        QString e;
        if (be.stat(rel, r, &e))
            db[rel] = {statFile(root + "/" + rel), r};
        else
            fail(rel, e);
        saveDb(dbFile, db); // nach jeder Datei, falls abgebrochen wird
    };

    for (const QString &rel : std::as_const(all)) {
        if (cancel && *cancel) {
            res.error = lang::t("Abgebrochen");
            return res;
        }
        if (db.value(rel).mark != Entry::Normal)
            continue;
        const bool L = local.contains(rel), R = remote.contains(rel), known = db.contains(rel);
        const QString lp = root + "/" + rel;
        QString err;
        auto upload = [&] {
            // Während der Übertragung kann gespeichert werden; dann stimmt der Stand
            // danach nicht mehr überein und der nächste Lauf holt es nach.
            const RemoteFile before = statFile(lp);
            if (!be.put(lp, rel, &err))
                return fail(rel, err);
            ++res.up;
            record(rel);
            db[rel].l = before;
            saveDb(dbFile, db);
        };
        auto download = [&] {
            if (QFileInfo::exists(lp) && !(statFile(lp) == local.value(rel)))
                return; // gerade eben lokal geändert, nächster Lauf entscheidet
            if (!be.get(rel, lp, &err))
                return fail(rel, err);
            ++res.down;
            record(rel);
        };

        if (L && R) {
            const bool cl = !known || !(local[rel] == db[rel].l), cr = !known || !(remote[rel] == db[rel].r);
            if (!cl && !cr)
                continue;
            if (cl && !cr) {
                upload();
                continue;
            }
            if (cr && !cl) {
                download();
                continue;
            }
            // Beide geändert (oder erster Abgleich): Inhalt vergleichen
            QTemporaryDir tmp;
            const QString t = tmp.filePath("r.pdf");
            if (!be.get(rel, t, &err)) {
                fail(rel, err);
                continue;
            }
            if (hashOf(t) == hashOf(lp)) {
                record(rel);
                continue;
            }
            const QFileInfo f(lp);
            const QString keep = paths::freeName(f.path() + "/" + f.completeBaseName() +
                                                 lang::t(" (pCloud-Fassung %1)").arg(QDateTime::currentDateTime().toString("yyyy-MM-dd HHmm")) + ".pdf");
            if (!copyAtomic(t, keep, &err)) {
                fail(rel, err);
                continue;
            }
            res.conflicts << QFileInfo(keep).fileName();
            upload();
            const QString krel = QDir(root).relativeFilePath(keep);
            if (be.put(keep, krel, &err))
                record(krel);
        } else if (L) {
            if (known && local[rel] == db[rel].l) {
                // auf der anderen Seite gelöscht
                const QString to = localTrash + "/" + stamped(rel);
                QDir().mkpath(QFileInfo(to).path());
                if (QFile::rename(lp, to) || (copyAtomic(lp, to, &err) && QFile::remove(lp))) {
                    ++res.trashed;
                    db.remove(rel);
                } else {
                    fail(rel, err);
                }
            } else {
                upload();
            }
        } else {
            if (known && remote[rel] == db[rel].r) {
                if (be.trash(rel, &err)) {
                    ++res.trashed;
                    db.remove(rel);
                } else {
                    fail(rel, err);
                }
            } else {
                download();
            }
        }
    }
    // Auf beiden Seiten verschwundene Dateien vergessen
    for (const QString &k : db.keys())
        if (!local.contains(k) && !remote.contains(k) && !QFileInfo::exists(root + "/" + k))
            db.remove(k);
    saveDb(dbFile, db);
    res.error = firstError;
    res.ok = firstError.isEmpty() && !waiting;
    res.problem = res.ok ? SyncResult::None : waiting ? SyncResult::Missing : SyncResult::Other;
    if (waiting)
        res.error = (res.missingHere.isEmpty()    ? lang::t("In pCloud fehlen Dateien (%1).")
                     : res.missingThere.isEmpty() ? lang::t("Auf diesem Gerät fehlen Dateien (%1).")
                                                  : lang::t("Hier und in pCloud fehlen Dateien (%1)."))
                        .arg(waiting) +
                    " " + (firstError.isEmpty() ? lang::t("Alles andere ist abgeglichen.") : firstError);
    return res;
}

// ---------------------------------------------------------------- Einstellungen & Dienst

SyncConfig SyncConfig::load()
{
    QSettings s;
    SyncConfig c;
    c.mode = Mode(std::clamp(s.value("sync/mode").toInt(), 0, 2));
    c.folder = s.value("sync/folder").toString();
    if (!c.folder.isEmpty()) // leer bleibt leer: dann ist noch nichts gewählt
        c.folder = folderFor(c.folder, findPCloudDrive());
    c.remote = remoteFor(s.value("sync/remote").toString().section(u':', 1));
    return c;
}

QString SyncConfig::remoteFor(const QString &path, const QString &name)
{
    QStringList parts;
    for (const QString &p : path.split(u'/', Qt::SkipEmptyParts))
        if (const QString t = p.trimmed(); !t.isEmpty() && t != "." && t != "..")
            parts << t;
    const QString p = parts.join(u'/');
    // Nur den Sammelordner genannt: dort liegen auch andere Programme, also eigener Ordner darin
    // So heißt der Zugang in rclone seit jeher, sonst müssten sich alle neu anmelden
    return "notizblatt-pcloud:" + (p.isEmpty() || p == defaultPath().section(u'/', 0, 0) ? defaultPath(name) : p);
}

QString SyncConfig::folderFor(const QString &picked, const QString &drive, const QString &name)
{
    if (drive.isEmpty())
        return picked;
    const QString root = QDir::cleanPath(drive), p = QDir::cleanPath(picked);
    // cleanPath auch danach: Ein Laufwerk heißt unter Windows "P:/", schon mit Schrägstrich
    if (!picked.isEmpty() && p != root && p != QDir::cleanPath(root + "/" + defaultPath().section(u'/', 0, 0)))
        return picked;
    const QString d = QDir::cleanPath(root + "/" + defaultPath(name)), former = QDir::cleanPath(root + "/" + defaultPath(kFormerName));
    return !QFileInfo(d).isDir() && QFileInfo(former).isDir() ? former : d; // ein anderes Gerät legt die Notizen schon dort ab
}

void SyncConfig::save() const
{
    QSettings s;
    s.setValue("sync/mode", int(mode));
    s.setValue("sync/folder", folder);
    s.setValue("sync/remote", remote);
}

QString findPCloudDrive()
{
    const QString home = sys::home();
    for (const QString &p : {home + "/pCloudDrive", home + "/pcloud", home + "/pCloud Drive"})
        if (QFileInfo(p).isDir())
            return p;
    if (sys::apart())
        return {}; // Tests haben im echten pCloud nichts zu suchen
#ifdef Q_OS_WIN
    // Das pCloud-Programm hängt ein eigenes Laufwerk ein, meist P:. Netzlaufwerke nicht anfassen: Ist eines gerade
    // nicht erreichbar, hinge die Oberfläche.
    wchar_t root[] = L"A:\\";
    for (DWORD drives = GetLogicalDrives(); drives; drives >>= 1, ++root[0]) {
        wchar_t label[MAX_PATH + 1] = {}, fs[MAX_PATH + 1] = {};
        if (!(drives & 1) || (GetDriveTypeW(root) == DRIVE_REMOTE && root[0] != L'P') ||
            !GetVolumeInformationW(root, label, MAX_PATH, nullptr, nullptr, nullptr, fs, MAX_PATH))
            continue;
        if (QString::fromWCharArray(label).contains("pcloud", Qt::CaseInsensitive) ||
            QString::fromWCharArray(fs).contains("pcloud", Qt::CaseInsensitive))
            return QChar(root[0]) + QStringLiteral(":/");
    }
#else
    for (const QStorageInfo &v : QStorageInfo::mountedVolumes())
        if (v.rootPath().contains("pcloud", Qt::CaseInsensitive))
            return v.rootPath();
#endif
    return {};
}

SyncService::SyncService(QObject *parent) : QObject(parent)
{
    m_soon.setSingleShot(true);
    m_soon.setInterval(4000);
    connect(&m_soon, &QTimer::timeout, this, &SyncService::syncNow);
    m_periodic.setInterval(2 * 60 * 1000);
    connect(&m_periodic, &QTimer::timeout, this, &SyncService::syncNow);
    reload();
}

SyncService::~SyncService()
{
#if QT_CONFIG(process)
    if (m_login) {
        m_login->disconnect(this);
        m_login->kill();
        m_login->waitForFinished(1000);
    }
#endif
    if (m_thread) {
        *m_cancel = true;
        m_thread->wait(8000);
    }
}

void SyncService::reload()
{
    m_cfg = SyncConfig::load();
    m_answer = {}; // galt für den Ordner davor
    m_stuck.clear();
    if (m_cfg.mode == SyncConfig::Off) {
        m_periodic.stop();
        m_soon.stop();
        m_state = Off;
        m_message = tr("Kein pCloud-Abgleich eingerichtet");
        emit stateChanged();
    } else {
        // Der Sammelordner für Programme fehlt, solange kein anderes ihn angelegt hat. Nur auf dem echten Laufwerk anlegen,
        // nicht im leeren Einhängepunkt.
        if (const QString drive = findPCloudDrive(); m_cfg.mode == SyncConfig::Folder && !drive.isEmpty() &&
            m_cfg.folder == SyncConfig::folderFor({}, drive) && QStorageInfo(drive).rootPath() == drive)
            QDir().mkpath(QFileInfo(m_cfg.folder).path());
        m_periodic.start();
        syncNow();
    }
}

void SyncService::login()
{
#if QT_CONFIG(process)
    if (m_login)
        return;
    m_login = new QProcess(this);
    const auto end = [this](const QString &text, bool ok) {
        m_login->deleteLater();
        m_login = nullptr;
        emit loginChanged(text);
        if (ok)
            reload();
    };
    connect(m_login, &QProcess::finished, this, [=](int code, QProcess::ExitStatus st) {
        const bool ok = code == 0 && st == QProcess::NormalExit;
        end(ok ? tr("Angemeldet.") : tr("Anmeldung nicht abgeschlossen. Bitte noch einmal versuchen."), ok);
    });
    connect(m_login, &QProcess::errorOccurred, this, [=](QProcess::ProcessError e) {
        if (e == QProcess::FailedToStart)
            end(sys::rcloneMissing(), false);
    });
    // rclone öffnet den Browser selbst und legt den Zugang in seiner eigenen Konfiguration ab
    m_login->setStandardInputFile(QProcess::nullDevice());
    m_login->start(program, {"config", "create", "notizblatt-pcloud", "pcloud"});
    if (m_login)
        emit loginChanged(tr("Warte auf die Anmeldung im Browser. Du kannst die Einstellungen solange schließen."));
#endif
}

void SyncService::cancelLogin()
{
#if QT_CONFIG(process)
    if (m_login)
        m_login->kill();
#endif
}

void SyncService::answer(const SyncAnswer &a)
{
    m_answer = a;
    syncNow();
}

void SyncService::syncSoon()
{
    if (m_cfg.mode != SyncConfig::Off && m_state != NeedLogin)
        m_soon.start();
}

void SyncService::syncNow()
{
    if (m_cfg.mode == SyncConfig::Off)
        return;
    if (m_thread) {
        m_again = true;
        return;
    }
    m_state = Running;
    m_message = tr("Gleiche mit pCloud ab …");
    emit stateChanged();
    const SyncConfig cfg = m_cfg;
    const QString root = paths::library();
    const QString data = QStandardPaths::writableLocation(QStandardPaths::AppDataLocation);
    // Eigene Datenbank pro Ziel, damit ein Wechsel nichts durcheinanderbringt
    const QString id = QString::fromLatin1(QCryptographicHash::hash((root + "|" + cfg.folder + "|" + cfg.remote + "|" + QString::number(cfg.mode)).toUtf8(),
                                                                    QCryptographicHash::Sha1).toHex().left(12));
    m_cancel = std::make_shared<std::atomic_bool>(false);
    const auto cancel = m_cancel;
    m_thread = QThread::create([this, cfg, root, data, id, cancel, prog = program, answer = std::exchange(m_answer, {})] {
        const auto be = cfg.mode == SyncConfig::Folder ? folderBackend(cfg.folder) : rcloneBackend(cfg.remote, prog);
        const SyncResult r = syncOnce(root, *be, data + "/abgleich-" + id + ".json", data + "/Papierkorb", answer, cancel.get());
        QMetaObject::invokeMethod(this, [this, r] { finished(r); });
    });
    m_thread->start(QThread::LowPriority);
}

void SyncService::finished(const SyncResult &r)
{
    m_thread->wait();
    m_thread->deleteLater();
    m_thread = nullptr;
    m_stuck.clear();
    for (const QString &f : r.stuck)
        if (m_last.stuck.contains(f))
            m_stuck << f;
    m_last = r;
    if (r.ok) {
        m_state = Idle;
        m_message = tr("Mit pCloud abgeglichen um %1").arg(lang::time(QTime::currentTime()));
    } else if (r.error == noLogin() || r.error == oldLogin()) {
        // Kein Fehler, sondern ein fehlender Schritt: nicht alle zwei Minuten neu versuchen
        m_state = NeedLogin;
        m_message = r.error;
        m_periodic.stop();
        m_again = false;
    } else {
        m_state = Error;
        m_message = r.error;
    }
    emit stateChanged();
    if (r.down || r.trashed || !r.conflicts.isEmpty())
        emit filesChanged();
    if (!r.conflicts.isEmpty())
        emit conflicts(r.conflicts);
    if (m_again) {
        m_again = false;
        syncSoon();
    }
}
