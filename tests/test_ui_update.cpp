// Neue Fassungen finden, laden, prüfen und einspielen, gegen einen nachgestellten Server.
#include "uihelpers.h"
#include "ui/Stage.h"
#include "ui/Updater.h"

#include <QTcpServer>
#include <QTcpSocket>

class TestUiUpdate : public QObject {
    Q_OBJECT
    QTcpServer m_server;
    QHash<QByteArray, QByteArray> m_files; // Pfad -> Inhalt; fehlt er, kommt wie im Portal die Anmeldung
    QList<QByteArray> m_asked;
    QList<QPair<QString, QStringList>> m_started;
#ifdef Q_OS_WIN
    const QByteArray m_id = "notizblatt", m_file = "motiz-9.exe";
#else
    const QByteArray m_id = "notizblatt-linux", m_file = "motiz-9.deb";
#endif
    void offer(const QByteArray &version, const QByteArray &data, QByteArray sha = {})
    {
        if (sha.isEmpty())
            sha = QCryptographicHash::hash(data, QCryptographicHash::Sha256).toHex();
        m_files.clear();
        m_files["/update/" + m_id + ".json"] = "{\"version\":\"" + version + "\",\"file\":\"" + m_file + "\",\"size\":" + QByteArray::number(data.size()) + ",\"sha256\":\"" + sha + "\"}";
        m_files["/update/" + m_id + "/" + m_file] = data;
    }
private slots:
    void initTestCase()
    {
        QVERIFY(m_server.listen(QHostAddress::LocalHost));
        qputenv("NB_UPDATE_URL", "http://127.0.0.1:" + QByteArray::number(m_server.serverPort()) + "/update");
        Updater::launch = [this](const QString &p, const QStringList &a) { m_started << qMakePair(p, a); return true; };
        connect(&m_server, &QTcpServer::newConnection, this, [this] {
            QTcpSocket *s = m_server.nextPendingConnection();
            connect(s, &QTcpSocket::disconnected, s, &QObject::deleteLater);
            connect(s, &QTcpSocket::readyRead, this, [this, s] {
                const QByteArray path = s->readAll().split(' ').value(1);
                m_asked << path;
                if (m_files.contains(path))
                    s->write("HTTP/1.1 200 OK\r\nContent-Length: " + QByteArray::number(m_files[path].size()) + "\r\nConnection: close\r\n\r\n" + m_files[path]);
                else
                    s->write("HTTP/1.1 302 Found\r\nLocation: /login\r\nContent-Length: 0\r\nConnection: close\r\n\r\n");
                s->disconnectFromHost();
            });
        });
    }
    void init()
    {
        m_asked.clear();
        m_started.clear();
        QDir(QStandardPaths::writableLocation(QStandardPaths::CacheLocation) + "/update").removeRecursively();
    }
    void nothingNew()
    {
        Ui u;
        Updater *up = u.w->updater();
        offer(NB_VERSION, "gleich");
        up->check(false);
        QTRY_COMPARE(up->state(), Updater::Idle);
        QCOMPARE(m_asked.size(), 1); // nur nachgesehen, nichts geladen
        offer("0.0.9", "älter");
        up->check(true);
        QTRY_COMPARE(up->state(), Updater::UpToDate);
        QVERIFY(QSettings().value("update/checked").toDateTime().isValid());
        // Keine Auskunft: von selbst schweigen, auf Nachfrage Bescheid geben
        m_files.clear();
        up->check(false);
        QTRY_COMPARE(up->state(), Updater::Idle);
        up->check(true);
        QTRY_COMPARE(up->state(), Updater::Failed);
        QVERIFY(!up->message().isEmpty());
        u.w->close();
        QVERIFY(m_started.isEmpty());
    }
    void damagedOrForeign()
    {
        Ui u;
        Updater *up = u.w->updater();
        offer("9.0.0", "kaputt", QByteArray(64, 'a'));
        up->check(true);
        QTRY_COMPARE(up->state(), Updater::Failed);
        QVERIFY(!QFile::exists(up->file()));
        // Dateinamen mit Weg aus dem Ordner heraus gelten nicht
        offer("9.0.0", "x");
        m_files["/update/" + m_id + ".json"].replace(m_file, "../../boese.exe");
        m_asked.clear();
        up->check(true);
        QTRY_COMPARE(up->state(), Updater::Failed);
        QCOMPARE(m_asked.size(), 1);
        u.w->close();
        QVERIFY(m_started.isEmpty());
    }
    void loadAndInstall()
    {
        Ui u;
        Updater *up = u.w->updater();
        const QByteArray data(3'000'000, 'n');
        offer("9.0.0", data);
        up->check(false);
        QTRY_COMPARE_WITH_TIMEOUT(up->state(), Updater::Ready, 10000);
        QCOMPARE(up->version(), QString("9.0.0"));
        QCOMPARE(fileBytes(up->file()), data);
        const Toast *t = u.w->findChild<Toast *>();
        QVERIFY(t->isVisible() && t->text().contains("9.0.0"));
        u.shot("neue-version");
        u.w->openSettings(3);
        QTest::qWait(300);
        auto *state = u.find<QLabel>("update-state");
        QVERIFY(state && state->text().contains("9.0.0"));
        for (QScrollArea *a : u.w->findChildren<QScrollArea *>())
            if (a->isAncestorOf(state))
                a->ensureWidgetVisible(state, 0, 200);
        u.shot("neue-version-einstellungen");
        // Ein zweites Fenster (nächster Start) lädt nicht noch einmal
        m_asked.clear();
        Updater again;
        again.check(false);
        QTRY_COMPARE(again.state(), Updater::Ready);
        QCOMPARE(m_asked.size(), 1);
#ifdef Q_OS_WIN
        // Beim Schließen von selbst, ohne danach zu öffnen
        u.w->close();
        QCOMPARE(m_started.size(), 1);
        QCOMPARE(m_started[0].first, up->file());
        QCOMPARE(m_started[0].second, QStringList{"/S"});
        // Auf Wunsch sofort und mit Neustart
        m_started.clear();
        u.w->show();
        t->button()->click();
        QTRY_VERIFY(!u.w->isVisible());
        QCOMPARE(m_started.size(), 1);
        QCOMPARE(m_started[0].second, (QStringList{"/S", "/START"}));
#else
        // Ohne Passwort passiert nichts, auch beim Schließen nicht
        QTemporaryDir bin;
        const QByteArray path = qgetenv("PATH");
        const auto pkexec = [&](const QByteArray &sh) { QVERIFY(!fakeProgram(bin.path() + "/pkexec", sh, {}).isEmpty()); };
        qputenv("PATH", bin.path().toUtf8() + ":" + path);
        pkexec("exit 126\n");
        up->install();
        QTRY_VERIFY(up->failed());
        QCOMPARE(up->state(), Updater::Ready);
        QVERIFY(u.w->isVisible());
        pkexec("echo 'E: Sperre belegt'\nexit 100\n");
        up->install();
        QTRY_VERIFY(up->state() == Updater::Ready && up->message().contains("Sperre belegt"));
        u.w->close();
        QVERIFY(m_started.isEmpty());
        u.w->show();
        // Mit Passwort: Paket installieren, dann neu starten
        pkexec("echo \"$@\" > '" + bin.path().toUtf8() + "/args'\n");
        up->install();
        QTRY_VERIFY(!u.w->isVisible());
        QCOMPARE(QString::fromUtf8(fileBytes(bin.path() + "/args")).trimmed(), "apt-get install -y " + up->file());
        QCOMPARE(m_started.size(), 1);
        QVERIFY(m_started[0].second.contains(QString::number(QCoreApplication::applicationPid())));
        qputenv("PATH", path);
#endif
    }
    // Zuletzt lief eine andere Version: einmal Bescheid geben
    void saysNewVersion()
    {
        Ui u;
        QCOMPARE(QSettings().value("version").toString(), QString(NB_VERSION));
        // Bis 0.4 hieß das Programm anders
        for (const auto &[before, says] : {std::pair{"0.4.2", "Notizblatt heißt jetzt Motiz"}, std::pair{"0.5.0-vorab", NB_VERSION}}) {
            QSettings().setValue("version", before);
            MainWindow w;
            w.show();
            QTRY_VERIFY(w.findChild<Toast *>()->isVisible() && w.findChild<Toast *>()->text().contains(says));
        }
    }
};
UI_TEST_MAIN(TestUiUpdate)
#include "test_ui_update.moc"
