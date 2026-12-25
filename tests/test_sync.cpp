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
    SyncResult sync(SyncAnswer::Kind kind = SyncAnswer::None, const QStringList &files = {})
    {
        auto b = backend();
        return syncOnce(L, *b, db, trash, {kind, files});
    }
    static int pdfs(const QString &dir) { return int(QDir(dir).entryList({"*.pdf"}, QDir::Files).size()); }
    // Zehn Dateien abgeglichen, dann auf einer Seite 0 bis 7 außerhalb von Motiz gelöscht
    void lose(const QString &side)
    {
        for (int i = 0; i < 10; ++i)
            put(L + QStringLiteral("/%1.pdf").arg(i), "x", 100);
        QVERIFY(sync().ok);
        for (int i = 0; i < 8; ++i)
            QVERIFY(QFile::remove(side + QStringLiteral("/%1.pdf").arg(i)));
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
        R = d->filePath("wolke/Motiz");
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

    // Viele Dateien außerhalb von Motiz gelöscht: nichts löschen, fragen, den Rest trotzdem abgleichen
    void massDeletionAsks_data() { both(); }
    void massDeletionAsks()
    {
        lose(R);
        put(L + "/neu.pdf", "neu");
        put(R + "/9.pdf", "dort geändert");
        SyncResult r = sync();
        QVERIFY(!r.ok);
        QCOMPARE(int(r.problem), int(SyncResult::Missing));
        QCOMPARE(r.missingThere.size(), 8);
        QVERIFY(r.missingHere.isEmpty());
        QCOMPARE(pdfs(L), 11);
        QCOMPARE(get(R + "/neu.pdf"), "neu");
        QCOMPARE(get(L + "/9.pdf"), "dort geändert");
        // Viele neue Dateien ändern das Verhältnis, gefragt bleibt gefragt
        for (int i = 0; i < 20; ++i)
            put(L + QStringLiteral("/viel%1.pdf").arg(i), "y");
        for (int i = 0; i < 2; ++i) {
            r = sync();
            QCOMPARE(r.missingThere.size(), 8);
            QCOMPARE(r.trashed, 0);
        }
        // Ja gilt nur für das, was man gesehen hat: „0“ ist inzwischen bearbeitet
        put(L + "/0.pdf", "weitergeschrieben");
        const QStringList seen = r.missingThere;
        r = sync(SyncAnswer::Remove, seen);
        QVERIFY2(r.ok, qPrintable(r.error));
        QCOMPARE(r.trashed, 7);
        QCOMPARE(get(R + "/0.pdf"), "weitergeschrieben");
        QCOMPARE(pdfs(L), 24);
        QCOMPARE(QDir(trash).entryList({"*.pdf"}).size(), 7);
        r = sync();
        QVERIFY(r.ok && !r.any());
    }
    void missingHereToo_data() { both(); }
    void missingHereToo()
    {
        lose(L);
        SyncResult r = sync();
        QCOMPARE(r.missingHere.size(), 8);
        QVERIFY(r.missingThere.isEmpty());
        QCOMPARE(pdfs(R), 10);
        // Wiederherstellen, und danach ist Ruhe
        r = sync(SyncAnswer::Restore, r.missingHere);
        QVERIFY2(r.ok, qPrintable(r.error));
        QCOMPARE(r.down, 8);
        QCOMPARE(pdfs(L), 10);
        r = sync();
        QVERIFY(r.ok && !r.any());
        // Auf beiden Seiten etwas weg
        for (int i = 0; i < 4; ++i)
            QVERIFY(QFile::remove(L + QStringLiteral("/%1.pdf").arg(i)) && QFile::remove(R + QStringLiteral("/%1.pdf").arg(i + 4)));
        r = sync();
        QCOMPARE(r.missingHere.size(), 4);
        QCOMPARE(r.missingThere.size(), 4);
        r = sync(SyncAnswer::Remove, r.missingHere + r.missingThere);
        QVERIFY2(r.ok, qPrintable(r.error));
        QCOMPARE(pdfs(L), 2);
        QCOMPARE(pdfs(R), 2);
        QCOMPARE(QDir(R + "/Papierkorb").entryList({"*.pdf"}).size(), 4);
    }
    void leaveAsIs_data() { both(); }
    void leaveAsIs()
    {
        lose(R);
        SyncResult r = sync(SyncAnswer::Leave, sync().missingThere);
        QVERIFY2(r.ok, qPrintable(r.error));
        QVERIFY(!r.any());
        QCOMPARE(pdfs(L), 10);
        QCOMPARE(pdfs(R), 2);
        r = sync();
        QVERIFY(r.ok && !r.any());
        // Bearbeitet: ab da wieder dabei. Taucht eine drüben mit anderem Inhalt auf: beide Fassungen behalten
        put(L + "/0.pdf", "weitergeschrieben");
        put(R + "/1.pdf", "anders");
        r = sync();
        QVERIFY2(r.ok, qPrintable(r.error));
        QCOMPARE(get(R + "/0.pdf"), "weitergeschrieben");
        QCOMPARE(get(L + "/1.pdf"), "x");
        QCOMPARE(r.conflicts.size(), 1);
        QCOMPARE(get(L + "/" + r.conflicts[0]), "anders");
        // Hier gelöscht: vergessen, sonst nichts
        QVERIFY(QFile::remove(L + "/2.pdf"));
        r = sync();
        QVERIFY(r.ok && !r.any());
        QVERIFY(!sync().any());
    }
    // Der ganze Notizordner ist weg, aber es sind nur wenige Dateien
    void allGoneAsks()
    {
        for (int i = 0; i < 3; ++i)
            put(L + QStringLiteral("/%1.pdf").arg(i), "x", 100);
        QVERIFY(sync().ok);
        QVERIFY(QDir(L).removeRecursively() && QDir().mkpath(L));
        const SyncResult r = sync();
        QCOMPARE(int(r.problem), int(SyncResult::Missing));
        QCOMPARE(pdfs(R), 3);
        QVERIFY(sync(SyncAnswer::Restore, r.missingHere).ok);
        QCOMPARE(pdfs(L), 3);
    }
    void renewFolder_data() { both(); }
    void renewFolder()
    {
        put(L + "/a.pdf", "A", 100);
        put(L + "/b.pdf", "B", 100);
        QVERIFY(sync().ok);
        QVERIFY(QDir(R).removeRecursively()); // in pCloud gelöscht oder umbenannt
        SyncResult r = sync();
        QCOMPARE(int(r.problem), int(SyncResult::Replaced));
        QCOMPARE(pdfs(L), 2);
        QDir().mkpath(R);
        put(R + "/b.pdf", "anders", 50);
        put(R + "/c.pdf", "C", 50);
        QCOMPARE(int(sync(SyncAnswer::Remove).problem), int(SyncResult::Replaced));
        r = sync(SyncAnswer::Renew);
        QVERIFY2(r.ok, qPrintable(r.error));
        QCOMPARE(get(R + "/a.pdf"), "A");
        QCOMPARE(get(L + "/c.pdf"), "C");
        QCOMPARE(r.conflicts.size(), 1);
        QCOMPARE(get(L + "/" + r.conflicts[0]), "anders");
        r = sync();
        QVERIFY(r.ok && !r.any());
    }
    // Eine Datei klemmt: Der Rest geht durch, und man kann sie auslassen
    void stuckFileCanBeSkipped()
    {
        put(L + "/a.pdf", "A", 100);
        QVERIFY(sync().ok);
        QVERIFY(QDir().mkpath(R + "/b.pdf")); // ein Ordner, der so heißt wie die Datei
        put(R + "/b.pdf/x.txt", "x");
        put(L + "/b.pdf", "B", 100);
        put(L + "/c.pdf", "C", 100);
        SyncResult r = sync();
        QCOMPARE(int(r.problem), int(SyncResult::Other));
        QCOMPARE(r.stuck, QStringList("b.pdf"));
        QCOMPARE(get(R + "/c.pdf"), "C");
        r = sync(SyncAnswer::Leave, r.stuck);
        QVERIFY2(r.ok, qPrintable(r.error));
        QVERIFY(sync().ok);
        QCOMPARE(get(L + "/b.pdf"), "B");
        // Hindernis weg und Datei geändert: geht von selbst wieder
        QVERIFY(QDir(R + "/b.pdf").removeRecursively());
        put(L + "/b.pdf", "B neu");
        QVERIFY(sync().ok);
        QCOMPARE(get(R + "/b.pdf"), "B neu");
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
