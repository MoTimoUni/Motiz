#include "Updater.h"

#include <QCoreApplication>
#include <QDateTime>
#include <QDir>
#include <QJsonDocument>
#include <QJsonObject>
#include <QNetworkReply>
#include <QProcess>
#include <QRegularExpression>
#include <QSettings>
#include <QStandardPaths>
#include <QVersionNumber>

namespace {
// Unter diesen Namen fragen auch die alten Fassungen (bis 0.4 hieß das Programm Notizblatt)
#ifdef Q_OS_WIN
constexpr auto kId = "notizblatt";
#else
constexpr auto kId = "notizblatt-linux";
#endif
QString base() { return qEnvironmentVariable("NB_UPDATE_URL", "https://apps.piepwatch.de/update"); }
QString folder() { return QStandardPaths::writableLocation(QStandardPaths::CacheLocation) + "/update"; }
QNetworkRequest request(const QString &path)
{
    QNetworkRequest r(QUrl(base() + '/' + path));
    // Eine Weiterleitung wäre die Anmeldeseite und keine Auskunft
    r.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::ManualRedirectPolicy);
    r.setTransferTimeout(30000);
    return r;
}
int status(const QNetworkReply *r) { return r->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt(); }
} // namespace

std::function<bool(const QString &, const QStringList &)> Updater::launch = [](const QString &p, const QStringList &a) { return QProcess::startDetached(p, a); };

Updater::Updater(QObject *parent) : QObject(parent), m_exe(QCoreApplication::applicationFilePath())
{
    connect(&m_timer, &QTimer::timeout, this, [this] {
        m_timer.start(6 * 3600 * 1000);
        const QDateTime last = QSettings().value("update/checked").toDateTime(), now = QDateTime::currentDateTimeUtc();
        if (automatic() && (!last.isValid() || last > now || last.secsTo(now) > 20 * 3600))
            check(false);
    });
}

bool Updater::possible()
{
    if (qEnvironmentVariableIsSet("NB_UPDATE_URL"))
        return true;
#ifdef Q_OS_WIN
    return QFile::exists(QCoreApplication::applicationDirPath() + "/Entfernen.exe");
#else
    return QCoreApplication::applicationFilePath().startsWith("/usr/");
#endif
}

bool Updater::automatic() { return QSettings().value("update/auto", true).toBool(); }
void Updater::setAutomatic(bool on) { QSettings().setValue("update/auto", on); }

void Updater::start()
{
    if (possible())
        m_timer.start(5000);
}

QString Updater::file() const { return folder() + '/' + m_sha.left(16) + '-' + m_name; }

QString Updater::message() const
{
    switch (m_state) {
    case Checking: return tr("Sehe nach …");
    case Loading: return tr("Lade Version %1 … %2 %").arg(m_version).arg(m_percent);
#ifdef Q_OS_WIN
    case Ready: return tr("Version %1 ist geladen. Sie wird beim nächsten Schließen eingespielt.").arg(m_version);
#else
    case Ready: return m_error.isEmpty() ? tr("Version %1 ist geladen. Zum Installieren brauchst du dein Passwort.").arg(m_version) : m_error;
#endif
    case Installing: return tr("Installiere Version %1 …").arg(m_version);
    case Installed: return tr("Version %1 ist installiert. Sie läuft nach dem Neustart.").arg(m_version);
    case UpToDate: return tr("Du hast die neueste Version.");
    case Failed: return m_error;
    case Idle: break;
    }
    return {};
}

void Updater::set(State s, const QString &error)
{
    m_state = s;
    m_error = error;
    emit changed();
    if (s == Ready && error.isEmpty())
        emit ready();
}

void Updater::check(bool asked)
{
    if (m_state == Checking || m_state == Loading) {
        m_asked |= asked;
        return;
    }
    if (m_state == Ready || m_state == Installing || m_state == Installed)
        return;
    m_asked = asked;
    set(Checking);
    m_reply = m_net.get(request(QString(kId) + ".json"));
    connect(m_reply, &QNetworkReply::finished, this, &Updater::answered);
}

void Updater::answered()
{
    QNetworkReply *r = m_reply;
    r->deleteLater();
    m_reply.clear();
    const QJsonObject o = status(r) == 200 ? QJsonDocument::fromJson(r->read(64 * 1024)).object() : QJsonObject();
    m_version = o["version"].toString();
    m_name = o["file"].toString();
    m_sha = o["sha256"].toString().toLower();
    m_size = o["size"].toInteger();
    static const QRegularExpression name("^[A-Za-z0-9][A-Za-z0-9._-]{0,120}$"), sha("^[0-9a-f]{64}$");
    const QVersionNumber v = QVersionNumber::fromString(m_version);
    if (v.isNull() || !name.match(m_name).hasMatch() || !sha.match(m_sha).hasMatch() || m_size <= 0) {
        if (!m_asked)
            return set(Idle);
        return set(Failed, r->error() != QNetworkReply::NoError && !status(r) ? tr("apps.piepwatch.de ist nicht erreichbar. Bist du im Internet?")
                                                                              : tr("Gerade gibt es keine Auskunft über neue Versionen."));
    }
    if (v <= QVersionNumber::fromString(NB_VERSION)) {
        QSettings().setValue("update/checked", QDateTime::currentDateTimeUtc());
        QDir(folder()).removeRecursively(); // die eingespielte Datei wird nicht mehr gebraucht
        return set(m_asked ? UpToDate : Idle);
    }
    // Unter diesem Namen liegen nur vollständig geladene und geprüfte Dateien
    if (QFileInfo(file()).size() == m_size)
        return set(Ready);
    download();
}

void Updater::download()
{
    QDir(folder()).removeRecursively();
    QDir().mkpath(folder());
    m_part.setFileName(file() + ".teil");
    if (!m_part.open(QIODevice::WriteOnly | QIODevice::Truncate))
        return set(m_asked ? Failed : Idle, tr("Die neue Version lässt sich nicht speichern: %1").arg(m_part.errorString()));
    m_hash.reset();
    m_percent = 0;
    set(Loading);
    m_reply = m_net.get(request(QString(kId) + '/' + m_name));
    connect(m_reply, &QNetworkReply::readyRead, this, [this] {
        const QByteArray b = m_reply->readAll();
        m_hash.addData(b);
        if (m_part.write(b) != b.size() || m_part.size() > m_size)
            return m_reply->abort();
        if (const int p = int(m_part.size() * 100 / m_size); p != m_percent) {
            m_percent = p;
            emit changed();
        }
    });
    connect(m_reply, &QNetworkReply::finished, this, &Updater::downloaded);
}

void Updater::downloaded()
{
    QNetworkReply *r = m_reply;
    r->deleteLater();
    m_reply.clear();
    const bool flushed = m_part.flush();
    const bool ok = r->error() == QNetworkReply::NoError && status(r) == 200 && flushed && m_part.size() == m_size && m_hash.result().toHex() == m_sha.toLatin1();
    m_part.close();
    if (!ok || !m_part.rename(file())) {
        m_part.remove();
        return set(m_asked ? Failed : Idle, tr("Das Laden hat nicht geklappt. Versuch es später noch einmal."));
    }
    set(Ready);
}

void Updater::install()
{
    if (m_state != Ready)
        return;
#ifdef Q_OS_WIN
    emit installed(); // der Austausch passiert in closing()
#else
    set(Installing);
    auto *p = new QProcess(this);
    p->setProcessChannelMode(QProcess::MergedChannels);
    connect(p, &QProcess::errorOccurred, this, [=, this](QProcess::ProcessError e) {
        if (e != QProcess::FailedToStart)
            return;
        p->deleteLater();
        set(Ready, tr("Das geht hier nur im Terminal: sudo apt install %1").arg(file()));
    });
    connect(p, &QProcess::finished, this, [=, this](int code, QProcess::ExitStatus) {
        p->deleteLater();
        if (code == 126 || code == 127) // Passwortabfrage geschlossen oder abgelehnt
            return set(Ready, tr("Abgebrochen. Version %1 liegt weiter bereit.").arg(m_version));
        if (code) {
            const QString why = QString::fromLocal8Bit(p->readAll()).trimmed().section('\n', -1);
            return set(Ready, tr("Die Installation hat nicht geklappt: %1").arg(why));
        }
        set(Installed);
        emit installed();
    });
    p->start("pkexec", {"apt-get", "install", "-y", file()});
#endif
}

void Updater::closing(bool restart)
{
#ifdef Q_OS_WIN
    if (m_state == Ready)
        launch(file(), restart ? QStringList{"/S", "/START"} : QStringList{"/S"});
#else
    if (m_state == Installed && restart) // erst wenn dieses Programm weg ist, sonst öffnet sich nur das alte Fenster
        launch("/bin/sh", {"-c", "while kill -0 \"$1\" 2>/dev/null; do sleep 0.1; done; exec \"$2\"", "sh",
                           QString::number(QCoreApplication::applicationPid()), m_exe});
#endif
}
