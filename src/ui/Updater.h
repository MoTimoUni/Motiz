#pragma once
// Neue Fassungen von apps.piepwatch.de holen und einspielen. Windows tauscht sich beim Schließen selbst aus,
// unter Linux installiert apt das Paket und fragt dafür nach dem Passwort.

#include <QCryptographicHash>
#include <QFile>
#include <QNetworkAccessManager>
#include <QPointer>
#include <QTimer>
#include <functional>

class QNetworkReply;

class Updater : public QObject {
    Q_OBJECT
public:
    enum State { Idle, Checking, Loading, Ready, Installing, Installed, UpToDate, Failed };
    explicit Updater(QObject *parent = nullptr);
    static bool possible();                  // nur die installierte Fassung, keine selbst gebaute
    static bool automatic();
    static void setAutomatic(bool on);
    void start();                            // kurz nach dem Start und dann alle paar Stunden nachsehen
    void check(bool asked);                  // asked: auch sagen, dass es nichts Neues gibt
    void install();                          // geladene Fassung einspielen; unter Windows genügt restart()
    void closing(bool restart);              // Fenster ist zu: jetzt dürfen die Dateien ersetzt werden
    State state() const { return m_state; }
    bool failed() const { return !m_error.isEmpty(); }
    QString version() const { return m_version; }
    QString message() const;
    QString file() const;                    // geladene Datei

    static std::function<bool(const QString &, const QStringList &)> launch; // startet ein Programm, das weiterläuft
signals:
    void changed();
    void ready();                            // neue Fassung liegt bereit
    void installed();                        // eingespielt, Neustart fehlt noch
private:
    void set(State s, const QString &error = {});
    void answered();
    void download();
    void downloaded();

    QNetworkAccessManager m_net;
    QPointer<QNetworkReply> m_reply;
    QTimer m_timer;
    State m_state = Idle;
    bool m_asked = false;
    QString m_version, m_name, m_sha, m_error, m_exe;
    qint64 m_size = 0;
    QFile m_part;
    QCryptographicHash m_hash{QCryptographicHash::Sha256};
    int m_percent = 0;
};
