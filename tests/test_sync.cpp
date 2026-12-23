// Abgleich mit pCloud: beide Wege, Konflikte, Löschungen und Notbremsen.
#include "core/Document.h"
#include "core/Sync.h"

#include <QtTest>

class TestSync : public QObject {
    Q_OBJECT
    std::unique_ptr<QTemporaryDir> d;
    QString L, R, db, trash;

    static void put(const QString &p, const QByteArray &b, int ageSecs = 0)
    {
        QVERIFY(paths::writeAtomically(p, b, nullptr));
        if (ageSecs) {
            QFile f(p);
            QVERIFY(f.open(QIODevice::ReadWrite));
            f.setFileTime(QDateTime::currentDateTime().addSecs(-ageSecs), QFileDevice::FileModificationTime);
        }
    }
    static QByteArray get(const QString &p)
    {
        QFile f(p);
        return f.open(QIODevice::ReadOnly) ? f.readAll() : QByteArray("FEHLT");
    }
    std::unique_ptr<SyncBackend> backend() const
    {
        if (QByteArray(QTest::currentDataTag()) == "rclone")
            return rcloneBackend(R); // rclone mit lokalem Pfad: gleiche Befehle wie bei pCloud
        return folderBackend(R);
    }
    SyncResult sync(bool mass = false)
    {
        auto b = backend();
        return syncOnce(L, *b, db, trash, mass);
    }
    static void both()
    {
        QTest::addColumn<int>("x");
        QTest::newRow("ordner") << 0;
        QTest::newRow("rclone") << 1;
    }

private slots:
    void init()
    {
        d = std::make_unique<QTemporaryDir>();
        L = d->filePath("lokal");
        R = d->filePath("wolke/Notizblatt");
        QDir().mkpath(L);
        QDir().mkpath(d->filePath("wolke"));
        db = d->filePath("db.json");
        trash = d->filePath("weg");
    }

    void bothDirections_data() { both(); }
    void bothDirections()
    {
        put(L + "/Mathe/Übung 1.pdf", "eins", 100);
        SyncResult r = sync();
        QVERIFY2(r.ok, qPrintable(r.error));
        QCOMPARE(get(R + "/Mathe/Übung 1.pdf"), "eins");
        put(R + "/Skript.pdf", "aus der wolke", 50);
        put(R + "/bild.jpg", "egal");
        r = sync();
        QVERIFY2(r.ok, qPrintable(r.error));
        QCOMPARE(r.down, 1);
        QCOMPARE(get(L + "/Skript.pdf"), "aus der wolke");
        QVERIFY(!QFile::exists(L + "/bild.jpg"));
        // Änderung hier -> dort, danach Ruhe
        put(L + "/Skript.pdf", "bearbeitet!");
        QCOMPARE(sync().up, 1);
        QCOMPARE(get(R + "/Skript.pdf"), "bearbeitet!");
        r = sync();
        QVERIFY(r.ok && !r.any());
    }

    void conflictKeepsBoth_data() { both(); }
    void conflictKeepsBoth()
    {
        put(L + "/a.pdf", "basis", 100);
        QVERIFY(sync().ok);
        put(L + "/a.pdf", "lokal neu", 20);
        put(R + "/a.pdf", "wolke neu!", 10);
        const SyncResult r = sync();
        QVERIFY2(r.ok, qPrintable(r.error));
        QCOMPARE(r.conflicts.size(), 1);
        QCOMPARE(get(L + "/a.pdf"), "lokal neu");
        QCOMPARE(get(R + "/a.pdf"), "lokal neu");
        QCOMPARE(get(L + "/" + r.conflicts[0]), "wolke neu!");
        QCOMPARE(get(R + "/" + r.conflicts[0]), "wolke neu!");
        QVERIFY(!sync().any());
    }

    void deletionGoesToTrash_data() { both(); }
    void deletionGoesToTrash()
    {
        put(L + "/a.pdf", "A", 100);
        put(L + "/b.pdf", "B", 100);
        put(L + "/c.pdf", "C", 100);
        QVERIFY(sync().ok);
        QFile::remove(L + "/a.pdf");
        QFile::remove(R + "/b.pdf");
        const SyncResult r = sync();
        QVERIFY2(r.ok, qPrintable(r.error));
        QCOMPARE(r.trashed, 2);
        QVERIFY(!QFile::exists(R + "/a.pdf") && !QFile::exists(L + "/b.pdf"));
        QCOMPARE(QDir(R + "/Papierkorb").entryList({"*a.pdf"}).size(), 1);
        QCOMPARE(QDir(trash).entryList({"*b.pdf"}).size(), 1);
        QVERIFY(!sync().any());
    }

    void editWinsOverDeletion_data() { both(); }
    void editWinsOverDeletion()
    {
        put(L + "/a.pdf", "A", 100);
        QVERIFY(sync().ok);
        QFile::remove(R + "/a.pdf");
        put(L + "/a.pdf", "A bearbeitet");
        QCOMPARE(sync().up, 1);
        QCOMPARE(get(R + "/a.pdf"), "A bearbeitet");
    }

    void unmountedDriveTouchesNothing_data() { both(); }
    void unmountedDriveTouchesNothing()
    {
        for (int i = 0; i < 4; ++i)
            put(L + QStringLiteral("/%1.pdf").arg(i), "x", 100);
        QVERIFY(sync().ok);
        QDir(d->filePath("wolke")).removeRecursively(); // Laufwerk weg
        SyncResult r = sync();
        QVERIFY(!r.ok);
        QDir().mkpath(R); // leerer Einhängepunkt
        r = sync();
        QVERIFY(!r.ok);
        QCOMPARE(QDir(L).entryList({"*.pdf"}).size(), 4);
    }

    void massDeletionStops_data() { both(); }
    void massDeletionStops()
    {
        for (int i = 0; i < 10; ++i)
            put(L + QStringLiteral("/%1.pdf").arg(i), "x", 100);
        QVERIFY(sync().ok);
        for (int i = 0; i < 8; ++i)
            QFile::remove(R + QStringLiteral("/%1.pdf").arg(i));
        QVERIFY(!sync().ok);
        QCOMPARE(QDir(L).entryList({"*.pdf"}).size(), 10);
        QVERIFY(sync(true).ok);
        QCOMPARE(QDir(L).entryList({"*.pdf"}).size(), 2);
    }

    void firstSyncWithExistingFiles_data() { both(); }
    void firstSyncWithExistingFiles()
    {
        put(L + "/gleich.pdf", "same", 100);
        put(R + "/gleich.pdf", "same", 500);
        put(L + "/anders.pdf", "L", 100);
        put(R + "/anders.pdf", "R", 100);
        const SyncResult r = sync();
        QVERIFY2(r.ok, qPrintable(r.error));
        QCOMPARE(r.conflicts.size(), 1);
        QCOMPARE(QDir(L).entryList({"*.pdf"}).size(), 3);
    }
};

QTEST_MAIN(TestSync)
#include "test_sync.moc"
