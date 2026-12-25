// Suche in allen Dateien: findet, merkt sich, vergisst, und zählt wie die Suche im Dokument.
#include "helpers.h"

#include "core/TextIndex.h"

#include <QSaveFile>

class TestSearch : public QObject {
    Q_OBJECT
    std::unique_ptr<QTemporaryDir> d;
    struct Result {
        QVector<TextIndex::Found> files;
        int read = 0, unread = 0;
        const TextIndex::Found *of(const QString &name) const
        {
            for (const auto &f : files)
                if (QFileInfo(f.path).completeBaseName() == name)
                    return &f;
            return nullptr;
        }
        QStringList names() const
        {
            QStringList l;
            for (const auto &f : files)
                l << TextIndex::displayName(f.path, f.dir);
            return l;
        }
    };
    static void put(const QString &path, const QByteArray &data)
    {
        QDir().mkpath(QFileInfo(path).path());
        QFile f(path);
        QVERIFY(f.open(QIODevice::WriteOnly));
        f.write(data);
    }
    static QByteArray page(const QString &text) { return printedPdf({{Print{50, 100, 12, text}}}); }
    Result run(TextIndex &x, const QString &needle, const QStringList &files = {}, bool namesOnly = false)
    {
        Result r;
        const auto a = connect(&x, &TextIndex::found, this, [&](const QVector<TextIndex::Found> &l) {
            for (const auto &f : l) { // spätere Meldung ersetzt die frühere
                r.files.removeIf([&](const auto &o) { return o.path == f.path; });
                r.files << f;
            }
        });
        const auto b = connect(&x, &TextIndex::progress, this, [&](int, int n) { r.read = n; });
        QSignalSpy end(&x, &TextIndex::finished);
        x.search(needle, {{d->path() + "/Notizen", namesOnly}}, files);
        if (!end.wait(20000))
            qWarning("Suche wird nicht fertig");
        else
            r.unread = end[0][0].toInt();
        disconnect(a);
        disconnect(b);
        return r;
    }
private slots:
    void initTestCase()
    {
        QStandardPaths::setTestModeEnabled(true);
        QCoreApplication::setOrganizationName("nbtest");
        QCoreApplication::setApplicationName("suche" + QString::number(QCoreApplication::applicationPid()));
    }
    void init()
    {
        d = std::make_unique<QTemporaryDir>();
        QDir(TextIndex::cacheDir()).removeRecursively();
        const QString n = d->path() + "/Notizen/";
        put(n + "Skript.pdf", printedPdf(script()));
        put(n + "Biologie/Zelle und Kern.pdf", page("Der Zellkern enthält die DNA."));
        put(n + "Biologie/Originale/Zelle und Kern.pdf", page("Der Zellkern enthält die DNA. Alt."));
        put(n + "Papierkorb/Weg.pdf", page("Zellkern im Papierkorb"));
        DocState st;
        st.pages << blankPage(Template::Lined) << withItems(blankPage(Template::Grid), {makeText("Zellkern\nund Hülle, nochmal Zellkern", {60, 60, 300, 80}), makeTable({60, 300, 300, 100}, 2, 2)});
        put(n + "Notiz.pdf", writePdf(st));
        put(d->path() + "/Woanders.pdf", page("Mitochondrien und Zellkern"));
    }
    void cleanupTestCase() { QDir(TextIndex::cacheDir()).removeRecursively(); }

    void findsTextAndNames()
    {
        TextIndex x;
        const Result r = run(x, " zellkern ", {d->path() + "/Woanders.pdf", d->path() + "/gibtsnicht.pdf"});
        QCOMPARE(r.read, 4);
        QCOMPARE(r.unread, 0);
        QVERIFY(!r.of("Skript") && !r.of("Weg"));
        QCOMPARE(r.files.size(), 3);
        QCOMPARE(r.of("Zelle und Kern")->count, 1);
        const auto *n = r.of("Notiz");
        QCOMPARE(n->count, 1); // ein Textfeld zählt einmal, wie in der Suche im Dokument
        QCOMPARE(n->hits[0].page, 1);
        QCOMPARE(n->hits[0].text, QString("Zellkern und Hülle, nochmal Zellkern"));
        QVERIFY(r.of("Woanders"));
        // über Zeilenumbrüche hinweg
        QCOMPARE(run(x, "Zellkern und").files.size(), 1);
        QCOMPARE(run(x, "zelle 4").files.first().hits[0].page, 1);
        // Ordner und Dateinamen
        const Result b = run(x, "bio");
        QCOMPARE(b.names(), (QStringList{"Biologie", "Skript"})); // Zellbiologie steht im Text
        QVERIFY(b.files[0].dir && b.files[0].nameAt == 0);
        const Result k = run(x, "kern");
        QCOMPARE(k.files[0].nameAt, 10);
        QCOMPARE(k.files.first().count, 1);
        QCOMPARE(k.names().first(), QString("Zelle und Kern"));
        // Ein Buchstabe: nur Namen
        const Result one = run(x, "z");
        QVERIFY(one.of("Zelle und Kern") && one.of("Notiz") && one.of("Notiz")->count == 0);
        QVERIFY(run(x, "Quantenfeldtheorie").files.isEmpty());
    }
    void passagesShowTheHit()
    {
        TextIndex x;
        const Result r = run(x, "besitzt");
        const auto *s = r.of("Skript");
        QVERIFY(s && s->count > TextIndex::kMaxHits);
        QCOMPARE(s->hits.size(), TextIndex::kMaxHits);
        int page = -1, nth = 0;
        for (const TextIndex::Hit &h : s->hits) {
            QCOMPARE(h.text.mid(h.at, h.length), QString("besitzt"));
            nth = h.page == page ? nth + 1 : 0;
            page = h.page;
            QCOMPARE(h.nth, nth);
            QVERIFY(h.text.size() < 220 && !h.text.contains('\n'));
        }
        QVERIFY2(s->hits[1].text.startsWith("… ") && s->hits[1].text.endsWith(" …"), qPrintable(s->hits[1].text));
    }
    void readsEachFileOnce()
    {
        {
            TextIndex x;
            QCOMPARE(run(x, "Zellkern").read, 3);
            QCOMPARE(run(x, "Zellkern").read, 0);
        }
        // auch nach einem Neustart
        TextIndex x;
        Result r = run(x, "Zellkern");
        QCOMPARE(r.read, 0);
        QCOMPARE(r.files.size(), 2);
        // Geändertes wird neu gelesen
        const QString f = d->path() + "/Notizen/Biologie/Zelle und Kern.pdf";
        QTest::qWait(20);
        put(f, page("Jetzt geht es um Ribosomen."));
        r = run(x, "Zellkern");
        QCOMPARE(r.read, 1);
        QCOMPARE(r.files.size(), 1);
        QVERIFY(run(x, "Ribosomen").of("Zelle und Kern"));
        // Beschädigter Merkzettel: einfach neu lesen
        for (const QFileInfo &c : QDir(TextIndex::cacheDir()).entryInfoList(QDir::Files))
            put(c.absoluteFilePath(), fileHead(c.absoluteFilePath()));
        TextIndex y;
        r = run(y, "Ribosomen");
        QCOMPARE(r.read, 3);
        QVERIFY(r.of("Zelle und Kern"));
    }
    static QByteArray fileHead(const QString &p)
    {
        QFile f(p);
        return f.open(QIODevice::ReadOnly) ? f.read(f.size() / 2) : QByteArray();
    }
    void forgetsDeletedFiles()
    {
        {
            TextIndex x;
            run(x, "Zellkern");
        }
        QCOMPARE(QDir(TextIndex::cacheDir()).entryList(QDir::Files).size(), 3);
        QVERIFY(QFile::remove(d->path() + "/Notizen/Skript.pdf"));
        {
            TextIndex x;
            QCOMPARE(run(x, "Zellkern").read, 0);
            QTRY_COMPARE(QDir(TextIndex::cacheDir()).entryList(QDir::Files).size(), 2);
        }
    }
    void unreadableFiles()
    {
        put(d->path() + "/Notizen/Kaputt.pdf", "das ist keine PDF");
        TextIndex x;
        Result r = run(x, "kaputt");
        QCOMPARE(r.unread, 1);
        QVERIFY(r.of("Kaputt")); // am Namen gefunden
        r = run(x, "Zellkern");
        QCOMPARE(r.read, 0);
        QCOMPARE(r.unread, 1);
    }
    void namesOnlyReadsNothing()
    {
        TextIndex x;
        Result r = run(x, "kern", {}, true);
        QCOMPARE(r.read, 0);
        QCOMPARE(r.names(), QStringList{"Zelle und Kern"});
        QCOMPARE(QDir(TextIndex::cacheDir()).entryList(QDir::Files).size(), 0);
    }
    void copiesCountOnce()
    {
        // pCloud Drive spiegelt den Notizordner
        const QString mirror = d->path() + "/Spiegel";
        QDir().mkpath(mirror);
        QVERIFY(QFile::copy(d->path() + "/Notizen/Notiz.pdf", mirror + "/Notiz.pdf"));
        TextIndex x;
        QCOMPARE(run(x, "Zellkern", {mirror + "/Notiz.pdf"}).files.size(), 2);
    }
    void typingFasterThanReading()
    {
        for (int i = 0; i < 30; ++i)
            put(d->path() + "/Notizen/Viele/Datei " + QString::number(i) + ".pdf", page("Zellkern Nummer " + QString::number(i)));
        TextIndex x;
        QSignalSpy end(&x, &TextIndex::finished);
        QStringList late;
        connect(&x, &TextIndex::found, this, [&](const QVector<TextIndex::Found> &l) {
            for (const auto &f : l)
                for (const auto &h : f.hits)
                    late << h.text.mid(h.at, h.length);
        });
        for (const char *s : {"Ze", "Zel", "Zell", "Zellk"}) {
            x.search(s, {{d->path() + "/Notizen"}}, {});
            QTest::qWait(3);
        }
        late.clear();
        x.search("Zellkern N", {{d->path() + "/Notizen"}}, {});
        QTRY_COMPARE(end.size(), 1);
        QCOMPARE(late, QStringList(30, "Zellkern N"));
        // Abbrechen und mitten im Lesen beenden
        x.search("Zellkern", {{d->path() + "/Notizen"}}, {});
        x.stop();
        QTest::qWait(50);
        QCOMPARE(end.size(), 1);
        QVERIFY(!x.running());
        x.search("Mitochondrien", {{d->path() + "/Notizen"}}, {});
    }
};
QTEST_MAIN(TestSearch)
#include "test_search.moc"
