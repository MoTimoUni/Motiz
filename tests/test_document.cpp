// Undo/Redo, Seitenoperationen, Autospeichern und Sicherungskopien.
#include "core/Document.h"
#include "helpers.h"

class TestDocument : public QObject {
    Q_OBJECT
    std::unique_ptr<QTemporaryDir> d;

    static QByteArray read(const QString &p)
    {
        QFile f(p);
        return f.open(QIODevice::ReadOnly) ? f.readAll() : QByteArray();
    }
    std::unique_ptr<Document> openFile(const QByteArray &pdf, const QString &name = "Skript.pdf")
    {
        const QString p = d->filePath(name);
        paths::writeAtomically(p, pdf, nullptr);
        return std::make_unique<Document>(PdfSource::stateFor(PdfSource::open(pdf)), p);
    }

private slots:
    void initTestCase()
    {
        QStandardPaths::setTestModeEnabled(true);
        QCoreApplication::setOrganizationName("nbtest");
        QCoreApplication::setApplicationName("nbtest");
    }
    void init() { d = std::make_unique<QTemporaryDir>(); }

    void undoRedo()
    {
        auto doc = openFile(foreignPdf(3));
        doc->setAutosave(false);
        QSignalSpy items(doc.get(), &Document::itemsChanged), pages(doc.get(), &Document::structureChanged);
        const ItemPtr s = makeStroke(PenKind::Ballpoint, {50, 50}, Qt::black, 2);
        doc->addItems(1, {s});
        QCOMPARE(items.size(), 1);
        doc->undo();
        QCOMPARE(doc->page(1).items.size(), 0);
        QCOMPARE(items.size(), 2);
        QCOMPARE(items.last()[1].toRectF(), s->bounds);
        doc->redo();
        QCOMPARE(doc->page(1).items.first(), s);
        QCOMPARE(pages.size(), 0);
        doc->removePages({0});
        QCOMPARE(doc->pageCount(), 2);
        doc->undo();
        QCOMPARE(doc->pageCount(), 3);
        // Geste = ein Schritt
        doc->beginGesture();
        doc->setItems(1, {}, s->bounds);
        doc->addItems(0, {s});
        doc->endGesture();
        doc->undo();
        QCOMPARE(doc->page(1).items.size(), 1);
        QCOMPARE(doc->page(0).items.size(), 0);
        // leere Geste erzeugt keinen Schritt
        const bool before = doc->canRedo();
        doc->beginGesture();
        doc->endGesture();
        QCOMPARE(doc->canRedo(), before);
    }

    void movePages()
    {
        auto doc = openFile(foreignPdf(5));
        doc->setAutosave(false);
        auto order = [&] {
            QString s;
            for (const auto &p : doc->state().pages)
                s += QString::number(p->srcPage);
            return s;
        };
        doc->movePages({0, 1}, 4);
        QCOMPARE(order(), "23014");
        doc->movePages({4}, 0);
        QCOMPARE(order(), "42301");
        doc->movePages({0}, 5);
        QCOMPARE(order(), "23014");
        doc->duplicatePages({2});
        QCOMPARE(order(), "230014");
        doc->removePages({0, 1, 2, 3, 4, 5}); // alles löschen geht nicht
        QCOMPARE(doc->pageCount(), 6);
    }

    void rotateRoundTrip()
    {
        auto doc = openFile(foreignPdf(1));
        doc->setAutosave(false);
        PageState p = doc->page(0);
        p.items << makeStroke(PenKind::Fountain, {60, 100}, Qt::red, 3) << makeText("Hallo", {200, 300, 100, 10})
                << makeShape(ShapeKind::Triangle, {100, 400, 80, 50}, Qt::blue);
        p.ext.r = 200;
        DocState st = doc->state();
        st.pages[0] = std::make_shared<const PageState>(p);
        doc->apply(st);
        const QImage before = paintPage(doc->page(0), 1.5);
        doc->rotatePages({0}, 90);
        const QImage turned = paintPage(doc->page(0), 1.5);
        QVERIFY(imageDiff(before.transformed(QTransform().rotate(90)), turned) < 0.35);
        // gespeichert sieht es genauso aus
        const auto s = PdfSource::open(writePdf(doc->state()));
        QVERIFY(imageDiff(turned, paintPage(*PdfSource::stateFor(s).pages[0], 1.5)) < 0.1);
        doc->rotatePages({0}, 270);
        QVERIFY(imageDiff(before, paintPage(doc->page(0), 1.5)) < 0.1);
    }

    void autosaveAndBackup()
    {
        const QByteArray orig = foreignPdf(2);
        auto doc = openFile(orig);
        QSignalSpy saved(doc.get(), &Document::saved);
        doc->addItems(0, {makeStroke(PenKind::Ballpoint, {50, 50}, Qt::black, 2)});
        QVERIFY(doc->hasUnsavedChanges());
        QVERIFY(saved.wait(5000));
        QVERIFY(!doc->hasUnsavedChanges());
        QCOMPARE(read(d->filePath("Originale/Skript.pdf")), orig);
        QCOMPARE(PdfSource::open(read(d->filePath("Skript.pdf")))->info(0).items.size(), 1);
        // zweites Öffnen legt keine weitere Kopie an
        const QByteArray now = read(d->filePath("Skript.pdf"));
        Document again(PdfSource::stateFor(PdfSource::open(now)), d->filePath("Skript.pdf"));
        again.addItems(1, {makeStroke(PenKind::Ballpoint, {50, 50}, Qt::black, 2)});
        QVERIFY(again.saveNow());
        QCOMPARE(QDir(d->filePath("Originale")).entryList(QDir::Files).size(), 1);
    }

    void backupAfterFlattenIsReallyTheOriginal()
    {
        const QByteArray orig = foreignPdf(1);
        auto doc = openFile(orig);
        doc->setAutosave(false);
        doc->addItems(0, {makeStroke(PenKind::Ballpoint, {50, 50}, Qt::black, 2)});
        QString e;
        QVERIFY2(doc->flatten({0}, &e), qPrintable(e));
        QCOMPARE(doc->page(0).items.size(), 0);
        QVERIFY(doc->saveNow());
        QCOMPARE(read(d->filePath("Originale/Skript.pdf")), orig);
        doc->undo();
        QCOMPARE(doc->page(0).items.size(), 1);
        QVERIFY(doc->saveNow());
        QCOMPARE(PdfSource::open(read(doc->path()))->info(0).items.size(), 1);
    }

    void externalChange()
    {
        auto doc = openFile(foreignPdf(2));
        doc->setAutosave(false);
        // ohne eigene Änderungen: neu laden
        QTest::qWait(20);
        paths::writeAtomically(doc->path(), foreignPdf(4), nullptr);
        doc->checkExternalChange();
        QCOMPARE(doc->pageCount(), 4);
        // mit eigenen Änderungen: beide Fassungen bleiben
        const QString old = doc->path();
        doc->addItems(0, {makeStroke(PenKind::Ballpoint, {50, 50}, Qt::black, 2)});
        QVERIFY(doc->saveNow());
        doc->addItems(0, {makeStroke(PenKind::Ballpoint, {50, 90}, Qt::black, 2)});
        QTest::qWait(20);
        paths::writeAtomically(old, foreignPdf(7), nullptr);
        QVERIFY(doc->saveNow());
        QVERIFY(doc->path() != old);
        QCOMPARE(PdfSource::open(read(old))->pageCount(), 7);
        QCOMPARE(PdfSource::open(read(doc->path()))->info(0).items.size(), 2);
    }

    void saveFailureKeepsRecoveryCopy()
    {
        DocState st;
        st.pages << blankPage(Template::Grid);
        Document doc(st, "/proc/gibtsnicht/Notiz.pdf");
        doc.setAutosave(false);
        doc.addItems(0, {makeStroke(PenKind::Ballpoint, {50, 50}, Qt::black, 2)});
        QVERIFY(!doc.saveNow());
        QCOMPARE(int(doc.saveState()), int(Document::Failed));
        QVERIFY(QFile::exists(paths::recovery() + "/Notiz.pdf"));
        QFile::remove(paths::recovery() + "/Notiz.pdf");
    }

    void renameFile()
    {
        auto doc = openFile(foreignPdf(1));
        paths::writeAtomically(d->filePath("belegt.pdf"), "x", nullptr);
        QString e;
        QVERIFY(!doc->rename("belegt", &e));
        QVERIFY(doc->rename("Analysis 1/2", &e));
        QVERIFY(QFile::exists(d->filePath("Analysis 1-2.pdf")));
        QVERIFY(!QFile::exists(d->filePath("Skript.pdf")));
    }
};

QTEST_MAIN(TestDocument)
#include "test_document.moc"
