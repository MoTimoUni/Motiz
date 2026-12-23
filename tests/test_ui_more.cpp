// Seltenere Abläufe: gedrehte Seiten, Tabellen umbauen, Passwort, Änderungen von außen, Sitzung, Abgleich.
#include "uihelpers.h"

class TestUiMore : public QObject {
    Q_OBJECT
    static QByteArray fileBytes(const QString &p)
    {
        QFile f(p);
        return f.open(QIODevice::ReadOnly) ? f.readAll() : QByteArray();
    }
private slots:
    void writeOnRotatedPage()
    {
        for (int rot : {90, 180, 270}) {
            Ui u;
            QVERIFY(u.open(foreignPdf(1, rot)));
            u.draw({{100, 100}, {220, 130}});
            QCOMPARE(u.items(), 1);
            u.d()->rotatePages({0}, 90);
            QCOMPARE(u.items(), 1);
            u.draw({{60, 300}, {160, 300}});
            QCOMPARE(u.items(), 2);
            QVERIFY(QLineF(u.last()->pts.first().pos(), {60, 300}).length() < 1.5);
            const QImage before = paintPage(u.d()->page(0), 1.5);
            const auto src = PdfSource::open(writePdf(u.d()->state(), {}));
            QVERIFY(src);
            const DocState st = PdfSource::stateFor(src);
            QCOMPARE(st.pages[0]->items.size(), 2);
            QVERIFY(imageDiff(before, paintPage(*st.pages[0], 1.5)) < 0.6);
        }
    }
    void tableRowsAndLines()
    {
        Ui u;
        u.note(Template::Blank);
        emit u.w->findChild<TablePanel *>()->chosen(3, 3);
        const ItemPtr t0 = u.last();
        // Spaltenlinie verschieben
        const QRectF r = t0->rect;
        const QPointF line(r.x() + r.width() / 3, r.y()); // Griff sitzt am oberen Rand
        u.draw({line, line + QPointF(30, 0)});
        QCOMPARE(u.items(), 1);
        QVERIFY2(u.last()->cols[0] > t0->cols[0] + 0.05, qPrintable(QString::number(u.last()->cols[0])));
        QVERIFY(std::abs(std::accumulate(u.last()->cols.begin(), u.last()->cols.end(), 0.0) - 1) < 1e-6);
        // Ecke ziehen: beide Richtungen frei
        const QRectF q = u.last()->rect;
        u.draw({q.bottomRight(), q.bottomRight() + QPointF(-60, 90)});
        QVERIFY(std::abs(u.last()->rect.height() - q.height() - 90) < 8 || u.last()->rect.width() != q.width());
        u.w->trigger("undo");
        u.w->trigger("undo");
        QCOMPARE(u.last()->cols[0], t0->cols[0]);
    }
    void zoomLevelsStaySharp()
    {
        // Gleicher Seitenpunkt landet bei jedem Zoom unter dem Stift
        Ui u;
        u.note();
        int n = 0;
        for (double z : {33.0, 75.0, 111.0, 250.0, 800.0}) {
            u.c()->setZoomPercent(z);
            u.c()->goToPage(0, 0);
            const QPointF a = u.c()->mapFromPage(0, {0, 0});
            const QPointF pt = (QPointF(300, 200) - a) / (u.c()->mapFromPage(0, {1, 0}).x() - a.x());
            const QPointF p(std::clamp(pt.x(), 20.0, 400.0), std::clamp(pt.y(), 20.0, 400.0));
            const double len = 100 / (u.c()->mapFromPage(0, {1, 0}).x() - a.x());
            u.draw({p, p + QPointF(len, 0)});
            QCOMPARE(u.items(), ++n);
            const double tol = 1.6 / (u.c()->mapFromPage(0, {1, 0}).x() - a.x()) + 0.05;
            QVERIFY2(QLineF(u.last()->pts.first().pos(), p).length() < tol, qPrintable(QStringLiteral("%1 %: %2").arg(z).arg(QLineF(u.last()->pts.first().pos(), p).length())));
        }
        u.shot("zoom800");
    }
    void outsideChangeIsLoaded()
    {
        Ui u;
        QVERIFY(u.open(foreignPdf(2), "geteilt.pdf"));
        const QString p = u.d()->path();
        QTest::qWait(20);
        QString err;
        QVERIFY(paths::writeAtomically(p, foreignPdf(5), &err));
        u.d()->checkExternalChange();
        QTRY_COMPARE(u.d()->pageCount(), 5);
        // Eigene ungespeicherte Änderung und gleichzeitig Änderung von außen: nichts geht verloren
        u.d()->setAutosave(false);
        u.draw({{100, 300}, {200, 300}});
        QVERIFY(paths::writeAtomically(p, foreignPdf(7), &err));
        QVERIFY(u.d()->saveNow());
        QStringList pdfs = QDir(u.dir.path()).entryList({"*.pdf"}, QDir::Files);
        bool seven = false, mine = false;
        for (const QString &f : pdfs) {
            const auto s = PdfSource::open(fileBytes(u.dir.path() + "/" + f));
            QVERIFY(s);
            seven |= s->pageCount() == 7;
            mine |= s->pageCount() == 5 && s->info(0).items.size() == 1;
        }
        QVERIFY2(seven && mine, qPrintable(pdfs.join(", ")));
    }
    void sessionComesBack()
    {
        Ui u;
        QVERIFY(u.open(foreignPdf(1), "a.pdf"));
        QVERIFY(u.open(foreignPdf(1), "b.pdf"));
        u.draw({{100, 300}, {200, 300}});
        QVERIFY(u.w->closeAll());
        MainWindow w2;
        w2.show();
        w2.restoreSession();
        QTRY_COMPARE(w2.documentCount(), 2);
        int items = 0;
        for (const char *f : {"a.pdf", "b.pdf"})
            items += PdfSource::open(fileBytes(u.dir.path() + "/" + f))->info(0).items.size();
        QCOMPARE(items, 1);
    }
    void unusedNoteLeavesNoFile()
    {
        Ui u;
        u.note();
        const QString p = u.d()->path();
        QVERIFY(u.w->closeAll());
        QVERIFY(!QFileInfo::exists(p));
    }
    void syncWithCloudFolder()
    {
        Ui u;
        const QString cloud = u.dir.path() + "/pCloudDrive/Notizblatt";
        QDir().mkpath(u.dir.path() + "/pCloudDrive"); // Laufwerk ist eingehängt, der Unterordner entsteht von selbst
        SyncConfig c;
        c.mode = SyncConfig::Folder;
        c.folder = cloud;
        c.save();
        auto *sync = u.w->findChild<SyncService *>();
        sync->reload();
        u.note();
        u.draw({{100, 100}, {200, 100}});
        QVERIFY(u.d()->saveNow());
        const QString name = QFileInfo(u.d()->path()).fileName();
        sync->syncNow();
        QTRY_VERIFY2_WITH_TIMEOUT(QFileInfo::exists(cloud + "/" + name), qPrintable(sync->message()), 8000);
        // Auf einem anderen Gerät ergänzt: kommt im offenen Dokument an
        QTRY_VERIFY(sync->state() == SyncService::Idle);
        auto src = PdfSource::open(fileBytes(cloud + "/" + name));
        DocState st = PdfSource::stateFor(src);
        st.pages << blankPage(Template::Grid);
        QTest::qWait(1100);
        QString err;
        QVERIFY(paths::writeAtomically(cloud + "/" + name, writePdf(st, {}), &err));
        sync->syncNow();
        QTRY_COMPARE_WITH_TIMEOUT(u.d()->pageCount(), 2, 8000);
        QCOMPARE(u.items(), 1);
        SyncConfig{}.save();
        sync->reload();
    }
    void damagedAndMissingFiles()
    {
        Ui u;
        u.w->openPath(u.dir.path() + "/gibtsnicht.pdf");
        QFile f(u.dir.path() + "/kaputt.pdf");
        QVERIFY(f.open(QIODevice::WriteOnly));
        f.write("das ist keine PDF");
        f.close();
        u.w->openPath(f.fileName());
        QTest::qWait(300);
        QCOMPARE(u.w->documentCount(), 0);
    }
    void passwordPdf()
    {
        Ui u;
        const QString plain = u.dir.path() + "/offen.pdf", locked = u.dir.path() + "/geheim.pdf";
        QFile f(plain);
        QVERIFY(f.open(QIODevice::WriteOnly));
        f.write(foreignPdf(2));
        f.close();
        if (QProcess::execute("qpdf", {"--encrypt", "auf", "chef", "256", "--", plain, locked}) != 0)
            QSKIP("qpdf fehlt");
        QTimer t;
        connect(&t, &QTimer::timeout, this, [&] {
            if (auto *d = qobject_cast<QInputDialog *>(QApplication::activeModalWidget())) {
                t.stop();
                d->setTextValue("auf");
                d->accept();
            }
        });
        t.start(30);
        u.w->openPath(locked);
        QTRY_COMPARE_WITH_TIMEOUT(u.w->documentCount(), 1, 5000);
        u.draw({{100, 300}, {200, 300}});
        QVERIFY2(u.d()->saveNow(), qPrintable(u.d()->saveError()));
        // Der Schutz darf nicht stillschweigend verschwinden
        PdfSource::Status st;
        const auto none = PdfSource::open(fileBytes(locked), {}, &st);
        const auto with = PdfSource::open(fileBytes(locked), "auf", &st);
        qInfo("ohne Passwort lesbar: %d, mit Passwort lesbar: %d", bool(none), bool(with));
        QVERIFY(none || with);
        QCOMPARE((with ? with : none)->info(0).items.size(), 1);
        QVERIFY2(!none, "Datei wurde ungeschützt gespeichert");
    }
    void reorderInsertExport()
    {
        Ui u;
        QVERIFY(u.open(foreignPdf(4), "haupt.pdf"));
        const QVector<PagePtr> p0 = u.d()->state().pages;
        PageModel *m = nullptr;
        for (QListView *l : u.w->findChildren<QListView *>())
            if (auto *x = qobject_cast<PageModel *>(l->model()))
                m = x;
        QVERIFY(m);
        std::unique_ptr<QMimeData> d(m->mimeData({m->index(3)}));
        m->dropMimeData(d.get(), Qt::MoveAction, 1, 0, {});
        QTRY_COMPARE(u.d()->page(1).id, p0[3]->id);
        QCOMPARE(u.d()->page(2).id, p0[1]->id);
        // Seiten aus einer anderen PDF
        const QString other = u.dir.path() + "/anhang.pdf";
        QFile f(other);
        QVERIFY(f.open(QIODevice::WriteOnly));
        f.write(foreignPdf(2, 90));
        f.close();
        u.w->insertPdfPages(other, 2);
        QTRY_COMPARE(u.d()->pageCount(), 6);
        QCOMPARE(u.d()->page(2).srcPage, 0);
        u.draw({{100, 100}, {200, 120}}, u.c()->currentPage());
        const auto back = PdfSource::open(writePdf(u.d()->state(), {}));
        QVERIFY(back);
        QCOMPARE(back->pageCount(), 6);
        for (int i = 0; i < 6; ++i)
            QVERIFY(imageDiff(paintPage(u.d()->page(i), 1), paintPage(*PdfSource::stateFor(back).pages[i], 1)) < 0.6);
        // Geflattete Fassung: keine Anmerkungen mehr, gleiches Aussehen
        WriteOptions o;
        o.flattenAll = true;
        const auto flat = PdfSource::open(writePdf(u.d()->state(), o));
        QVERIFY(flat);
        for (int i = 0; i < 6; ++i)
            QCOMPARE(flat->info(i).items.size(), 0);
        // Papier unter vorhandenen Notizen wechseln
        u.w->trigger("addpage");
        const int c = u.c()->currentPage();
        Template t;
        t.kind = Template::Dots;
        u.d()->setTemplate({c}, t);
        QCOMPARE(u.d()->page(c).tpl.kind, Template::Dots);
    }
    void holdPenAndDoubleTap()
    {
        Ui u;
        u.note();
        const double z = u.c()->zoomPercent();
        for (int i = 0; i < 2; ++i) {
            QTest::touchEvent(u.c(), u.finger()).press(1, QPoint(500, 300), u.c());
            QTest::touchEvent(u.c(), u.finger()).release(1, QPoint(500, 300), u.c());
            QTest::qWait(40);
        }
        QVERIFY(std::abs(u.c()->zoomPercent() / z - 2) < 0.05);
        QCOMPARE(u.items(), 0);
    }
};
UI_TEST_MAIN(TestUiMore)
#include "test_ui_more.moc"
