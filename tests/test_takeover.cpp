// Umstieg von Notizblatt auf Motiz: Einstellungen, Notizordner, ungesicherte Änderungen und Abgleichstand kommen mit.
#include "core/Document.h"
#include "core/Language.h"
#include "core/Sync.h"
#include "core/TakeOver.h"

#include <QtTest>

class TestTakeOver : public QObject {
    Q_OBJECT
    QString m_own = "MotizUmzug" + QString::number(QCoreApplication::applicationPid()), m_old = "NotizblattUmzug" + QString::number(QCoreApplication::applicationPid());
    std::unique_ptr<QTemporaryDir> m_home;

    static QString data(const QString &name)
    {
        const QString d = QStandardPaths::writableLocation(QStandardPaths::AppDataLocation), app = QCoreApplication::applicationName();
        return QString(d).replace("/" + app + "/" + app, "/" + name + "/" + name);
    }
    void removeData() const
    {
        for (const QString &n : {m_own, m_old})
            for (QString d : {data(n), QStandardPaths::writableLocation(QStandardPaths::CacheLocation)})
                QDir(QFileInfo(d.replace(m_own, n)).path()).removeRecursively();
    }
    std::unique_ptr<QSettings> old() const { return std::make_unique<QSettings>(QSettings::IniFormat, QSettings::UserScope, m_old, m_old); }

private slots:
    void init()
    {
        m_home = std::make_unique<QTemporaryDir>();
        qputenv("NB_HOME", m_home->path().toUtf8());
        QCoreApplication::setOrganizationName(m_own);
        QCoreApplication::setApplicationName(m_own);
        QSettings::setDefaultFormat(QSettings::IniFormat);
        QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, m_home->filePath("einstellungen"));
        QVERIFY(data(m_old).contains(m_old));
        removeData();
    }
    void cleanup() { removeData(); }

    void firstInstall()
    {
        QVERIFY(!takeOver(m_old));
        QVERIFY(QSettings().allKeys().isEmpty());
        QCOMPARE(paths::library(), m_home->path() + "/Motiz");
        QCOMPARE(SyncConfig::load().remotePath(), QString("Applications/Motiz"));
    }
    void everythingMovesAlong()
    {
        const QString notes = m_home->path() + "/" + m_old;
        QVERIFY(paths::writeAtomically(notes + "/Mathe.pdf", "eins", nullptr));
        QVERIFY(paths::writeAtomically(data(m_old) + "/Rettung/offen.json", "ungesichert", nullptr));
        QVERIFY(paths::writeAtomically(data(m_old) + "/abgleich-1.json", "stand", nullptr));
        {
            auto s = old();
            s->setValue("version", "0.4.2");
            s->setValue("dark", true);
            s->setValue("recent", QStringList{notes + "/Mathe.pdf"});
            s->setValue("wheel/pos", QPointF(0.5, 0.25));
            s->setValue("sync/mode", int(SyncConfig::Rclone));
            s->setValue("sync/remote", "notizblatt-pcloud:");
        }
        QVERIFY(takeOver(m_old));
        QCOMPARE(paths::library(), notes);
        QCOMPARE(QSettings().value("dark").toBool(), true);
        QCOMPARE(QSettings().value("recent").toStringList(), QStringList{notes + "/Mathe.pdf"});
        QCOMPARE(QSettings().value("wheel/pos").toPointF(), QPointF(0.5, 0.25));
        QCOMPARE(SyncConfig::load().remote, "notizblatt-pcloud:Applications/" + m_old); // derselbe Ordner in der Cloud
        QVERIFY(QFile::exists(data(m_own) + "/Rettung/offen.json"));
        QVERIFY(QFile::exists(data(m_own) + "/abgleich-1.json"));
        QVERIFY(QFile::exists(notes + "/Mathe.pdf"));
        lang::start(); // bisher gab es nur Deutsch, dabei bleibt es
        QVERIFY(!lang::english());
        // Nur einmal: Danach gelten die eigenen Einstellungen
        QSettings().setValue("dark", false);
        QVERIFY(!takeOver(m_old));
        QCOMPARE(QSettings().value("dark").toBool(), false);
    }
    void chosenFoldersStay()
    {
        {
            auto s = old();
            s->setValue("library", m_home->path() + "/Uni");
            s->setValue("sync/remote", "notizblatt-pcloud:Uni/Notizen");
            s->setValue("sync/folder", m_home->path() + "/Wolke");
        }
        QVERIFY(takeOver(m_old));
        QCOMPARE(paths::library(), m_home->path() + "/Uni");
        QCOMPARE(SyncConfig::load().remotePath(), QString("Uni/Notizen"));
        QCOMPARE(SyncConfig::load().folder, m_home->path() + "/Wolke");
    }
    void onlyTheNotesAreLeft()
    {
        QVERIFY(paths::writeAtomically(m_home->path() + "/" + m_old + "/Mathe.pdf", "eins", nullptr));
        QVERIFY(takeOver(m_old));
        QCOMPARE(paths::library(), m_home->path() + "/" + m_old);
    }
    void secondDeviceFindsTheNotes()
    {
        const QString drive = m_home->path() + "/pCloudDrive";
        QVERIFY(QDir().mkpath(drive));
        QCOMPARE(SyncConfig::folderFor({}, drive), drive + "/Applications/Motiz");
        QVERIFY(QDir().mkpath(drive + "/Applications/Notizblatt"));
        QCOMPARE(SyncConfig::folderFor({}, drive), drive + "/Applications/Notizblatt");
        QVERIFY(QDir().mkpath(drive + "/Applications/Motiz"));
        QCOMPARE(SyncConfig::folderFor(drive, drive), drive + "/Applications/Motiz");
    }
};
QTEST_MAIN(TestTakeOver)
#include "test_takeover.moc"
