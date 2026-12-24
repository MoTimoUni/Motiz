#pragma once
// Abgleich des Notizordners mit pCloud, in beide Richtungen.
//
// Zwei Wege: ein Ordner (pCloud Drive ist als Laufwerk eingehängt) oder rclone (ohne pCloud-Programm).
// Grundsätze:
//  - Es geht nie etwas verloren: Bei Änderungen auf beiden Seiten bleiben beide Fassungen erhalten.
//  - Gelöschtes wandert in einen Papierkorb, statt endgültig zu verschwinden.
//  - Ist die Gegenseite nicht erreichbar oder verdächtig leer, passiert gar nichts.

#include "Platform.h"

#include <QDateTime>
#include <QHash>
#include <QMap>
#include <QObject>
#include <QThread>
#include <QTimer>
#include <atomic>
#include <memory>

struct RemoteFile {
    qint64 size = 0;
    qint64 mtime = 0; // Sekunden seit 1970
    bool operator==(const RemoteFile &) const = default;
};
using FileMap = QMap<QString, RemoteFile>; // relativer Pfad -> Angaben

class SyncBackend {
public:
    virtual ~SyncBackend() = default;
    virtual bool list(FileMap &out, bool &initialized, QString *err) = 0;
    virtual bool init(QString *err) = 0; // Zielordner und Markierung anlegen
    virtual bool get(const QString &rel, const QString &localTo, QString *err) = 0;
    virtual bool put(const QString &localFrom, const QString &rel, QString *err) = 0;
    virtual bool trash(const QString &rel, QString *err) = 0;
    virtual bool stat(const QString &rel, RemoteFile &out, QString *err) = 0;
};

// Fehlertexte von rclone, die heißen: Es fehlt (wieder) die Anmeldung. Leer, wenn es etwas anderes ist.
QString loginProblem(const QString &rcloneError);

std::unique_ptr<SyncBackend> folderBackend(const QString &root);
std::unique_ptr<SyncBackend> rcloneBackend(const QString &remote, const QString &program = QStringLiteral("rclone"));

struct SyncResult {
    bool ok = false;
    QString error;
    int up = 0, down = 0, trashed = 0;
    QStringList conflicts;
    bool any() const { return up || down || trashed || !conflicts.isEmpty(); }
};

// Ein Durchlauf. dbFile merkt sich den letzten gemeinsamen Stand.
SyncResult syncOnce(const QString &localRoot, SyncBackend &backend, const QString &dbFile, const QString &localTrash,
                    bool allowMassDelete = false, const std::atomic_bool *cancel = nullptr);

struct SyncConfig {
    enum Mode { Off, Folder, Rclone } mode = Off;
    QString folder;  // Mode Folder
    QString remote;  // Mode Rclone, z. B. "notizblatt-pcloud:Applications/Motiz"
    // Ohne Angabe dort, wo pCloud auch andere Programme ablegt. Nie die oberste Ebene: das würde die ganze Cloud abgleichen.
    static QString defaultPath(const QString &name = QStringLiteral("Motiz")) { return "Applications/" + name; }
    static QString remoteFor(const QString &path, const QString &name = QStringLiteral("Motiz")); // Eingabe des Benutzers -> remote
    static QString folderFor(const QString &picked, const QString &drive, const QString &name = QStringLiteral("Motiz"));
    QString remotePath() const { return remote.section(u':', 1); }
    static SyncConfig load();
    void save() const;
};

class QProcess;

class SyncService : public QObject {
    Q_OBJECT
public:
    enum State { Off, Idle, Running, Error, NeedLogin };
    explicit SyncService(QObject *parent = nullptr);
    ~SyncService() override;

    void reload();             // Einstellungen neu lesen
    void syncSoon();           // nach dem Speichern
    void syncNow();
    State state() const { return m_state; }
    QString message() const { return m_message; }

    // Anmeldung bei pCloud im Browser. Läuft hier statt im Einstellungsfenster, damit sie weitergeht,
    // wenn man es schließt, um den Browser zu sehen.
    void login();
    void cancelLogin();
    bool loggingIn() const { return m_login; }
    QString program = sys::rclone(); // für Tests austauschbar

signals:
    void stateChanged();
    void loginChanged(const QString &text);
    void filesChanged();       // es wurden Dateien heruntergeladen
    void conflicts(const QStringList &files);

private:
    void finished(const SyncResult &r);
    SyncConfig m_cfg;
    State m_state = Off;
    QString m_message;
    QTimer m_soon, m_periodic;
    QThread *m_thread = nullptr;
    std::shared_ptr<std::atomic_bool> m_cancel;
    bool m_again = false;
    QProcess *m_login = nullptr;
};

// Übliche Orte, an denen pCloud Drive eingehängt ist
QString findPCloudDrive();
