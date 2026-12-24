// Undo/Redo, Seitenoperationen, Autospeichern und Sicherungskopien.
#include "core/Document.h"
#include "helpers.h"
#include "pdf/Fz.h"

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

    void smoothingRemovesStairs()
    {
        // Maus und Touch liefern ganze Pixel: aus einem Bogen werden Treppchen (gesehen am ersten Tag auf dem Surface)
        QVector<StrokePoint> raw;
        for (int i = 0; i <= 900; ++i) {
            const double t = i / 900.0;
            raw << StrokePoint{float(std::round(400 * t)), float(std::round(60 * std::sin(t * 6))), 0.5f};
        }
        const auto wobble = [](const QVector<StrokePoint> &p) { // Summe aller Richtungswechsel
            double w = 0, prev = 0;
            bool first = true;
            for (int i = 1; i < p.size(); ++i) {
                const QPointF v = p[i].pos() - p[i - 1].pos();
                if (std::hypot(v.x(), v.y()) < 1e-6)
                    continue;
                const double a = std::atan2(v.y(), v.x());
                if (!first)
                    w += std::abs(std::remainder(a - prev, 2 * M_PI));
                prev = a;
                first = false;
            }
            return w;
        };
        const auto s = smoothStroke(raw, 3);
        QVERIFY2(wobble(s) < 0.1 * wobble(raw), qPrintable(QStringLiteral("%1 statt %2").arg(wobble(s)).arg(wobble(raw))));
        for (const StrokePoint &p : s)
            QVERIFY(std::abs(p.y - 60 * std::sin(p.x / 400 * 6)) < 1.0);
        QCOMPARE(s.first().pos(), raw.first().pos());
        QCOMPARE(s.last().pos(), raw.last().pos());
    }
    void smoothingKeepsHandwriting()
    {
        // Kringel in Schriftgröße (Radius 5 Pixel) behält seine Größe
        QVector<StrokePoint> ring;
        for (int i = 0; i <= 100; ++i)
            ring << StrokePoint{float(5 * std::cos(i * 0.0628 * 2)), float(5 * std::sin(i * 0.0628 * 2)), 0.5f};
        const auto r = smoothStroke(ring, 3);
        for (int i = r.size() / 4; i < r.size() * 3 / 4; ++i)
            QVERIFY2(std::abs(std::hypot(r[i].x, r[i].y) - 5) < 0.4, qPrintable(QString::number(std::hypot(r[i].x, r[i].y))));
        // Spitze Ecke bleibt spitz
        QVector<StrokePoint> v;
        for (int i = 0; i <= 40; ++i)
            v << StrokePoint{float(i), float(std::abs(i - 20) * 2), 0.5f};
        double best = 99;
        for (const StrokePoint &p : smoothStroke(v, 3))
            best = std::min<double>(best, std::hypot(p.x - 20, p.y));
        QVERIFY2(best < 0.8, qPrintable(QString::number(best)));
        // Punkt und kurzes Häkchen bleiben, wo sie sind
        const QVector<StrokePoint> dot{{5, 5, 0.5f}, {5.2f, 5, 0.5f}, {5.3f, 5.1f, 0.5f}, {5.3f, 5.3f, 0.5f}};
        for (const StrokePoint &p : smoothStroke(dot, 3))
            QVERIFY(std::hypot(p.x - 5.2, p.y - 5.1) < 0.4);
    }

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

    // Die geöffnete Datei selbst ändert sich, und das sieht man ihr an: im Dateimanager und in den PDF-Eigenschaften
    void savingMovesTheDates()
    {
        const auto info = [](const QByteArray &pdf, const char *key) {
            const auto s = PdfSource::open(pdf);
            QMutexLocker lock(&s->mutex());
            fz_context *c = fzx::ctx();
            pdf_obj *d = pdf_dict_get(c, pdf_trailer(c, s->doc()), PDF_NAME(Info));
            return QByteArray(pdf_to_text_string(c, pdf_dict_gets(c, d, key)));
        };
        const QDateTime old = QDateTime::currentDateTime().addDays(-3);
        auto doc = openFile(foreignPdf(1));
        const QString p = doc->path();
        {
            QFile f(p);
            QVERIFY(f.open(QIODevice::ReadWrite));
            QVERIFY(f.setFileTime(old, QFileDevice::FileModificationTime));
        }
        doc = std::make_unique<Document>(PdfSource::stateFor(PdfSource::open(read(p))), p);
        QVERIFY(std::abs(QFileInfo(p).lastModified().secsTo(old)) < 5);
        QSignalSpy saved(doc.get(), &Document::saved);
        doc->addItems(0, {makeStroke(PenKind::Ballpoint, {50, 50}, Qt::black, 2)});
        doc->flush();
        QVERIFY(saved.wait(5000));
        QCOMPARE(saved.first().first().toString(), p);
        QVERIFY(std::abs(QFileInfo(p).lastModified().secsTo(QDateTime::currentDateTime())) < 10);
        QCOMPARE(PdfSource::open(read(p))->info(0).items.size(), 1);
        const QByteArray mod = info(read(p), "ModDate");
        QVERIFY2(mod.startsWith("D:" + QDateTime::currentDateTimeUtc().toString("yyyyMMdd").toLatin1()), mod.constData());
        QVERIFY(info(read(p), "CreationDate").isEmpty()); // die fremde PDF nennt keins, wir erfinden auch keins
    }

    // Hält ein anderes Programm die Datei fest, gibt es genau eine Meldung, und später klappt es doch noch
    void lockedFileIsReported()
    {
        DocState st;
        st.pages << blankPage(Template::Grid);
        paths::writeAtomically(d->filePath("sperre"), "x", nullptr);
        Document doc(st, d->filePath("sperre/Notiz.pdf"));
        doc.setAutosave(false);
        QSignalSpy notice(&doc, &Document::notice);
        doc.addItems(0, {makeStroke(PenKind::Ballpoint, {50, 50}, Qt::black, 2)});
        QVERIFY(!doc.saveNow());
        QVERIFY(!doc.saveNow());
        QCOMPARE(notice.size(), 1);
        QVERIFY(QFile::remove(d->filePath("sperre")));
        QVERIFY(doc.saveNow());
        QCOMPARE(int(doc.saveState()), int(Document::Clean));
#ifdef Q_OS_WIN
        // So hält ein Betrachter die Datei offen: lesen ja, ersetzen nein
        QFile viewer(doc.path());
        QVERIFY(viewer.open(QIODevice::ReadOnly));
        doc.addItems(0, {makeStroke(PenKind::Ballpoint, {50, 90}, Qt::black, 2)});
        QVERIFY(!doc.saveNow());
        QCOMPARE(notice.size(), 2);
        qInfo() << notice.last().first().toString();
        viewer.close();
        QVERIFY(doc.saveNow());
        QCOMPARE(PdfSource::open(read(doc.path()))->info(0).items.size(), 2);
#endif
        QFile::remove(paths::recovery() + "/Notiz.pdf");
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
        // Der "Ordner" ist eine Datei: dorthin lässt sich auf keinem System speichern
        paths::writeAtomically(d->filePath("sperre"), "x", nullptr);
        Document doc(st, d->filePath("sperre/Notiz.pdf"));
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
